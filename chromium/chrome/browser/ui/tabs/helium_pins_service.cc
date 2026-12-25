// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/helium_pins_service.h"

#include <algorithm>
#include <map>
#include <optional>
#include <utility>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/containers/map_util.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/types/optional_util.h"
#include "brave/browser/containers/container_specifier_utils.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/common/features.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/tabs/helium_pins_drag_tracker.h"
#include "chrome/browser/ui/tabs/helium_pins_list.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "chrome/browser/ui/tabs/pinned_tab_service.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/common/pref_names.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/invalidate_type.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "url/url_constants.h"

namespace helium_pins {

namespace {

// Retry delay for windows that can't be changed yet, e.g. during a tab drag.
constexpr base::TimeDelta kReconcileRetryDelay = base::Milliseconds(250);

GURL GetNewPinUrl(content::WebContents* contents) {
  const GURL url = GetPinnableUrl(contents);
  return url.is_valid() ? url : GURL(url::kAboutBlankURL);
}

// Returns the id of the container that contents is in, if any.
std::string GetContainerId(content::WebContents* contents) {
  return base::FeatureList::IsEnabled(containers::features::kContainers)
             ? containers::GetContainerIdForWebContents(contents)
             : std::string();
}

// Returns the storage partition of the pin's container, unless it has none or
// the container can't be used, e.g. because it was deleted.
std::optional<content::StoragePartitionConfig> GetPinStoragePartitionConfig(
    Profile* profile,
    const Pin& pin) {
  if (pin.container_id.empty()) {
    return std::nullopt;
  }

  return containers::GetStoragePartitionConfigForContainerSpecifier(
      profile, containers::ContainerId(pin.container_id));
}

// Returns whether a tab showing url in the container container_id belongs to
// pin.
bool PinMatches(Profile* profile,
                const Pin& pin,
                const GURL& url,
                const std::string& container_id) {
  if (pin.url != url) {
    return false;
  }

  // Pins whose container is gone are opened outside of it.
  if (!GetPinStoragePartitionConfig(profile, pin)) {
    return container_id.empty();
  }

  return pin.container_id == container_id;
}

// Returns the controllers of the pinned tabs of browser, in tab strip order.
std::vector<HeliumPinsTabController*> GetPinnedTabControllers(
    BrowserWindowInterface* browser) {
  std::vector<HeliumPinsTabController*> controllers;
  TabStripModel* const model = browser->GetTabStripModel();
  for (int index = 0; index < model->IndexOfFirstNonPinnedTab(); ++index) {
    controllers.push_back(
        HeliumPinsTabController::From(model->GetTabAtIndex(index)));
  }

  return controllers;
}

// Returns whether the pins of browser can be changed right now.
bool CanChangePins(BrowserWindowInterface* browser) {
  TabStripModel* const model = browser->GetTabStripModel();
  return !model->empty() && !model->closing_all() &&
         model->delegate()->IsTabStripEditable();
}

// Returns whether tab is a better copy of a pin to keep than other, in the same
// window: one the user is looking at, including in the active split, or else
// one that is loaded.
bool IsPreferredCopy(tabs::TabInterface* tab, tabs::TabInterface* other) {
  TabStripModel* const model =
      tab->GetBrowserWindowInterface()->GetTabStripModel();
  const bool tab_shown = model->IsTabInForeground(model->GetIndexOfTab(tab));
  if (tab_shown != model->IsTabInForeground(model->GetIndexOfTab(other))) {
    return tab_shown;
  }

  return IsHibernated(other->GetContents()) &&
         !IsHibernated(tab->GetContents());
}

// Unlinks a copy of a pin from the pin list and makes it a regular tab.
void UnpinCopy(HeliumPinsTabController* copy) {
  copy->ClearPin();
  tabs::TabInterface& tab = copy->tab();
  TabStripModel* const model =
      tab.GetBrowserWindowInterface()->GetTabStripModel();
  model->SetTabPinned(model->GetIndexOfTab(&tab), false);
}

// Unpins copies of pins in one window like UnpinCopy(). Their order is kept,
// and splits made only of copies stay split.
void UnpinCopies(std::vector<HeliumPinsTabController*> copies) {
  if (copies.empty()) {
    return;
  }

  TabStripModel* const model =
      copies.front()->tab().GetBrowserWindowInterface()->GetTabStripModel();
  std::vector<int> indices;
  for (HeliumPinsTabController* copy : copies) {
    CHECK_EQ(copy->tab().GetBrowserWindowInterface()->GetTabStripModel(),
             model);
    copy->ClearPin();
    indices.push_back(model->GetIndexOfTab(&copy->tab()));
  }

  std::ranges::sort(indices);
  model->SetTabsPinned(indices, false);
}

// Closes a copy of a pin that is no longer wanted. It's unpinned first, so that
// it stays a regular tab if its beforeunload dialog keeps it open. Rather than
// closing a window, its last tab only becomes a regular tab.
void UnpinAndCloseCopy(HeliumPinsTabController* copy) {
  UnpinCopy(copy);
  tabs::TabInterface& tab = copy->tab();
  if (tab.GetBrowserWindowInterface()->GetTabStripModel()->count() > 1) {
    // Chromium would pick the next tab by itself, which can be a hibernated
    // pin.
    ActivateReplacementTab(tab.GetBrowserWindowInterface(), {&tab},
                           /*keep_window=*/true);
    tab.Close();
  }
}

// Returns the navigation entry of tab if it's hibernated at url without a
// title of its own.
content::NavigationEntry* GetUntitledHibernatedEntry(tabs::TabInterface* tab,
                                                     const GURL& url) {
  content::WebContents* const contents = tab->GetContents();
  if (!IsHibernated(contents)) {
    return nullptr;
  }

  content::NavigationEntry* const entry =
      contents->GetController().GetLastCommittedEntry();
  return entry->GetVirtualURL() == url && entry->GetTitle().empty()
             ? entry
             : nullptr;
}

// Shows the title from result on handle's tab while it's still hibernated
// at url without a title.
void SetHibernatedTitle(tabs::TabHandle handle,
                        const GURL& url,
                        history::QueryURLResult result) {
  tabs::TabInterface* const tab = handle.Get();
  if (!tab || !result.success || result.row.title().empty()) {
    return;
  }

  if (content::NavigationEntry* entry = GetUntitledHibernatedEntry(tab, url)) {
    entry->SetTitle(result.row.title());
    tab->GetContents()->NotifyNavigationStateChanged(
        content::INVALIDATE_TYPE_TITLE);
  }
}

// Gives a copy of a pin the pinned URL url. A hibernated copy that's still at
// its old pinned URL loads the new one once it's activated.
void UpdateCopyPinnedUrl(HeliumPinsTabController* copy, const GURL& url) {
  if (copy->pinned_url() == url) {
    return;
  }

  content::WebContents* const contents = copy->tab().GetContents();
  if (IsHibernated(contents) &&
      GetPinnableUrl(contents) == copy->pinned_url()) {
    copy->SetReturnOnActivation(true);
  }

  copy->SetPinnedUrl(url);
}

}  // namespace

HeliumPinsService::HeliumPinsService(Profile* profile,
                                     PrefService* prefs,
                                     history::HistoryService* history)
    : profile_(profile), prefs_(prefs), history_(history) {
  if (prefs_ && ArePersistentPinsEnabled(profile_)) {
    pins_ = PinList::FromPref(prefs_->GetList(prefs::kPinnedTabs));
    unclaimed_migrated_pins_ = pins_.migrated_ids();

    // Lists migrated by PinList::FromPref() are saved right away.
    if (pins_.ToPref() != prefs_->GetList(prefs::kPinnedTabs)) {
      SavePins();
    }
  }

  ProfileBrowserCollection* const browsers =
      ProfileBrowserCollection::GetForProfile(profile_);
  browsers->ForEach([this](BrowserWindowInterface* browser) {
    OnBrowserCreated(browser);
    return true;
  });
  browser_collection_observation_.Observe(browsers);

  pref_change_registrar_.Init(profile_->GetPrefs());
  pref_change_registrar_.Add(
      prefs::kHeliumPersistentPins,
      base::BindRepeating(&HeliumPinsService::OnPersistentPinsChanged,
                          base::Unretained(this)));
  UpdatePinnedTabService();
}

HeliumPinsService::~HeliumPinsService() = default;

void HeliumPinsService::UnpinAll() {
  pins_ = PinList();
  SavePins();

  base::AutoReset<bool> applying_changes(&applying_changes_, true);
  for (BrowserWindowInterface* browser : GetSyncedBrowsers()) {
    UnpinCopies(GetPinnedTabControllers(browser));
  }
}

void HeliumPinsService::Shutdown() {
  // The profile's remaining windows are destroyed after this, which must not
  // change the pin list.
  browser_collection_observation_.Reset();
  TabStripModelObserver::StopObservingAll(this);
  pref_change_registrar_.RemoveAll();
  pinned_tab_service_.reset();
  history_tasks_.TryCancelAll();
  weak_factory_.InvalidateWeakPtrs();
}

std::optional<content::StoragePartitionConfig>
HeliumPinsService::GetStoragePartitionConfig(const std::string& id) {
  const auto pin = pins_.Find(id);
  if (pin == pins_.end()) {
    return std::nullopt;
  }

  return GetPinStoragePartitionConfig(profile_, *pin);
}

void HeliumPinsService::SetPinnedUrl(const std::string& id, const GURL& url) {
  const auto it = pins_.Find(id);
  if (it == pins_.end() || it->url == url) {
    return;
  }

  it->url = url;
  SavePins();
  for (HeliumPinsTabController* controller : GetPinCopies(id)) {
    UpdateCopyPinnedUrl(controller, url);
  }
}

void HeliumPinsService::OnBrowserCreated(BrowserWindowInterface* browser) {
  if (!IsSyncedBrowser(browser)) {
    return;
  }

  browser->GetTabStripModel()->AddObserver(this);
  unreconciled_browsers_.push_back(browser->GetWeakPtr());

  // Deferred, so that pins opened by startup or session restore are matched
  // instead of duplicated.
  ScheduleReconcile(browser);
}

void HeliumPinsService::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // What OnTabWillBeRemoved() noted about the tabs removed here.
  PendingRemoval removal;
  if (change.type() == TabStripModelChange::kRemoved && pending_removal_ &&
      pending_removal_->model == tab_strip_model) {
    removal = std::move(*pending_removal_);
    pending_removal_.reset();
  }

