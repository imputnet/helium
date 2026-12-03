// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/helium_pins_util.h"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/performance_manager/public/user_tuning/user_tuning_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/helium_pins_service.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/pinned_tab_service_factory.h"
#include "chrome/browser/ui/tabs/tab_close_types_data.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_utils.h"
#include "chrome/common/pref_names.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/url_constants.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace helium_pins {

namespace {

// Marks a pin whose beforeunload handlers run before it's hibernated.
class PendingHibernation
    : public content::WebContentsUserData<PendingHibernation> {
 public:
  ~PendingHibernation() override = default;

 private:
  friend class content::WebContentsUserData<PendingHibernation>;

  explicit PendingHibernation(content::WebContents* contents)
      : content::WebContentsUserData<PendingHibernation>(*contents) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PendingHibernation);

// Marks a pin whose user chose to stay on its page instead of hibernating it,
// until the pin is closed again.
class CanceledHibernation
    : public content::WebContentsUserData<CanceledHibernation> {
 public:
  ~CanceledHibernation() override = default;

 private:
  friend class content::WebContentsUserData<CanceledHibernation>;

  explicit CanceledHibernation(content::WebContents* contents)
      : content::WebContentsUserData<CanceledHibernation>(*contents) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(CanceledHibernation);

void MaybeCloseWindow(base::WeakPtr<BrowserWindowInterface> browser) {
  if (browser) {
    chrome::CloseWindow(browser.get());
  }
}

// Returns the tab to activate instead of the closing ones: the most recently
// used unpinned tab, else the most recently used loaded pin. Tabs that would
// show a hibernated pin are skipped, as are foreground tabs, so the active
// split doesn't stay in front.
tabs::TabInterface* FindReplacementTab(
    TabStripModel* model,
    const std::set<tabs::TabInterface*>& closing) {
  // Unpinned tabs rank above pins, more recently used tabs above others.
  auto rank = [](tabs::TabInterface* tab) {
    return std::pair(!tab->IsPinned(),
                     tab->GetContents()->GetLastActiveTimeTicks());
  };

  tabs::TabInterface* best = nullptr;
  for (int index = 0; index < model->count(); ++index) {
    tabs::TabInterface* const tab = model->GetTabAtIndex(index);
    if (closing.contains(tab) || model->IsTabInForeground(index) ||
        model->IsTabCollapsed(index) ||
        WouldShowHibernatedPin(*model, index)) {
      continue;
    }

    if (!best || rank(tab) > rank(best)) {
      best = tab;
    }
  }

  return best;
}

// Returns whether a pin that isn't among closing is loaded, e.g. one that can't
// take the place of the closing tabs because its split partner is hibernated.
bool HasLoadedPin(TabStripModel* model,
                  const std::set<tabs::TabInterface*>& closing) {
  for (int index = 0; index < model->IndexOfFirstNonPinnedTab(); ++index) {
    tabs::TabInterface* const tab = model->GetTabAtIndex(index);
    if (!closing.contains(tab) && !IsHibernated(tab->GetContents())) {
      return true;
    }
  }

  return false;
}

// Returns pin along with the other pins of its split. Splits are pinned as a
// whole, so they are also hibernated as a whole.
std::set<tabs::TabInterface*> GetPinsToHibernate(TabStripModel* model,
                                                 tabs::TabInterface* pin) {
  std::set<tabs::TabInterface*> pins = {pin};
  if (const std::optional<split_tabs::SplitTabId> split = pin->GetSplit()) {
    for (tabs::TabInterface* split_tab :
         model->GetSplitData(*split)->ListTabs()) {
      if (IsPersistentPin(split_tab)) {
        pins.insert(split_tab);
      }
    }
  }

  return pins;
}

// Hibernates a pin. A beforeunload dialog activates the pin it belongs to, so
// another tab takes the place of that pin and its split again first.
void HibernateTab(tabs::TabHandle handle) {
  tabs::TabInterface* const tab = handle.Get();
  HeliumPinsTabController* const controller = GetPersistentPinController(tab);
  if (!controller || IsHibernated(tab->GetContents()) ||
      !performance_manager::PerformanceManager::IsAvailable()) {
    return;
  }

  // Activating the pin for its beforeunload dialog cancelled its return to the
  // pinned URL, and another pin's dialog may have taken its place since.
  controller->SetReturnOnActivation(true);

  BrowserWindowInterface* const browser = tab->GetBrowserWindowInterface();
  TabStripModel* const model = browser->GetTabStripModel();
  if (model->IsTabInForeground(model->GetIndexOfTab(tab))) {
    const std::set<tabs::TabInterface*> pins = GetPinsToHibernate(model, tab);
    ActivateReplacementTab(browser, pins, /*keep_window=*/true);

    // The rest of the split was shown along with the pin, which loads it.
    // Partners whose user chose to stay on their page keep it.
    for (tabs::TabInterface* pin : pins) {
      if (pin != tab &&
          !CanceledHibernation::FromWebContents(pin->GetContents())) {
        ScheduleHibernation(pin);
      }
    }
  }

  // A crashed page can't be discarded, so the pin is closed instead, and its
  // window gets a hibernated copy of it back.
  if (tab->GetContents()->IsCrashed()) {
    tab->Close();
    return;
  }

  if (base::WeakPtr<performance_manager::PageNode> page_node =
          performance_manager::PerformanceManager::
              GetPrimaryPageNodeForWebContents(tab->GetContents())) {
    performance_manager::user_tuning::DiscardPage(
        page_node.get(), ::mojom::LifecycleUnitDiscardReason::EXTERNAL,
        /*ignore_minimum_time_in_background=*/true);
  }
}

// Hibernates a pin like HibernateTab(), but as when closing a tab, the page's
// beforeunload handlers can ask the user first. The pin is then hibernated by
// HandleBeforeUnloadFired().
void RequestHibernation(tabs::TabHandle handle) {
  tabs::TabInterface* const tab = handle.Get();
  if (!IsPersistentPin(tab) || IsHibernated(tab->GetContents())) {
    return;
  }

  // As when closing a tab, DevTools asks first, e.g. about unsaved files, and
  // then runs the page's handlers. While it's still asking, e.g. when the
  // pin's split partner was hibernated meanwhile, the pin waits for it.
  content::WebContents* const contents = tab->GetContents();
  if (PendingHibernation::FromWebContents(contents) &&
      DevToolsWindow::GetInstanceForInspectedWebContents(contents) &&
      !DevToolsWindow::NeedsToInterceptBeforeUnload(contents)) {
    return;
  }

  if (DevToolsWindow::InterceptPageBeforeUnload(contents)) {
    PendingHibernation::CreateForWebContents(contents);
    return;
  }

  // While the handlers of a pin are still running, beforeunload isn't sent to
  // the page again, so asking again doesn't show another dialog.
  if (contents->NeedToFireBeforeUnloadOrUnloadEvents()) {
    PendingHibernation::CreateForWebContents(contents);
    contents->DispatchBeforeUnload(/*auto_cancel=*/false);
    return;
  }

  // Handlers that never replied, e.g. because the renderer crashed, left their
  // mark behind.
  contents->RemoveUserData(PendingHibernation::UserDataKey());
  HibernateTab(handle);
}

}  // namespace

bool ActivateReplacementTab(BrowserWindowInterface* browser,
                            const std::set<tabs::TabInterface*>& closing,
                            bool keep_window) {
  TabStripModel* const model = browser->GetTabStripModel();
  tabs::TabInterface* const active = model->GetActiveTab();
  if (!active || !closing.contains(active)) {
    return true;
  }

  if (tabs::TabInterface* replacement = FindReplacementTab(model, closing)) {
    model->ActivateTabAt(model->GetIndexOfTab(replacement));
  } else if (keep_window || HasLoadedPin(model, closing) ||
             KeepsWindowsWithoutTabs()) {
    chrome::AddTabAt(browser, GURL(), /*index=*/-1, /*foreground=*/true);
  } else {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&MaybeCloseWindow, browser->GetWeakPtr()));
    return false;
  }

  return true;
}

