// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_HELIUM_PINS_SERVICE_H_
#define CHROME_BROWSER_UI_TABS_HELIUM_PINS_SERVICE_H_

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/tabs/helium_pins_drag_tracker.h"
#include "chrome/browser/ui/tabs/helium_pins_list.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/keyed_service/core/keyed_service.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/storage_partition_config.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class PinnedTabService;
class PrefService;
class Profile;
class ProfileBrowserCollection;
class TabStripModel;

namespace history {
class HistoryService;
}  // namespace history

namespace helium_pins {

class HeliumPinsTabController;

// Keeps the pinned tabs of a profile's normal windows in sync with its pin
// list. Each window has its own tab for every pin, a copy of the pin; missing
// copies are added hibernated.
class HeliumPinsService : public KeyedService,
                          public BrowserCollectionObserver,
                          public TabStripModelObserver {
 public:
  // The pin list is loaded from prefs and saved to them on every change, and
  // hibernated pins take their titles from history. Without prefs, the profile
  // starts without pins and they aren't saved.
  HeliumPinsService(Profile* profile,
                    PrefService* prefs,
                    history::HistoryService* history);
  HeliumPinsService(const HeliumPinsService&) = delete;
  HeliumPinsService& operator=(const HeliumPinsService&) = delete;
  ~HeliumPinsService() override;

  // Clears the pin list and unpins the copies of all pins in place, e.g. when
  // settings are reset.
  void UnpinAll();

  // KeyedService:
  void Shutdown() override;

  // Returns the storage partition of the pin id's container, if it has one
  // that can be used.
  std::optional<content::StoragePartitionConfig> GetStoragePartitionConfig(
      const std::string& id);

  // Replaces the URL of the pin id in the pin list and in all its tabs.
  void SetPinnedUrl(const std::string& id, const GURL& url);

 private:
  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabWillBeRemoved(tabs::TabInterface* tab, int index) override;
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;

  void OnPersistentPinsChanged();

  // Takes the pins of browser into the pin list when sharing is turned on.
  void AdoptPins(BrowserWindowInterface* browser);

  void UpdatePinnedTabService();

  // Returns whether browser is a normal window of the profile.
  bool IsSyncedBrowser(BrowserWindowInterface* browser) const;
  std::vector<BrowserWindowInterface*> GetSyncedBrowsers() const;

  // Returns the copies of the pin id in all synced windows.
  std::vector<HeliumPinsTabController*> GetPinCopies(
      const std::string& id) const;

  void SavePins();

  // Handles the user pinning or unpinning tab in browser.
  void AddPin(BrowserWindowInterface* browser, tabs::TabInterface* tab);
  void RemovePin(tabs::TabInterface* tab);

  // Removes the pin id from the pin list and closes its hibernated copies.
  // Loaded copies and copies in source, the window it was unpinned in, become
  // regular tabs.
  void UnpinEverywhere(const std::string& id,
                       BrowserWindowInterface* source = nullptr);

  // Turns pins that left their window into regular tabs, unless they were
  // dropped among the pins of another window.
  void HandleDetachedPins();

  // Adds or removes the pins of tabs that were pinned or unpinned by a drag.
  void HandleDraggedPinChanges();

  // Takes the order of the pins in windows where a drag moved them.
  void HandleDraggedReorders();

  // Closes the windows that were left with only hibernated pins after a drag,
  // unless tabs were dragged back into them.
  void CloseWindowsEmptiedByDrags();

  // Takes the order of the pins in browser after the user moved one.
  void ReorderPins(BrowserWindowInterface* browser);

  // Returns the pin list position for a new pin tab in browser, right
  // after the pin preceding it there.
  size_t GetNewPinPosition(BrowserWindowInterface* browser,
                           tabs::TabInterface* tab);

  // Adds a new pin for the tab of controller to the pin list, right after the
  // pin preceding it in browser, and links the tab to it. Returns the pin's
  // id.
  std::string InsertNewPin(BrowserWindowInterface* browser,
                           HeliumPinsTabController* controller);

  // Posts a Reconcile() of browser, after delay if given, or adds browser
  // to the one that is already posted. Without browser, only retries handling
  // the results of a drag.
  void ScheduleReconcile(BrowserWindowInterface* browser,
                         base::TimeDelta delay = base::TimeDelta());
  void ScheduleReconcileOthers(BrowserWindowInterface* source);
  void ReconcilePending();

  // Makes the pinned tabs of browser match the pin list.
  void Reconcile(BrowserWindowInterface* browser);

  // Unsplits the pinned splits of browser that the pin list doesn't have, and
  // updates the layout of the others.
  void RemoveStaleSplits(BrowserWindowInterface* browser);

  // Takes the pinned splits of browser into the pin list. Returns whether
  // the pin list changed.
  bool UpdateSplits(BrowserWindowInterface* browser);

  // Splits the pins of browser that are split in the pin list, once
  // RemoveStaleSplits() took the stale splits apart.
  void ReconcileSplits(BrowserWindowInterface* browser);

  // Takes the pinned splits made of restored tabs, which had no pin ids, into
  // the pin list. Returns whether the pin list changed.
  bool ImportLegacySplits(
      BrowserWindowInterface* browser,
      const std::vector<HeliumPinsTabController*>& restored);

  // Adds a hibernated copy of pin at index of browser.
  void InsertHibernatedPin(BrowserWindowInterface* browser,
                           int index,
                           const Pin& pin);

  // Gives the hibernated tab at url the title that history has for url,
  // unless it already has one.
  void RequestHibernatedTitle(tabs::TabInterface* tab, const GURL& url);

  const raw_ptr<Profile> profile_;
  const raw_ptr<PrefService> prefs_;
  const raw_ptr<history::HistoryService> history_;

  PinList pins_;

  // True while this class modifies tab strips itself.
  bool applying_changes_ = false;

  PinDragTracker drag_tracker_;

  // Tabs that are being removed from a tab strip, between
  // OnTabWillBeRemoved() and OnTabStripModelChanged().
  struct PendingRemoval {
    raw_ptr<TabStripModel> model = nullptr;

    // The pins of the tab strip that were loaded before the first tab was
    // removed.
    std::vector<tabs::TabHandle> loaded_pins;

    // Whether a pin is among the removed tabs.
    bool removes_pin = false;
  };
  std::optional<PendingRemoval> pending_removal_;

  std::vector<base::WeakPtr<BrowserWindowInterface>> pending_reconciles_;
  bool reconcile_scheduled_ = false;

  // Windows that haven't been reconciled since they were created or since pins
  // were inserted into them, whose splits may be outdated.
  std::vector<base::WeakPtr<BrowserWindowInterface>> unreconciled_browsers_;

  // Pins migrated from a list saved before pins had ids that no restored tab
  // was matched to yet.
  std::set<std::string> unclaimed_migrated_pins_;

  base::ScopedObservation<ProfileBrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};

  PrefChangeRegistrar pref_change_registrar_;
  std::unique_ptr<PinnedTabService> pinned_tab_service_;

  // History lookups of hibernated pins' titles.
  base::CancelableTaskTracker history_tasks_;

  base::WeakPtrFactory<HeliumPinsService> weak_factory_{this};
};

}  // namespace helium_pins

#endif  // CHROME_BROWSER_UI_TABS_HELIUM_PINS_SERVICE_H_