  BrowserWindowInterface* const browser =
      tab_strip_model->delegate()->GetBrowserWindowInterface();
  if (applying_changes_ || !IsSyncedBrowser(browser) ||
      tab_strip_model->closing_all() ||
      browser_shutdown::HasShutdownStarted()) {
    return;
  }

  switch (change.type()) {
    case TabStripModelChange::kInserted: {
      // Pins can arrive from session restore, other windows or extensions.
      if (std::ranges::any_of(
              change.GetInsert()->contents,
              [](const auto& inserted) { return inserted.tab->IsPinned(); })) {
        unreconciled_browsers_.push_back(browser->GetWeakPtr());
        ScheduleReconcile(browser);
      }
      break;
    }
    case TabStripModelChange::kRemoved: {
      bool removed_pin = removal.removes_pin;
      std::vector<tabs::TabHandle> dragged_out;
      for (const auto& removed : change.GetRemove()->contents) {
        const tabs::TabHandle handle = removed.tab->GetHandle();
        const bool is_dragged_out =
            removed.remove_reason ==
            TabRemovedReason::kInsertedIntoOtherTabStrip;
        if (is_dragged_out) {
          dragged_out.push_back(handle);
        }

        HeliumPinsTabController* const controller =
            HeliumPinsTabController::From(removed.tab);
        if (!controller || controller->pin_id().empty()) {
          continue;
        }

        removed_pin = true;

        // Where a pin that leaves the window ends up is only known once the
        // drag is done, see HandleDetachedPins().
        if (is_dragged_out) {
          drag_tracker_.AddDetachedPin(
              {handle, browser->GetWeakPtr(), controller->pin_id()});
        }
      }

      // Closed or moved-away pins are replaced with a hibernated copy.
      if (removed_pin) {
        ScheduleReconcile(browser);
      }

      // Like closing them, dragging out the last unpinned tabs of a window
      // without loaded pins closes the window.
      const bool has_loaded_pins = std::ranges::any_of(
          removal.loaded_pins, [tab_strip_model](tabs::TabHandle handle) {
            tabs::TabInterface* const tab = handle.Get();
            return tab &&
                   tab_strip_model->GetIndexOfTab(tab) != TabStripModel::kNoTab;
          });
      if (!dragged_out.empty() && !has_loaded_pins &&
          !tab_strip_model->empty() &&
          tab_strip_model->IndexOfFirstNonPinnedTab() ==
              tab_strip_model->count()) {
        drag_tracker_.AddWindowEmptiedByDrag(
            {browser->GetWeakPtr(), std::move(dragged_out)});
        ScheduleReconcile(browser);
      }
      break;
    }
    case TabStripModelChange::kMoved: {
      if (!IsPersistentPin(change.GetMove()->tab)) {
        break;
      }

      // Drags move pins as they go and put them back if they're cancelled, so
      // the pin list only takes the order they leave behind.
      if (!CanChangePins(browser)) {
        drag_tracker_.AddReorderedWindow(browser->GetWeakPtr());
        ScheduleReconcile(nullptr, kReconcileRetryDelay);
      } else {
        ReorderPins(browser);
      }
      break;
    }
    case TabStripModelChange::kReplaced:
    case TabStripModelChange::kSelectionOnly:
      break;
  }
}