bool ArePersistentPinsEnabled(Profile* profile) {
  return profile->GetPrefs()->GetBoolean(prefs::kHeliumPersistentPins);
}

bool HasPersistentPins(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         ArePersistentPinsEnabled(browser->GetProfile());
}

HeliumPinsTabController* GetPersistentPinController(tabs::TabInterface* tab) {
  HeliumPinsTabController* const controller =
      HeliumPinsTabController::From(tab);
  return controller && controller->IsLinkedPin() &&
                 HasPersistentPins(tab->GetBrowserWindowInterface())
             ? controller
             : nullptr;
}

bool IsPersistentPin(tabs::TabInterface* tab) {
  return GetPersistentPinController(tab) != nullptr;
}

bool IsHibernated(content::WebContents* contents) {
  return contents->WasDiscarded() || IsRestoredTabPendingLoad(contents);
}

bool WouldShowHibernatedPin(const TabStripModel& model, int index) {
  tabs::TabInterface* const tab = model.GetTabAtIndex(index);
  std::vector<tabs::TabInterface*> shown = {tab};
  if (const std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
    shown = model.GetSplitData(*split)->ListTabs();
  }

  return std::ranges::any_of(shown, [](tabs::TabInterface* shown_tab) {
    return IsPersistentPin(shown_tab) && IsHibernated(shown_tab->GetContents());
  });
}

