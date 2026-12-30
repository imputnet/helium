// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/toolbar/pinned_toolbar/tab_search_toolbar_button_controller.h"

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/time/time.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/toolbar/pinned_toolbar/pinned_toolbar_actions_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/toolbar_button_provider.h"
#include "chrome/browser/ui/views/tab_search_bubble_host.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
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
      model_(PinnedToolbarActionsModel::Get(browser_view->GetProfile())),
      scoped_unowned_user_data_(browser_window->GetUnownedUserDataHost(),
                                *this) {
  if (model_) {
    pinned_actions_model_observation_.Observe(model_);
  }
  browser_view_->UpdateTabSearchBubbleHost();
  SyncButtonVisibility();
}

TabSearchToolbarButtonController::~TabSearchToolbarButtonController() = default;

void TabSearchToolbarButtonController::PrepareToShowBubble() {
  hide_button_timer_.Stop();
  if (!IsTabSearchPinned()) {
    is_ephemerally_shown_ = true;
  }
  SyncButtonVisibility();
}

void TabSearchToolbarButtonController::CancelPendingEphemeralButton() {
  if (actions::ActionItem* const action_item = GetTabSearchActionItem();
      action_item && action_item->GetIsShowingBubble()) {
    return;
  }
  hide_button_timer_.Stop();
  is_ephemerally_shown_ = false;
  SyncButtonVisibility();
}

void TabSearchToolbarButtonController::UpdateBubbleHost(
    TabSearchBubbleHost* bubble_host) {
  const bool is_same_host =
      bubble_host
          ? tab_search_bubble_host_observation_.IsObservingSource(bubble_host)
          : !tab_search_bubble_host_observation_.IsObserving();
  if (!is_same_host) {
    tab_search_bubble_host_observation_.Reset();
    if (bubble_host) {
      tab_search_bubble_host_observation_.Observe(bubble_host);
    }
    hide_button_timer_.Stop();
    is_ephemerally_shown_ = false;
    if (actions::ActionItem* const action_item = GetTabSearchActionItem()) {
      action_item->SetIsShowingBubble(bubble_host &&
                                      bubble_host->IsBubbleShowing());
    }
  }
  SyncButtonVisibility();
}

void TabSearchToolbarButtonController::OnBubbleInitializing() {
  actions::ActionItem* const action_item = GetTabSearchActionItem();
  CHECK(action_item);
  action_item->SetIsShowingBubble(true);

  PrepareToShowBubble();
}

void TabSearchToolbarButtonController::OnBubbleDestroying() {
  if (actions::ActionItem* const action_item = GetTabSearchActionItem()) {
    action_item->SetIsShowingBubble(false);
  }
  browser_view_->zen_mode().UpdateRevealFromCursor();

  if (IsTabSearchPinned()) {
    hide_button_timer_.Stop();
    is_ephemerally_shown_ = false;
    SyncButtonVisibility();
    return;
  }

  if (!is_ephemerally_shown_) {
    return;
  }

  hide_button_timer_.Start(
      FROM_HERE, kHideTabSearchButtonDelay,
      base::BindOnce(
          &TabSearchToolbarButtonController::MaybeHideEphemeralButton,
          base::Unretained(this)));
}

void TabSearchToolbarButtonController::OnHostDestroying() {
  UpdateBubbleHost(nullptr);
}

void TabSearchToolbarButtonController::OnActionsChanged() {
  if (IsTabSearchPinned()) {
    hide_button_timer_.Stop();
    is_ephemerally_shown_ = false;
    SyncButtonVisibility();
    return;
  }

  actions::ActionItem* const action_item = GetTabSearchActionItem();
  if (action_item && action_item->GetIsShowingBubble()) {
    // Keep the temporary anchor alive until the currently open bubble closes.
    hide_button_timer_.Stop();
    is_ephemerally_shown_ = true;
  }
  SyncButtonVisibility();
}

actions::ActionItem*
TabSearchToolbarButtonController::GetTabSearchActionItem() {
  if (!browser_view_->browser()) {
    return nullptr;
  }
  auto* const browser_actions = BrowserActions::From(browser_view_->browser());
  if (!browser_actions) {
    return nullptr;
  }
  return actions::ActionManager::Get().FindAction(
      kActionTabSearch, browser_actions->root_action_item());
}

PinnedToolbarActions*
TabSearchToolbarButtonController::GetPinnedToolbarActions() {
  ToolbarButtonProvider* const provider =
      browser_view_->toolbar_button_provider();
  return provider ? provider->GetPinnedToolbarActions() : nullptr;
}

bool TabSearchToolbarButtonController::IsTabSearchPinned() const {
  return model_ && model_->Contains(kActionTabSearch);
}

void TabSearchToolbarButtonController::SyncButtonVisibility() {
  const bool pinned = IsTabSearchPinned();
  const bool in_sidebar = browser_view_->IsToolbarInSidebar();
  browser_view_->SetSidebarTabSearchButtonVisible(
      pinned || (in_sidebar && is_ephemerally_shown_));

  if (!in_sidebar) {
    if (PinnedToolbarActions* const pinned_actions =
            GetPinnedToolbarActions()) {
      pinned_actions->ShowActionEphemerallyInToolbar(
          kActionTabSearch, !pinned && is_ephemerally_shown_);
    }
  }
}

void TabSearchToolbarButtonController::MaybeHideEphemeralButton() {
  actions::ActionItem* const action_item = GetTabSearchActionItem();
  if (IsTabSearchPinned() ||
      (action_item && action_item->GetIsShowingBubble())) {
    return;
  }

  if (browser_view_->IsToolbarInSidebar()) {
    if (ToolbarButton* const button =
            browser_view_->GetSidebarTabSearchButton();
        button && button->IsMenuShowing()) {
      // Defer hiding while the user interacts with the button's context menu.
      hide_button_timer_.Start(
          FROM_HERE, kHideTabSearchButtonDelay,
          base::BindOnce(
              &TabSearchToolbarButtonController::MaybeHideEphemeralButton,
              base::Unretained(this)));
      return;
    }
  }

  is_ephemerally_shown_ = false;
  SyncButtonVisibility();
}