void HeliumPinsService::OnTabWillBeRemoved(tabs::TabHandle tab_handle) {
  tabs::TabInterface* const tab = tab_handle.Get();
  BrowserWindowInterface* const browser = tab->GetBrowserWindowInterface();
  if (applying_changes_ || !IsSyncedBrowser(browser)) {
    return;
  }

  // Several tabs can be removed at once, so only look before the first one.
  TabStripModel* const model = browser->GetTabStripModel();
  if (!pending_removal_ || pending_removal_->model != model) {
    pending_removal_ = PendingRemoval{.model = model};
    for (HeliumPinsTabController* controller :
         GetPinnedTabControllers(browser)) {
      if (!IsHibernated(controller->tab().GetContents())) {
        pending_removal_->loaded_pins.push_back(controller->tab().GetHandle());
      }
    }
  }

  // Closed tabs lose their controller before OnTabStripModelChanged() is
  // called, so their pins are noted here.
  pending_removal_->removes_pin |=
      !HeliumPinsTabController::From(tab)->pin_id().empty();
}

void HeliumPinsService::OnTabPinnedStateChanged(tabs::TabHandle tab_handle) {
  tabs::TabInterface* const tab = tab_handle.Get();
  BrowserWindowInterface* const browser = tab->GetBrowserWindowInterface();
  if (applying_changes_ || !IsSyncedBrowser(browser)) {
    return;
  }

  // Drags pin and unpin tabs as they move them around, so the pin list only
  // changes once the drag is done.
  if (!CanChangePins(browser)) {
    drag_tracker_.AddPinChange(tab_handle);
    ScheduleReconcile(browser, kReconcileRetryDelay);
    return;
  }

  if (tab->IsPinned()) {
    AddPin(browser, tab);
  } else {
    RemovePin(tab);
  }
}

void HeliumPinsService::OnSplitTabChanged(const SplitTabChange& change) {
  BrowserWindowInterface* const browser =
      change.model->delegate()->GetBrowserWindowInterface();

  // Closing a window takes its splits apart, which the other windows keep.
  if (applying_changes_ || !IsSyncedBrowser(browser) ||
      change.model->closing_all() || browser->IsDeleteScheduled() ||
      browser_shutdown::HasShutdownStarted()) {
    return;
  }

  // Windows that pins were just added to, e.g. restored windows or a split
  // from Recently Closed, can show outdated splits until they're reconciled,
  // which must not replace the pin list's.
  if (std::ranges::contains(unreconciled_browsers_, browser,
                            &base::WeakPtr<BrowserWindowInterface>::get)) {
    return;
  }

  // Splits dragged between windows are handled once the drag is done.
  switch (change.type) {
    case SplitTabChange::Type::kAdded:
      if (change.GetAddedChange()->reason() ==
          SplitTabChange::SplitTabAddReason::kInsertedFromAnotherTabstrip) {
        return;
      }
      break;
    case SplitTabChange::Type::kRemoved:
      if (change.GetRemovedChange()->reason() ==
          SplitTabChange::SplitTabRemoveReason::kDetachedToAnotherTabstrip) {
        return;
      }

      // Removing a tab takes its split apart before OnTabStripModelChanged()
      // is called. Closed pins are added back hibernated, so their splits stay
      // in the pin list.
      if (pending_removal_ && pending_removal_->model == change.model) {
        return;
      }
      break;
    case SplitTabChange::Type::kVisualsChanged:
      if (change.GetVisualsChange()->is_intermediate()) {
        return;
      }
      break;
    case SplitTabChange::Type::kContentsChanged:
      break;
  }

  if (UpdateSplits(browser)) {
    SavePins();
    ScheduleReconcileOthers(browser);
  }
}