GURL GetPinnableUrl(content::WebContents* contents) {
  const content::NavigationEntry* const entry =
      contents->GetController().GetLastCommittedEntry();

  // Source views keep their view-source: URL, as in saved sessions.
  if (entry->IsViewSourceMode()) {
    return entry->GetVirtualURL();
  }

  if (!entry->IsInitialEntry() && entry->GetURL().is_valid()) {
    return entry->GetURL();
  }

  // The tab hasn't committed its first navigation yet. Like above, this is the
  // URL loaded rather than the one shown, e.g. chrome://newtab for the New Tab
  // page.
  return contents->GetController().GetVisibleEntry()->GetURL();
}

GURL GetPageUrl(const GURL& url) {
  return url.SchemeIs(content::kViewSourceScheme) ? GURL(url.GetContentPiece())
                                                  : url;
}

bool IsOutsidePin(tabs::TabInterface* tab, const GURL& url) {
  HeliumPinsTabController* const controller = GetPersistentPinController(tab);
  const GURL page_url = GetPageUrl(url);
  return controller && controller->pinned_url().is_valid() &&
         page_url.SchemeIsHTTPOrHTTPS() &&
         !url::Origin::Create(GetPageUrl(controller->pinned_url()))
              .IsSameOriginWith(page_url);
}

std::vector<tabs::TabHandle> HandleUserClosingTabs(
    BrowserWindowInterface* browser,
    std::vector<tabs::TabHandle> tab_handles) {
  if (!HasPersistentPins(browser)) {
    return tab_handles;
  }

  TabStripModel* const model = browser->GetTabStripModel();
  std::set<tabs::TabInterface*> closing;
  std::set<tabs::TabInterface*> pins;
  for (tabs::TabHandle handle : tab_handles) {
    tabs::TabInterface* const tab = handle.Get();
    if (!tab) {
      continue;
    }

    closing.insert(tab);
    if (IsPersistentPin(tab)) {
      pins.merge(GetPinsToHibernate(model, tab));
    }
  }

  closing.insert(pins.begin(), pins.end());

  // Check whether the last unpinned tabs are closed while pins stay.
  const int first_unpinned = model->IndexOfFirstNonPinnedTab();
  bool closes_last_unpinned =
      first_unpinned > 0 && first_unpinned < model->count();
  for (int index = first_unpinned; index < model->count(); ++index) {
    closes_last_unpinned &= closing.contains(model->GetTabAtIndex(index));
  }

  // Otherwise, Chromium picks the next tab by itself, which skips hibernated
  // pins.
  if (pins.empty() && !closes_last_unpinned) {
    return tab_handles;
  }

  std::erase_if(tab_handles, [&pins](tabs::TabHandle handle) {
    return pins.contains(handle.Get());
  });

  // Activate another loaded tab before the other tabs close. If only pins
  // close, HibernateTab() does that once their beforeunload handlers allowed
  // it, so that staying on a pin doesn't leave a New Tab behind.
  if (!tab_handles.empty() &&
      !ActivateReplacementTab(browser, closing,
                              /*keep_window=*/!pins.empty())) {
    return {};
  }

  for (tabs::TabInterface* pin : pins) {
    pin->GetContents()->RemoveUserData(CanceledHibernation::UserDataKey());
    ScheduleHibernation(pin);
  }

  return tab_handles;
}

