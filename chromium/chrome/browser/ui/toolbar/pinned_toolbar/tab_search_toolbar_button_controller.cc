// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/toolbar/pinned_toolbar/tab_search_toolbar_button_controller.h"

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/tab_search_bubble_host.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions.h"
#include "ui/actions/actions.h"

namespace {

constexpr base::TimeDelta kHideTabSearchButtonDelay = base::Seconds(2);

}  // namespace

DEFINE_USER_DATA(TabSearchToolbarButtonController);

// static
TabSearchToolbarButtonController* TabSearchToolbarButtonController::From(
    BrowserWindowInterface* browser_window) {
  return Get(browser_window->GetUnownedUserDataHost());
}

TabSearchToolbarButtonController::TabSearchToolbarButtonController(
    BrowserWindowInterface* browser_window,
    BrowserView* browser_view)
    : browser_view_(browser_view),
      scoped_unowned_user_data_(browser_window->GetUnownedUserDataHost(),
                                *this) {
  browser_view_->UpdateTabSearchBubbleHost();
}

TabSearchToolbarButtonController::~TabSearchToolbarButtonController() = default;

void TabSearchToolbarButtonController::PrepareToShowBubble() {
  weak_ptr_factory_.InvalidateWeakPtrs();

  PinnedToolbarActions* const pinned_actions = GetPinnedToolbarActions();
  if (pinned_actions && !pinned_actions->IsActionPinned(kActionTabSearch)) {
    pinned_actions->ShowActionEphemerallyInToolbar(kActionTabSearch, true);
  }
}

void TabSearchToolbarButtonController::UpdateBubbleHost(
    TabSearchBubbleHost* bubble_host) {
  tab_search_bubble_host_observation_.Reset();
  if (bubble_host) {
    tab_search_bubble_host_observation_.Observe(bubble_host);
  }
}

void TabSearchToolbarButtonController::OnBubbleInitializing() {
  actions::ActionItem* const action_item = GetTabSearchActionItem();
  CHECK(action_item);
  action_item->SetIsShowingBubble(true);

  PrepareToShowBubble();
}

void TabSearchToolbarButtonController::OnBubbleDestroying() {
  actions::ActionItem* const action_item = GetTabSearchActionItem();
  CHECK(action_item);
  action_item->SetIsShowingBubble(false);

  PinnedToolbarActions* const pinned_actions = GetPinnedToolbarActions();
  if (!pinned_actions || pinned_actions->IsActionPinned(kActionTabSearch)) {
    return;
  }

  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&TabSearchToolbarButtonController::
                         MaybeHideActionEphemerallyInToolbar,
                     weak_ptr_factory_.GetWeakPtr()),
      kHideTabSearchButtonDelay);
}

void TabSearchToolbarButtonController::OnHostDestroying() {
  UpdateBubbleHost(nullptr);
}

actions::ActionItem*
TabSearchToolbarButtonController::GetTabSearchActionItem() {
  return actions::ActionManager::Get().FindAction(
      kActionTabSearch,
      BrowserActions::From(browser_view_->browser())->root_action_item());
}

PinnedToolbarActions*
TabSearchToolbarButtonController::GetPinnedToolbarActions() {
  ToolbarButtonProvider* const provider =
      browser_view_->toolbar_button_provider();
  return provider ? provider->GetPinnedToolbarActions() : nullptr;
}

void TabSearchToolbarButtonController::MaybeHideActionEphemerallyInToolbar() {
  actions::ActionItem* const action_item = GetTabSearchActionItem();
  PinnedToolbarActions* const pinned_actions = GetPinnedToolbarActions();
  if (!action_item || !pinned_actions || action_item->GetIsShowingBubble() ||
      pinned_actions->IsActionPinned(kActionTabSearch)) {
    return;
  }

  pinned_actions->ShowActionEphemerallyInToolbar(kActionTabSearch, false);
}