void HeliumPinsService::OnPersistentPinsChanged() {
  TabStripModelObserver::StopObservingAll(this);
  UpdatePinnedTabService();
  ProfileBrowserCollection* const browsers =
      ProfileBrowserCollection::GetForProfile(profile_);

  if (ArePersistentPinsEnabled(profile_)) {
    browsers->ForEach([this](BrowserWindowInterface* browser) {
      if (IsSyncedBrowser(browser)) {
        AdoptPins(browser);
      }
      return true;
    });

    // Replaces PinnedTabService's snapshot even if no window has pins.
    SavePins();
    browsers->ForEach([this](BrowserWindowInterface* browser) {
      OnBrowserCreated(browser);
      return true;
    });
    return;
  }

  pins_ = PinList();
  SavePins();
}

void HeliumPinsService::AdoptPins(BrowserWindowInterface* browser) {
  const std::vector<HeliumPinsTabController*> controllers =
      GetPinnedTabControllers(browser);

  // Pins keep their ids while sharing is off, so the ones that are still open
  // come back as they were.
  std::set<std::string> present;
  for (HeliumPinsTabController* controller : controllers) {
    const std::string& id = controller->pin_id();
    if (id.empty()) {
      continue;
    }

    if (pins_.Find(id) == pins_.end()) {
      pins_.insert(
          pins_.end(),
          {.id = id,
           .url = controller->pinned_url(),
           .container_id = GetContainerId(controller->tab().GetContents())});
    }
    present.insert(id);
  }

  // Tabs pinned meanwhile need ids before their splits are taken in.
  for (HeliumPinsTabController* controller : controllers) {
    if (!controller->pin_id().empty()) {
      continue;
    }

    content::WebContents* const contents = controller->tab().GetContents();
    const GURL url = GetPinnableUrl(contents);
    const std::string container_id = GetContainerId(contents);
    const auto match = std::ranges::find_if(pins_, [&](const Pin& pin) {
      return !present.contains(pin.id) &&
             PinMatches(profile_, pin, url, container_id);
    });
    if (match != pins_.end()) {
      controller->SetPin(match->id, match->url);
    } else {
      InsertNewPin(browser, controller);
    }
    present.insert(controller->pin_id());
  }

  UpdateSplits(browser);
}

void HeliumPinsService::UpdatePinnedTabService() {
  if (prefs_ && !ArePersistentPinsEnabled(profile_)) {
    pinned_tab_service_ = std::make_unique<PinnedTabService>(profile_);
  } else {
    pinned_tab_service_.reset();
  }
}

bool HeliumPinsService::IsSyncedBrowser(BrowserWindowInterface* browser) const {
  return HasPersistentPins(browser) && browser->GetProfile() == profile_;
}

std::vector<BrowserWindowInterface*> HeliumPinsService::GetSyncedBrowsers()
    const {
  std::vector<BrowserWindowInterface*> browsers;
  ProfileBrowserCollection::GetForProfile(profile_)->ForEach(
      [&browsers](BrowserWindowInterface* browser) {
        if (HasPersistentPins(browser) && !browser->IsDeleteScheduled()) {
          browsers.push_back(browser);
        }

        return true;
      });
  return browsers;
}

std::vector<HeliumPinsTabController*> HeliumPinsService::GetPinCopies(
    const std::string& id) const {
  std::vector<HeliumPinsTabController*> copies;
  for (BrowserWindowInterface* browser : GetSyncedBrowsers()) {
    for (HeliumPinsTabController* controller :
         GetPinnedTabControllers(browser)) {
      if (controller->pin_id() == id) {
        copies.push_back(controller);
      }
    }
  }

  return copies;
}

void HeliumPinsService::SavePins() {
  if (!prefs_) {
    return;
  }

  prefs_->SetList(prefs::kPinnedTabs, pins_.ToPref());

  // Pin list changes are rare, so write them right away.
  prefs_->CommitPendingWrite();
}

void HeliumPinsService::AddPin(BrowserWindowInterface* browser,
                               tabs::TabInterface* tab) {
  HeliumPinsTabController* const controller =
      HeliumPinsTabController::From(tab);
  if (pins_.Find(controller->pin_id()) != pins_.end()) {
    return;
  }

  InsertNewPin(browser, controller);

  // Splits are pinned as a whole.
  UpdateSplits(browser);
  SavePins();
  ScheduleReconcileOthers(browser);
}

void HeliumPinsService::RemovePin(tabs::TabInterface* tab) {
  HeliumPinsTabController* const controller =
      HeliumPinsTabController::From(tab);
  if (controller->pin_id().empty()) {
    return;
  }

  const std::string id = controller->pin_id();
  controller->ClearPin();
  UnpinEverywhere(id, tab->GetBrowserWindowInterface());
}

