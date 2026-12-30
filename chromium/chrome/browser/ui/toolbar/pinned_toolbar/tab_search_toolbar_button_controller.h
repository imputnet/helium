// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TOOLBAR_PINNED_TOOLBAR_TAB_SEARCH_TOOLBAR_BUTTON_CONTROLLER_H_
#define CHROME_BROWSER_UI_TOOLBAR_PINNED_TOOLBAR_TAB_SEARCH_TOOLBAR_BUTTON_CONTROLLER_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/toolbar/pinned_toolbar/pinned_toolbar_actions_model.h"
#include "chrome/browser/ui/views/tab_search_bubble_host_observer.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

namespace actions {
class ActionItem;
}  // namespace actions

class BrowserView;
class BrowserWindowInterface;
class PinnedToolbarActions;
class TabSearchBubbleHost;

class TabSearchToolbarButtonController
    : public TabSearchBubbleHostObserver,
      public PinnedToolbarActionsModel::Observer {
 public:
  DECLARE_USER_DATA(TabSearchToolbarButtonController);

  static TabSearchToolbarButtonController* From(
      BrowserWindowInterface* browser_window);

  TabSearchToolbarButtonController(BrowserWindowInterface* browser_window,
                                   BrowserView* browser_view);
  ~TabSearchToolbarButtonController() override;

  TabSearchToolbarButtonController(
      const TabSearchToolbarButtonController&) = delete;
  TabSearchToolbarButtonController& operator=(
      const TabSearchToolbarButtonController&) = delete;

  void PrepareToShowBubble();
  void CancelPendingEphemeralButton();
  void UpdateBubbleHost(TabSearchBubbleHost* bubble_host);

  base::OneShotTimer* hide_button_timer_for_testing() {
    return &hide_button_timer_;
  }

  // TabSearchBubbleHostObserver:
  void OnBubbleInitializing() override;
  void OnBubbleDestroying() override;
  void OnHostDestroying() override;

  // PinnedToolbarActionsModel::Observer:
  void OnActionsChanged() override;

 private:
  actions::ActionItem* GetTabSearchActionItem();
  PinnedToolbarActions* GetPinnedToolbarActions();
  bool IsTabSearchPinned() const;
  void SyncButtonVisibility();
  void MaybeHideEphemeralButton();

  const raw_ptr<BrowserView> browser_view_;
  raw_ptr<PinnedToolbarActionsModel> model_ = nullptr;
  bool is_ephemerally_shown_ = false;

  ui::ScopedUnownedUserData<TabSearchToolbarButtonController>
      scoped_unowned_user_data_;

  base::OneShotTimer hide_button_timer_;

  base::ScopedObservation<TabSearchBubbleHost, TabSearchBubbleHostObserver>
      tab_search_bubble_host_observation_{this};

  base::ScopedObservation<PinnedToolbarActionsModel,
                          PinnedToolbarActionsModel::Observer>
      pinned_actions_model_observation_{this};
};

#endif  // CHROME_BROWSER_UI_TOOLBAR_PINNED_TOOLBAR_TAB_SEARCH_TOOLBAR_BUTTON_CONTROLLER_H_
