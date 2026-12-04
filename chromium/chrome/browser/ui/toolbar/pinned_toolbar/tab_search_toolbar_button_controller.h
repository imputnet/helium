// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TOOLBAR_PINNED_TOOLBAR_TAB_SEARCH_TOOLBAR_BUTTON_CONTROLLER_H_
#define CHROME_BROWSER_UI_TOOLBAR_PINNED_TOOLBAR_TAB_SEARCH_TOOLBAR_BUTTON_CONTROLLER_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/views/tab_search_bubble_host_observer.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

namespace actions {
class ActionItem;
}  // namespace actions

class BrowserView;
class BrowserWindowInterface;
class PinnedToolbarActions;
class TabSearchBubbleHost;

class TabSearchToolbarButtonController : public TabSearchBubbleHostObserver {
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
  void UpdateBubbleHost(TabSearchBubbleHost* bubble_host);

  // TabSearchBubbleHostObserver:
  void OnBubbleInitializing() override;
  void OnBubbleDestroying() override;
  void OnHostDestroying() override;

 private:
  actions::ActionItem* GetTabSearchActionItem();
  PinnedToolbarActions* GetPinnedToolbarActions();
  void MaybeHideActionEphemerallyInToolbar();

  const raw_ptr<BrowserView> browser_view_;

  ui::ScopedUnownedUserData<TabSearchToolbarButtonController>
      scoped_unowned_user_data_;

  base::ScopedObservation<TabSearchBubbleHost, TabSearchBubbleHostObserver>
      tab_search_bubble_host_observation_{this};

  base::WeakPtrFactory<TabSearchToolbarButtonController> weak_ptr_factory_{
      this};
};

#endif  // CHROME_BROWSER_UI_TOOLBAR_PINNED_TOOLBAR_TAB_SEARCH_TOOLBAR_BUTTON_CONTROLLER_H_