void HeliumPinsService::UnpinEverywhere(const std::string& id,
                                        BrowserWindowInterface* source) {
  const auto it = pins_.Find(id);
  if (it == pins_.end()) {
    return;
  }

  pins_.erase(it);
  SavePins();

  base::AutoReset<bool> applying_changes(&applying_changes_, true);
  for (HeliumPinsTabController* copy : GetPinCopies(id)) {
    // Loaded copies stay open as regular tabs. They are unpinned by a
    // Reconcile() instead, which keeps their splits. So are the copies in
    // source, as its tab strip may still be notifying its observers.
    BrowserWindowInterface* const browser =
        copy->tab().GetBrowserWindowInterface();
    if (browser == source || !IsHibernated(copy->tab().GetContents())) {
      ScheduleReconcile(browser);
      continue;
    }

    UnpinAndCloseCopy(copy);
  }
}

void HeliumPinsService::HandleDetachedPins() {
  std::vector<PinDragTracker::DetachedPin> detached =
      drag_tracker_.TakeDetachedPins();

  // Pins that become regular tabs, by window, so that they keep their order and
  // splits.
  std::map<BrowserWindowInterface*, std::vector<HeliumPinsTabController*>>
      to_unpin;
  std::vector<std::string> removed_ids;
  for (const PinDragTracker::DetachedPin& pin : detached) {
    tabs::TabInterface* const tab = pin.tab.Get();
    BrowserWindowInterface* const target =
        tab ? tab->GetBrowserWindowInterface() : nullptr;

    // The pin is still being dragged.
    if (IsSyncedBrowser(target) && !CanChangePins(target)) {
      drag_tracker_.AddDetachedPin(pin);
      continue;
    }

    // Its window gets a copy of the pin again, unless it's unpinned below.
    if (pin.source) {
      ScheduleReconcile(pin.source.get());
    }

    // Pins that were closed or went back to the pinned tabs of their window
    // stay pins.
    if (!IsSyncedBrowser(target) ||
        (target == pin.source.get() && tab->IsPinned())) {
      continue;
    }

    // A pin dropped among the pins of another window only moves there.
    const auto is_copy_in_target = [&](HeliumPinsTabController* copy) {
      return &copy->tab() != tab &&
             copy->tab().GetBrowserWindowInterface() == target;
    };
    if (tab->IsPinned() &&
        std::ranges::any_of(GetPinCopies(pin.id), is_copy_in_target)) {
      continue;
    }

    // Anywhere else, e.g. in a new window, it becomes a regular tab.
    to_unpin[target].push_back(HeliumPinsTabController::From(tab));
    removed_ids.push_back(pin.id);
  }

  {
    base::AutoReset<bool> applying_changes(&applying_changes_, true);
    for (auto& [target, copies] : to_unpin) {
      UnpinCopies(std::move(copies));
    }
  }

  for (const std::string& id : removed_ids) {
    UnpinEverywhere(id);
  }
}

void HeliumPinsService::HandleDraggedPinChanges() {
  std::vector<tabs::TabHandle> changes = drag_tracker_.TakePinChanges();
  for (tabs::TabHandle handle : changes) {
    tabs::TabInterface* const tab = handle.Get();
    BrowserWindowInterface* const browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!IsSyncedBrowser(browser)) {
      continue;
    }

    if (!CanChangePins(browser)) {
      drag_tracker_.AddPinChange(handle);
    } else if (tab->IsPinned()) {
      AddPin(browser, tab);
    } else {
      RemovePin(tab);
    }
  }
}

void HeliumPinsService::HandleDraggedReorders() {
  std::vector<base::WeakPtr<BrowserWindowInterface>> windows =
      drag_tracker_.TakeReorderedWindows();
  for (const base::WeakPtr<BrowserWindowInterface>& browser : windows) {
    if (!browser || browser->IsDeleteScheduled() ||
        !IsSyncedBrowser(browser.get())) {
      continue;
    }

    if (CanChangePins(browser.get())) {
      ReorderPins(browser.get());
    } else {
      drag_tracker_.AddReorderedWindow(browser);
    }
  }
}

void HeliumPinsService::CloseWindowsEmptiedByDrags() {
  // Tabs can still be dragged back while a drag is going on.
  if (!std::ranges::all_of(GetSyncedBrowsers(), CanChangePins)) {
    return;
  }

  std::vector<PinDragTracker::WindowEmptiedByDrag> windows =
      drag_tracker_.TakeWindowsEmptiedByDrags();
  for (const PinDragTracker::WindowEmptiedByDrag& window : windows) {
    BrowserWindowInterface* const browser = window.browser.get();
    if (!browser || browser->IsDeleteScheduled() || !IsSyncedBrowser(browser)) {
      continue;
    }

    // The tabs may have come back later in the drag, e.g. to be pinned.
    const bool tabs_returned =
        std::ranges::any_of(window.tabs, [browser](tabs::TabHandle handle) {
          tabs::TabInterface* const tab = handle.Get();
          return tab && tab->GetBrowserWindowInterface() == browser;
        });
    TabStripModel* const model = browser->GetTabStripModel();
    if (!tabs_returned && model->IndexOfFirstNonPinnedTab() == model->count()) {
      chrome::CloseWindow(browser);
    }
  }
}