void ScheduleHibernation(tabs::TabInterface* tab) {
  if (HeliumPinsTabController* controller = GetPersistentPinController(tab)) {
    controller->SetReturnOnActivation(true);
  }

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&RequestHibernation, tab->GetHandle()));
}

bool HandleBeforeUnloadFired(content::WebContents* contents,
                             bool proceed,
                             bool closing_window) {
  if (!PendingHibernation::FromWebContents(contents)) {
    return false;
  }

  contents->RemoveUserData(PendingHibernation::UserDataKey());

  // The window or the tab may be closing for real, e.g. after the pin was
  // unpinned, which then goes on as usual.
  if (closing_window || TabCloseTypesData::FromWebContents(contents)) {
    return false;
  }

  // The pin keeps its page if the user stays on it. Otherwise, it's hibernated
  // once the beforeunload handlers are done.
  tabs::TabInterface* const tab =
      tabs::TabInterface::MaybeGetFromContents(contents);
  if (!proceed) {
    CanceledHibernation::CreateForWebContents(contents);
    if (HeliumPinsTabController* controller = GetPersistentPinController(tab)) {
      controller->SetReturnOnActivation(false);
    }

    return true;
  }

  if (tab) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&HibernateTab, tab->GetHandle()));
  }

  return true;
}

bool CanReturnToPinnedUrl(tabs::TabInterface* tab) {
  HeliumPinsTabController* const controller = GetPersistentPinController(tab);
  if (!controller || !controller->pinned_url().is_valid() ||
      GetPinnableUrl(tab->GetContents()) == controller->pinned_url()) {
    return false;
  }

  // A pin that was hibernated already returns when it's activated.
  return !IsHibernated(tab->GetContents()) ||
         !controller->return_on_activation();
}

void ReturnToPinnedUrl(tabs::TabInterface* tab) {
  if (!CanReturnToPinnedUrl(tab)) {
    return;
  }

  HeliumPinsTabController* const controller = GetPersistentPinController(tab);
  if (IsHibernated(tab->GetContents())) {
    // Don't load a hibernated tab in the background.
    controller->SetReturnOnActivation(true);
  } else {
    controller->ReturnToPinnedUrl();
  }
}

bool CanUseCurrentUrlAsPinnedUrl(tabs::TabInterface* tab) {
  HeliumPinsTabController* const controller = GetPersistentPinController(tab);
  if (!controller) {
    return false;
  }

  const GURL url = GetPinnableUrl(tab->GetContents());
  return url.is_valid() && url != controller->pinned_url();
}

void UseCurrentUrlAsPinnedUrl(tabs::TabInterface* tab) {
  if (!CanUseCurrentUrlAsPinnedUrl(tab)) {
    return;
  }

  HeliumPinsTabController* const controller = GetPersistentPinController(tab);
  const GURL url = GetPinnableUrl(tab->GetContents());

  // The tab is at its new pinned URL, so there's nothing to return to.
  controller->SetReturnOnActivation(false);

  if (HeliumPinsService* const pins_service =
          PinnedTabServiceFactory::GetForProfile(
              tab->GetBrowserWindowInterface()->GetProfile())) {
    pins_service->SetPinnedUrl(controller->pin_id(), url);
  }
}

GURL GetPinnableUrlForNavigation(content::NavigationHandle& handle) {
  const content::NavigationEntry* const entry = handle.GetNavigationEntry();
  return entry && entry->IsViewSourceMode() ? entry->GetVirtualURL()
                                            : handle.GetURL();
}

}  // namespace helium_pins