void HeliumPinsService::ReorderPins(BrowserWindowInterface* browser) {
  // Positions in the pin list of the pins in browser, and their new order.
  std::vector<size_t> positions;
  std::vector<Pin> reordered;
  for (HeliumPinsTabController* controller : GetPinnedTabControllers(browser)) {
    const auto it = pins_.Find(controller->pin_id());

    // A pin can have two tabs in a window for a moment, e.g. while it's
    // dragged back in, so only its first one counts.
    if (it != pins_.end() &&
        !std::ranges::contains(reordered, it->id, &Pin::id)) {
      positions.push_back(it - pins_.begin());
      reordered.push_back(*it);
    }
  }

  // Pins missing from browser keep their positions.
  std::ranges::sort(positions);
  bool changed = false;
  for (size_t i = 0; i < positions.size(); ++i) {
    if (pins_[positions[i]].id != reordered[i].id) {
      pins_[positions[i]] = std::move(reordered[i]);
      changed = true;
    }
  }

  if (changed) {
    SavePins();
    ScheduleReconcileOthers(browser);
  }
}

size_t HeliumPinsService::GetNewPinPosition(BrowserWindowInterface* browser,
                                            tabs::TabInterface* tab) {
  size_t position = 0;
  for (HeliumPinsTabController* controller : GetPinnedTabControllers(browser)) {
    if (&controller->tab() == tab) {
      break;
    }

    const auto it = pins_.Find(controller->pin_id());
    if (it != pins_.end()) {
      position = it - pins_.begin() + 1;
    }
  }

  return position;
}

std::string HeliumPinsService::InsertNewPin(
    BrowserWindowInterface* browser,
    HeliumPinsTabController* controller) {
  tabs::TabInterface* const tab = &controller->tab();
  Pin pin{CreatePinId(), GetNewPinUrl(tab->GetContents())};
  pin.container_id = GetContainerId(tab->GetContents());
  pins_.insert(pins_.begin() + GetNewPinPosition(browser, tab), pin);
  controller->SetPin(pin.id, pin.url);

  // A tab without a committed page may still be redirecting, so its pin
  // takes the first page it commits.
  const content::NavigationEntry* const entry =
      tab->GetContents()->GetController().GetLastCommittedEntry();
  if (entry->IsInitialEntry()) {
    controller->FollowFirstCommit();
  }

  return pin.id;
}

void HeliumPinsService::ScheduleReconcile(BrowserWindowInterface* browser,
                                          base::TimeDelta delay) {
  if (browser &&
      !std::ranges::contains(pending_reconciles_, browser,
                             &base::WeakPtr<BrowserWindowInterface>::get)) {
    pending_reconciles_.push_back(browser->GetWeakPtr());
  }

  if (!reconcile_scheduled_) {
    reconcile_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&HeliumPinsService::ReconcilePending,
                       weak_factory_.GetWeakPtr()),
        delay);
  }
}

void HeliumPinsService::ScheduleReconcileOthers(
    BrowserWindowInterface* source) {
  for (BrowserWindowInterface* browser : GetSyncedBrowsers()) {
    if (browser != source) {
      ScheduleReconcile(browser);
    }
  }
}

void HeliumPinsService::ReconcilePending() {
  reconcile_scheduled_ = false;
  if (browser_shutdown::HasShutdownStarted()) {
    pending_reconciles_.clear();
    return;
  }

  // Windows in the middle of a drag, which a dragged tab can pass through, are
  // retried later. Tabs that the drag changed are handled once they are in a
  // window that isn't in the middle of a drag.
  std::vector<base::WeakPtr<BrowserWindowInterface>> pending =
      std::exchange(pending_reconciles_, {});
  HandleDetachedPins();
  HandleDraggedPinChanges();

  // Before the windows are reconciled, which would undo the moves.
  HandleDraggedReorders();
  for (const base::WeakPtr<BrowserWindowInterface>& browser : pending) {
    if (!browser || browser->IsDeleteScheduled() ||
        !IsSyncedBrowser(browser.get())) {
      continue;
    }

    if (CanChangePins(browser.get())) {
      Reconcile(browser.get());
    } else {
      ScheduleReconcile(browser.get(), kReconcileRetryDelay);
    }
  }

  CloseWindowsEmptiedByDrags();

  if (drag_tracker_.HasPendingResults()) {
    ScheduleReconcile(nullptr, kReconcileRetryDelay);
  }
}

void HeliumPinsService::Reconcile(BrowserWindowInterface* browser) {
  std::erase_if(unreconciled_browsers_,
                [browser](const base::WeakPtr<BrowserWindowInterface>& other) {
                  return !other || other.get() == browser;
                });
  base::AutoReset<bool> applying_changes(&applying_changes_, true);
  TabStripModel* const model = browser->GetTabStripModel();
  bool pins_changed = false;

  // Sort the pinned tabs of the window by their pin list entry.
  std::map<std::string, HeliumPinsTabController*> present;
  std::vector<HeliumPinsTabController*> unidentified;
  std::vector<HeliumPinsTabController*> to_unpin;
  std::vector<HeliumPinsTabController*> to_close;
  for (HeliumPinsTabController* controller : GetPinnedTabControllers(browser)) {
    const std::string& id = controller->pin_id();
    if (id.empty()) {
      unidentified.push_back(controller);
    } else if (pins_.Find(id) == pins_.end()) {
      // The pin was removed while this tab's window was closed.
      to_unpin.push_back(controller);
    } else if (auto it = present.find(id); it != present.end()) {
      // A duplicate, e.g. dragged in from another window.
      if (IsPreferredCopy(&controller->tab(), &it->second->tab())) {
        to_close.push_back(std::exchange(it->second, controller));
      } else {
        to_close.push_back(controller);
      }
    } else {
      present[id] = controller;
    }
  }

  // Pins without an id, e.g. from startup or extensions, are matched by URL.
  for (HeliumPinsTabController* controller : unidentified) {
    content::WebContents* const contents = controller->tab().GetContents();
    const GURL url = GetPinnableUrl(contents);
    const std::string container_id = GetContainerId(contents);
    auto match = std::ranges::find_if(pins_, [&](const Pin& pin) {
      return !present.contains(pin.id) &&
             PinMatches(profile_, pin, url, container_id);
    });

    // Pin lists saved before pins had ids kept the page URL of source views,
    // which sessions restore as view-source: URLs, so a migrated pin that no
    // restored tab was matched to yet takes one over.
    if (match == pins_.end() && GetPageUrl(url) != url) {
      match = std::ranges::find_if(pins_, [&](const Pin& pin) {
        return pin.url == GetPageUrl(url) &&
               unclaimed_migrated_pins_.contains(pin.id);
      });
      if (match != pins_.end()) {
        match->url = url;
        pins_changed = true;
      }
    }

    if (match != pins_.end()) {
      unclaimed_migrated_pins_.erase(match->id);
      controller->SetPin(match->id, match->url);
      present[match->id] = controller;

      // Pins opened at startup only have their URL.
      RequestHibernatedTitle(&controller->tab(), match->url);
    } else {
      present[InsertNewPin(browser, controller)] = controller;
      pins_changed = true;
    }
  }

  // Sessions saved before pins had ids restore pinned splits that the pin
  // list doesn't have yet.
  if (ImportLegacySplits(browser, unidentified)) {
    pins_changed = true;
  }

  for (HeliumPinsTabController* controller : to_close) {
    UnpinAndCloseCopy(controller);
  }

  UnpinCopies(std::move(to_unpin));

  // Tabs restored with their window can have an outdated pinned URL.
  for (const auto& [id, controller] : present) {
    UpdateCopyPinnedUrl(controller, pins_.Find(id)->url);
  }

  // Splits that the pin list no longer has are taken apart first, so that their
  // pins are put in place one by one below.
  RemoveStaleSplits(browser);

  // Add missing pins and restore the shared order. Splits are moved as a whole,
  // so that they aren't broken up.
  int next_index = 0;
  for (const Pin& pin : pins_) {
    const auto it = present.find(pin.id);
    if (it == present.end()) {
      // Pins that are being dragged around get their copy after the drag.
      if (drag_tracker_.HasDetachedPin(pin.id)) {
        continue;
      }

      const int index = std::min(next_index, model->IndexOfFirstNonPinnedTab());
      InsertHibernatedPin(browser, index, pin);
      next_index = index + 1;
      continue;
    }

    tabs::TabInterface* const tab = &it->second->tab();
    const int index = model->GetIndexOfTab(tab);

    // The tab's split was already put in place with another of its pins.
    if (index < next_index) {
      continue;
    }

    if (const std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
      const std::vector<tabs::TabInterface*> split_tabs =
          model->GetSplitData(*split)->ListTabs();
      if (model->GetIndexOfTab(split_tabs.front()) != next_index) {
        model->MoveSplitTo(*split, next_index, /*pinned=*/true,
                           /*group_id=*/std::nullopt);
      }

      // The tabs inside the split are in the order of their pins, too.
      if (split_tabs.front() != tab) {
        model->ReverseTabsInSplit(*split);
      }

      next_index += split_tabs.size();
    } else {
      if (index != next_index) {
        model->MoveWebContentsAt(index, next_index,
                                 /*select_after_move=*/false);
      }

      ++next_index;
    }
  }

  ReconcileSplits(browser);

  if (pins_changed) {
    SavePins();
    ScheduleReconcileOthers(browser);
  }
}

void HeliumPinsService::RemoveStaleSplits(BrowserWindowInterface* browser) {
  TabStripModel* const model = browser->GetTabStripModel();
  const auto find_pin = [this](tabs::TabInterface* tab) -> const Pin* {
    HeliumPinsTabController* const controller =
        HeliumPinsTabController::From(tab);
    const auto it = pins_.Find(controller->pin_id());
    return it == pins_.end() ? nullptr : &*it;
  };

  // Unsplit pinned splits that aren't in the pin list, and update the others.
  for (const split_tabs::SplitTabId& split_id : model->ListSplits()) {
    split_tabs::SplitTabData* const data = model->GetSplitData(split_id);
    const std::vector<tabs::TabInterface*> members = data->ListTabs();
    if (!members.front()->IsPinned()) {
      continue;
    }

    const Pin* const pin = find_pin(members.front());
    if (!pin || pin->split.empty() ||
        std::ranges::any_of(members, [&](tabs::TabInterface* tab) {
          const Pin* const member_pin = find_pin(tab);
          return !member_pin || member_pin->split != pin->split;
        })) {
      model->RemoveSplit(split_id);
      continue;
    }

    const split_tabs::SplitTabVisualData& visual_data = pin->split_visual_data;
    if (data->visual_data()->split_layout() != visual_data.split_layout()) {
      model->UpdateSplitLayout(split_id, visual_data.split_layout());
    }

    if (data->visual_data()->split_ratio() != visual_data.split_ratio()) {
      model->UpdateSplitRatio(split_id, visual_data.split_ratio());
    }
  }
}

bool HeliumPinsService::UpdateSplits(BrowserWindowInterface* browser) {
  TabStripModel* const model = browser->GetTabStripModel();

  // The first pin of each split in browser.
  std::map<split_tabs::SplitTabId, std::string> first_pins;
  bool changed = false;
  for (HeliumPinsTabController* controller : GetPinnedTabControllers(browser)) {
    const auto it = pins_.Find(controller->pin_id());
    if (it == pins_.end()) {
      continue;
    }

    std::string split;
    split_tabs::SplitTabVisualData visual_data;
    if (const std::optional<split_tabs::SplitTabId> split_id =
            controller->tab().GetSplit()) {
      split = first_pins.try_emplace(*split_id, it->id).first->second;
      visual_data = *model->GetSplitData(*split_id)->visual_data();
    }

    if (it->split != split || it->split_visual_data != visual_data) {
      it->split = std::move(split);
      it->split_visual_data = visual_data;
      changed = true;
    }
  }

  return changed;
}

void HeliumPinsService::ReconcileSplits(BrowserWindowInterface* browser) {
  TabStripModel* const model = browser->GetTabStripModel();
  std::map<std::string, tabs::TabInterface*> pin_tabs;
  for (HeliumPinsTabController* controller : GetPinnedTabControllers(browser)) {
    pin_tabs[controller->pin_id()] = &controller->tab();
  }

  // Split the pins that are split in the pin list.
  for (size_t i = 0; i + 1 < pins_.size(); ++i) {
    const Pin& first = pins_[i];
    const Pin& second = pins_[i + 1];
    if (first.split != first.id || second.split != first.id) {
      continue;
    }

    tabs::TabInterface* const first_tab =
        base::FindPtrOrNull(pin_tabs, first.id);
    tabs::TabInterface* const second_tab =
        base::FindPtrOrNull(pin_tabs, second.id);
    if (!first_tab || !second_tab || first_tab->IsSplit() ||
        second_tab->IsSplit()) {
      continue;
    }

    std::vector<int> indices = {model->GetIndexOfTab(first_tab),
                                model->GetIndexOfTab(second_tab)};
    std::ranges::sort(indices);
    model->RestoreSplit(split_tabs::SplitTabId::GenerateNew(), indices,
                        first.split_visual_data);
  }
}

bool HeliumPinsService::ImportLegacySplits(
    BrowserWindowInterface* browser,
    const std::vector<HeliumPinsTabController*>& restored) {
  TabStripModel* const model = browser->GetTabStripModel();
  bool changed = false;
  for (HeliumPinsTabController* controller : restored) {
    const std::optional<split_tabs::SplitTabId> split_id =
        controller->tab().GetSplit();
    if (!split_id) {
      continue;
    }

    // Each split is imported once, with its first tab.
    split_tabs::SplitTabData* const data = model->GetSplitData(*split_id);
    const std::vector<tabs::TabInterface*> members = data->ListTabs();
    if (members.front() != &controller->tab()) {
      continue;
    }

    // Only splits of restored tabs whose pins aren't split yet are imported.
    std::vector<std::string> ids;
    for (tabs::TabInterface* member : members) {
      HeliumPinsTabController* const member_controller =
          HeliumPinsTabController::From(member);
      const auto it = std::ranges::contains(restored, member_controller)
                          ? pins_.Find(member_controller->pin_id())
                          : pins_.end();
      if (it == pins_.end() || !it->split.empty()) {
        break;
      }

      ids.push_back(it->id);
    }

    if (ids.size() != members.size()) {
      continue;
    }

    // The pins of a split follow each other in the pin list.
    for (size_t i = 1; i < ids.size(); ++i) {
      const auto it = pins_.Find(ids[i]);
      Pin pin = std::move(*it);
      pins_.erase(it);
      pins_.insert(pins_.Find(ids[i - 1]) + 1, std::move(pin));
    }

    for (const std::string& id : ids) {
      const auto it = pins_.Find(id);
      it->split = ids.front();
      it->split_visual_data = *data->visual_data();
    }

    changed = true;
  }

  return changed;
}

void HeliumPinsService::InsertHibernatedPin(BrowserWindowInterface* browser,
                                            int index,
                                            const Pin& pin) {
  // Show the title of another copy that's still at the pinned URL. Copies made
  // before the page had a title have none.
  std::u16string title;
  for (HeliumPinsTabController* copy : GetPinCopies(pin.id)) {
    content::WebContents* const copy_contents = copy->tab().GetContents();
    const content::NavigationEntry* const entry =
        copy_contents->GetController().GetLastCommittedEntry();
    if (GetPinnableUrl(copy_contents) == pin.url &&
        !entry->GetTitle().empty()) {
      title = entry->GetTitle();
      break;
    }
  }

  content::WebContents* const contents =
      chrome::AddDeferredTab(browser, pin.url, title, index, /*pin=*/true,
                             base::OptionalToPtr(
                                 GetPinStoragePartitionConfig(profile_, pin)));
  tabs::TabInterface* const tab = tabs::TabInterface::GetFromContents(contents);
  HeliumPinsTabController::From(tab)->SetPin(pin.id, pin.url);

  // Without a copy to take it from, the title comes from history.
  RequestHibernatedTitle(tab, pin.url);
}

void HeliumPinsService::RequestHibernatedTitle(tabs::TabInterface* tab,
                                               const GURL& url) {
  if (!history_ || !GetUntitledHibernatedEntry(tab, url)) {
    return;
  }

  history_->QueryURL(url,
                     base::BindOnce(&SetHibernatedTitle, tab->GetHandle(), url),
                     &history_tasks_);
}

}  // namespace helium_pins
