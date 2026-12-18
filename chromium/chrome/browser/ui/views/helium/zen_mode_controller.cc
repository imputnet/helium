// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/helium/zen_mode_controller.h"

#include "base/i18n/rtl.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/helium/helium_layout_state_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/toasts/toast_view.h"
#include "chrome/browser/ui/views/animations/tab_strip_animations.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/browser/ui/views/tab_search_bubble_host.h"
#include "chrome/browser/ui/views/toolbar/app_menu_control.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "ui/display/screen.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/event_monitor.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_class_properties.h"

#if BUILDFLAG(IS_MAC)
#include "chrome/browser/ui/fullscreen_util_mac.h"
#endif

namespace {
constexpr int kRevealTriggerThickness = 6;
constexpr int kDragRevealTriggerThickness = 16;
constexpr int kChromeHoverLeeway = 8;
constexpr base::TimeDelta kRevealAnimationDuration = base::Milliseconds(200);
constexpr base::TimeDelta kCursorExitGracePeriod = base::Milliseconds(3000);
constexpr base::TimeDelta kHoverExitGracePeriod = base::Milliseconds(150);

}  // namespace

ZenModeController::ZenModeController(BrowserView& view)
    : views::AnimationDelegateViews(&view),
      view_(view),
      top_chrome_animation_(this),
      side_chrome_animation_(this) {
  // AnimationDelegateViews drives a single container from the compositor, so
  // both reveal animations share one to tick at the display's refresh rate.
  auto animation_container = base::MakeRefCounted<gfx::AnimationContainer>();

  for (auto* animation : {&top_chrome_animation_, &side_chrome_animation_}) {
    animation->SetContainer(animation_container.get());
    animation->SetSlideDuration(
        gfx::Animation::RichAnimationDuration(kRevealAnimationDuration));
    animation->SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN_3);
    animation->Reset(1);
  }

  registrar_.Init(view.GetProfile()->GetPrefs());
  registrar_.Add(
      prefs::kHeliumZenModeSidebarPinned,
      base::BindRepeating(&ZenModeController::OnSideChromePinnedPrefChanged,
                          base::Unretained(this)));
  registrar_.Add(
      prefs::kHeliumZenModeTopChromePinned,
      base::BindRepeating(&ZenModeController::OnTopChromePinnedPrefChanged,
                          base::Unretained(this)));
}

ZenModeController::~ZenModeController() = default;

ZenModeState ZenModeController::GetState() const {
  return {.enabled = UsesRevealAnimations(),
          .top_pinned = IsTopChromePinned(),
          .side_pinned = IsSideChromePinned(),
          .top_chrome_ratio = GetTopChromeRevealRatio(),
          .side_chrome_ratio = GetSideChromeRevealRatio()};
}

void ZenModeController::AddedToWidget(AppMenuControl* app_menu) {
  if (app_menu) {
    app_menu_control_observation_.Observe(app_menu);
  }

  tab_dragging_subscription_ =
      view_->browser_widget()->RegisterTabDraggingStatusChanged(
          base::IgnoreArgs<bool>(
              base::BindRepeating(&ZenModeController::OnTabDragStateChanged,
                                  base::Unretained(this))));
}

void ZenModeController::RemovedFromWidget() {
  cursor_exit_timer_.Stop();
  event_monitor_.reset();
  app_menu_control_observation_.Reset();
  tab_dragging_subscription_ = {};
}

void ZenModeController::OnFullscreenStateChanging() {
#if BUILDFLAG(IS_MAC)
  reveal_paused_ = true;
  cursor_exit_timer_.Stop();
#endif
}

void ZenModeController::OnFullscreenStateChanged() {
#if BUILDFLAG(IS_MAC)
  reveal_paused_ = false;
  last_cursor_.reset();
#endif
  UpdateState();
}

void ZenModeController::OnWindowDeactivated() {
  UpdateReveal(/*reveal_top=*/false, /*reveal_side=*/false);
}

float ZenModeController::GetTopChromeRevealRatio() const {
  if (!enabled_) {
    return 1.f;
  }

  return view_->IsToolbarInSidebar() ? 0.f
                                     : top_chrome_animation_.GetCurrentValue();
}

float ZenModeController::GetSideChromeRevealRatio() const {
  if (!enabled_) {
    return 1.f;
  }

  if (!view_->ShouldDrawVerticalTabStrip()) {
    return 0.f;
  }

  return side_chrome_animation_.GetCurrentValue();
}

bool ZenModeController::IsSideChromePinned() const {
  if (view_->IsToolbarInSidebar() && !IsEnabled()) {
    return !sidebar_auto_hide_;
  }
  return enabled_ && view_->GetProfile()->GetPrefs()->GetBoolean(
                         prefs::kHeliumZenModeSidebarPinned);
}

bool ZenModeController::IsTopChromePinned() const {
  return enabled_ && !view_->IsToolbarInSidebar() &&
         view_->GetProfile()->GetPrefs()->GetBoolean(
             prefs::kHeliumZenModeTopChromePinned);
}

bool ZenModeController::IsFullscreenCompatible() const {
  bool allow_fullscreen = false;
#if BUILDFLAG(IS_MAC)
  allow_fullscreen = !fullscreen_utils::IsInContentFullscreen(view_->browser());
#endif
  return !view_->IsFullscreen() || allow_fullscreen;
}

bool ZenModeController::UsesRevealAnimations() const {
  return IsEnabled() || (sidebar_auto_hide_ && view_->IsToolbarInSidebar() &&
                         view_->GetWidget() && IsFullscreenCompatible());
}

void ZenModeController::OnToolbarHostChanged() {
  if (!view_->IsToolbarInSidebar()) {
    sidebar_auto_hide_ = false;
  }
  UpdateState();
  UpdateCaptionButtons();
}

void ZenModeController::HideSidebarImmediately() {
  if (auto* host = view_->GetTabSearchBubbleHost()) {
    host->CloseTabSearchBubbleNow();
  }
  // An explicit click wins over the hover region and the button's focus.
  // Return focus to the page before hiding the address field.
  if (auto* manager = view_->GetFocusManager()) {
    auto* focused = manager->GetFocusedView();
    if (focused && view_->vertical_tab_strip_region_view_ &&
        view_->vertical_tab_strip_region_view_->Contains(focused)) {
      if (auto* contents = view_->GetActiveContentsWebView()) {
        contents->RequestFocus();
      }
      if (auto* after = manager->GetFocusedView();
          after && view_->vertical_tab_strip_region_view_->Contains(after)) {
        manager->ClearFocus();
      }
    }
  }
  cursor_exit_timer_.Stop();
  last_cursor_.reset();
  side_chrome_animation_.Reset(0);
}

void ZenModeController::ToggleSideChrome() {
  if (!view_->ShouldDrawVerticalTabStrip() || !IsFullscreenCompatible()) {
    return;
  }
  if (IsEnabled()) {
    view_->GetProfile()->GetPrefs()->SetBoolean(
        prefs::kHeliumZenModeSidebarPinned, !IsSideChromePinned());
    return;
  }
  if (!view_->IsToolbarInSidebar()) {
    return;
  }

  sidebar_auto_hide_ = !sidebar_auto_hide_;
  UpdateState();
  if (sidebar_auto_hide_) {
    HideSidebarImmediately();
  } else {
    side_chrome_animation_.Reset(1);
  }
  UpdatePinnedChromeLayout();
}

void ZenModeController::ToggleTopChrome() {
  if (!IsEnabled() || view_->IsToolbarInSidebar()) {
    return;
  }

  const bool was_pinned = IsTopChromePinned();
  view_->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kHeliumZenModeTopChromePinned, !was_pinned);
}

void ZenModeController::OnSideChromePinnedPrefChanged() {
  if (!enabled_ || !IsEnabled()) {
    return;
  }

  UpdateTabStripCollapse();
  if (IsSideChromePinned()) {
    side_chrome_animation_.Reset(1);
  } else if (view_->IsToolbarInSidebar()) {
    HideSidebarImmediately();
  } else {
    // In the standard layout, keep a hovered tab strip open.
    gfx::Point cursor;
    if (!GetCursorLocationInBrowserView(&cursor) ||
        (!IsPointInSideTrigger(cursor, kRevealTriggerThickness) &&
         !IsPointInSideChromeBounds(cursor))) {
      side_chrome_animation_.Reset(0);
    }

    UpdateRevealFromCursor();
  }

  UpdatePinnedChromeLayout();
}

void ZenModeController::OnTopChromePinnedPrefChanged() {
  if (!enabled_ || view_->IsToolbarInSidebar()) {
    return;
  }

  if (IsTopChromePinned()) {
    RevealTopChromeImmediately();
  } else {
    UpdateRevealFromCursor();
  }

  UpdatePinnedChromeLayout();
}

void ZenModeController::UpdatePinnedChromeLayout() {
  if (view_->vertical_tab_strip_region_view_) {
    view_->vertical_tab_strip_region_view_->UpdateInteriorMargin();
  }

  if (view_->multi_contents_view()) {
    view_->multi_contents_view()->MaybeUpdateContentsBorderAndOverlay();
  }

  UpdateCollapseButtonVisibility();
  UpdateCaptionButtons();
  view_->InvalidateLayout();
}

// Unpinned sidebar floats in zen mode, so we make sure that VTS is usable
// in that state by uncollapsing it while it floats. It collapses again once
// the sidebar is pinned or zen mode is turned off.
void ZenModeController::UpdateTabStripCollapse() {
  // Collapse requests only take effect while the tab strip exists.
  auto* controller =
      tabs::VerticalTabStripStateController::From(view_->browser());
  if (!controller || !view_->vertical_tab_strip_region_view_ ||
      !view_->vertical_tab_strip_region_view_->GetTabStripView()) {
    return;
  }

  // When the toolbar lives in the sidebar, BrowserView owns keeping the
  // vertical tab strip expanded and preserving the user's collapse state.
  if (view_->ShouldShowToolbarInSidebar() || view_->IsToolbarInSidebar()) {
    return;
  }

  const bool floating =
      enabled_ && !IsSideChromePinned() && view_->ShouldDrawVerticalTabStrip();
  if (floating == uncollapsed_tab_strip_) {
    return;
  }

  // An expanded tab strip can float as it is.
  const bool expanded = controller->GetCollapseState() ==
                        tabs::VerticalTabStripCollapseState::kExpanded;
  if (floating && expanded) {
    return;
  }

  uncollapsed_tab_strip_ = floating;
  auto* animations = BrowserAnimationController::From(view_->browser());
  if (floating) {
    // Otherwise, the hover expansion comes back once the tab strip collapses.
    animations->Reset(TabStripAnimations::kVerticalTabStrip,
                      TabStripAnimations::kCollapseOnHover);
  }

  controller->RequestCollapse(!floating);
  animations->Reset(TabStripAnimations::kVerticalTabStrip);
}

bool ZenModeController::TakeUncollapsedTabStripOwnership() {
  if (!uncollapsed_tab_strip_) {
    return false;
  }
  uncollapsed_tab_strip_ = false;
  return true;
}

void ZenModeController::RestoreUncollapsedTabStripOwnership() {
  uncollapsed_tab_strip_ = true;
}

void ZenModeController::UpdateState() {
  const bool mode_enabled = UsesRevealAnimations();
  const bool zen_enabled = IsEnabled();
  const bool zen_mode_changed = zen_mode_enabled_ != zen_enabled;
  zen_mode_enabled_ = zen_enabled;
  UpdateEventMonitor(mode_enabled);

  if (enabled_ == mode_enabled) {
    if (zen_mode_changed) {
      if (auto* host = view_->GetTabSearchBubbleHost()) {
        host->CloseTabSearchBubbleNow();
      }
    }
    if (enabled_) {
      UpdateRevealFromCursor();
    }

    UpdateCollapseButtonVisibility();
    return;
  }

  if (auto* host = view_->GetTabSearchBubbleHost()) {
    host->CloseTabSearchBubbleNow();
  }

  enabled_ = mode_enabled;
  chrome::BrowserCommandController::From(view_->browser())
      ->UpdateCommandEnabled(IDC_TOGGLE_ZEN_MODE_TOP_CHROME_PIN,
                             mode_enabled && !view_->IsToolbarInSidebar());

  if (enabled_) {
    // When entering zen mode with pinned chrome, snap that chrome fully shown.
    // Unpinned chrome should slide out from its current position.
    if (IsSideChromePinned()) {
      side_chrome_animation_.Reset(1);
    }

    if (IsTopChromePinned()) {
      top_chrome_animation_.Reset(1);
    }

    UpdateReveal(/*reveal_top=*/false, /*reveal_side=*/false);
  }

  UpdateTabStripCollapse();
  UpdateCollapseButtonVisibility();

  if (!enabled_) {
    if (auto* frame_view = view_->GetFrameView()) {
      frame_view->SetCaptionButtonsOpacity(1.0f);
    }

    if (!top_chrome_animation_.IsShowing()) {
      top_chrome_animation_.Show();
    }

    if (!side_chrome_animation_.IsShowing()) {
      side_chrome_animation_.Show();
    }
  }

  if (view_->multi_contents_view()) {
    view_->multi_contents_view()->MaybeUpdateContentsBorderAndOverlay();
  }
}

void ZenModeController::UpdateEventMonitor(bool enabled) {
  if (!enabled) {
    cursor_exit_timer_.Stop();
    last_cursor_.reset();
    event_monitor_.reset();
    return;
  }

  if (!event_monitor_) {
    event_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, view_->GetWidget()->GetNativeWindow(),
        {ui::EventType::kMouseMoved, ui::EventType::kMouseExited});
  }
}

void ZenModeController::StartCollapseTimer(base::TimeDelta delay) {
  if (reveal_paused_ || cursor_exit_timer_.IsRunning()) {
    return;
  }

  cursor_exit_timer_.Start(
      FROM_HERE, delay,
      base::BindOnce(&ZenModeController::UpdateReveal, base::Unretained(this),
                     /*reveal_top=*/false, /*reveal_side=*/false));
}

bool ZenModeController::IsLeavingSideGap(const gfx::Point& previous_point,
                                         const gfx::Point& point) const {
  if (!side_chrome_animation_.IsShowing() || IsSideChromePinned() ||
      !view_->vertical_tab_strip_region_view_ ||
      !view_->vertical_tab_strip_region_view_->parent()) {
    return false;
  }

  const gfx::Rect vts_bounds = views::View::ConvertRectToTarget(
      view_->vertical_tab_strip_region_view_->parent(), &view_.get(),
      view_->vertical_tab_strip_region_view_->GetMirroredBounds());
  if (IsSidebarOnRight()) {
    return previous_point.x() < vts_bounds.right() &&
           point.x() >= vts_bounds.right() && point.x() < view_->width();
  }

  return previous_point.x() >= vts_bounds.x() && point.x() >= 0 &&
         point.x() < vts_bounds.x();
}

void ZenModeController::UpdateRevealFromCursor() {
  if (!enabled_ || reveal_paused_) {
    return;
  }

  gfx::Point cursor;
  // When the cursor leaves the window, start a timer before collapsing.
  // Brief cursor excursions outside the window shouldn't collapse
  // the chrome.
  gfx::Rect hover_bounds = view_->GetLocalBounds();
  hover_bounds.Outset(gfx::Outsets::VH(0, kRevealTriggerThickness));
  if (!GetCursorLocationInBrowserView(&cursor) ||
      !hover_bounds.Contains(cursor)) {
    last_cursor_.reset();
    if (ShouldKeepSideChromeRevealed() && !side_chrome_animation_.IsShowing()) {
      cursor_exit_timer_.Stop();
      UpdateReveal(/*reveal_top=*/false, /*reveal_side=*/true);
      return;
    }
    StartCollapseTimer(kCursorExitGracePeriod);
    return;
  }

  UpdateRevealForPoint(cursor, kRevealTriggerThickness);
}

void ZenModeController::UpdateRevealForPoint(const gfx::Point& point,
                                             int trigger_thickness) {
  if (!enabled_) {
    return;
  }

  const std::optional<gfx::Point> previous_cursor = last_cursor_;
  last_cursor_ = point;

  const bool in_top_trigger = IsPointInTopTrigger(point, trigger_thickness);
  const bool in_top_chrome = IsPointInTopChromeBounds(point);
  const bool reveal_top =
      !view_->IsToolbarInSidebar() && (in_top_trigger || in_top_chrome);

  // Top bar takes precedence when it hosts the toolbar; when the entire
  // toolbar lives in the sidebar, top-edge triggers should not block revealing
  // the sidebar.
  const bool in_side_trigger = IsPointInSideTrigger(point, trigger_thickness);
  // Do not re-open from stale bounds immediately after clicking Hide.
  const bool in_side_chrome =
      (!view_->IsToolbarInSidebar() || GetSideChromeRevealRatio() > 0.f) &&
      IsPointInSideChromeBounds(point);
  const bool moving_out_through_side_gap =
      previous_cursor && IsLeavingSideGap(*previous_cursor, point);
  const bool reveal_side = !reveal_top && !moving_out_through_side_gap &&
                           (in_side_trigger || in_side_chrome);

  // Defer the collapse briefly so quick excursions don't cause the
  // chrome to snap closed.
  if (!reveal_top && !reveal_side) {
    if (ShouldKeepSideChromeRevealed() && !side_chrome_animation_.IsShowing()) {
      cursor_exit_timer_.Stop();
      UpdateReveal(/*reveal_top=*/false, /*reveal_side=*/true);
      return;
    }
    StartCollapseTimer(kHoverExitGracePeriod);
    return;
  }

  cursor_exit_timer_.Stop();
  UpdateReveal(reveal_top, reveal_side);
}

void ZenModeController::UpdateRevealForDrag(const gfx::Point& point) {
  // The window edges don't get drag events, so drags use a wider trigger.
  UpdateRevealForPoint(point, kDragRevealTriggerThickness);
}

void ZenModeController::OnDragExited() {
  if (!enabled_ || !last_cursor_) {
    return;
  }

  // Moving onto another drop target in the window exits too, so only let the
  // chrome go if the drag was last seen at the side edge, on its way out. The
  // top chrome has drop targets of its own that the drag may have moved onto.
  const gfx::Point& last = *last_cursor_;
  const bool in_top_chrome =
      !view_->IsToolbarInSidebar() &&
      (IsPointInTopTrigger(last, kDragRevealTriggerThickness) ||
       IsPointInTopChromeBounds(last));
  if (!IsPointInSideTrigger(last, kDragRevealTriggerThickness) ||
      in_top_chrome) {
    return;
  }

  last_cursor_.reset();
  StartCollapseTimer(kCursorExitGracePeriod);
}

void ZenModeController::OnTabDragLeft() {
  if (!enabled_) {
    return;
  }

  last_cursor_.reset();
  StartCollapseTimer(kCursorExitGracePeriod);
}

void ZenModeController::OnTabDragStateChanged() {
  // Another window may now cover this one where the tab was dropped.
  if (view_->IsActive() || display::Screen::Get()->IsWindowUnderCursor(
                               view_->GetWidget()->GetNativeWindow())) {
    UpdateRevealFromCursor();
  } else {
    OnTabDragLeft();
  }
}

bool ZenModeController::IsSidebarFloatingOnSide(bool right_aligned) const {
  return enabled_ && !IsSideChromePinned() &&
         view_->ShouldDrawVerticalTabStrip() &&
         view_->IsVerticalTabStripRightAligned() == right_aligned;
}

void ZenModeController::UpdateReveal(bool reveal_top, bool reveal_side) {
  if (!enabled_ || reveal_paused_) {
    return;
  }

  if (!view_->ShouldDrawVerticalTabStrip()) {
    reveal_side = false;
  }

  // Pinned VTS stays visible regardless of cursor position.
  if (IsSideChromePinned()) {
    reveal_side = true;
  }

  // Pinned top chrome stays visible regardless of cursor position.
  if (IsTopChromePinned()) {
    reveal_top = true;
  }

  // Keep the tabs visible while they're being dragged, so that they can be
  // dropped back into the tab strip.
  if (view_->browser_widget() &&
      view_->browser_widget()->tab_drag_kind() != TabDragKind::kNone) {
    if (view_->ShouldDrawVerticalTabStrip()) {
      reveal_side = true;
    } else {
      reveal_top = true;
    }
  }

  // Keep the chrome hosting the toolbar/omnibox visible while focused, while
  // its suggestion popup or app menu is open, or while a bubble anchored inside
  // it is open.
  const bool toolbar_in_sidebar = view_->IsToolbarInSidebar();
  if (toolbar_in_sidebar) {
    if (!reveal_side && ShouldKeepSideChromeRevealed()) {
      reveal_side = true;
    }
  } else {
    if (IsOmniboxFocusedOrPopupOpen()) {
      reveal_top = true;
    }

    // Menus are not BubbleDialogDelegate widgets, so handle the app menu
    // explicitly.
    if (!reveal_top) {
      const auto* app_menu_control = app_menu_control_observation_.GetSource();
      if (app_menu_control && app_menu_control->IsMenuShowing()) {
        reveal_top = true;
      }
    }
  }

  // Keep the top chrome visible while a bubble/popup anchored inside the top
  // container or a side panel is open.
  if (!reveal_top && HasOpenBubbleFromTopContainer()) {
    reveal_top = true;
  }

  // Keep the sidebar visible while a bubble anchored inside it is open.
  if (!toolbar_in_sidebar && !reveal_side && HasOpenBubbleFromSideChrome()) {
    reveal_side = true;
  }

  if (reveal_top && !toolbar_in_sidebar) {
    if (!top_chrome_animation_.IsShowing()) {
      top_chrome_animation_.Show();
      if (view_->toolbar()) {
        view_->toolbar()->AbortToolbarContainerAnimationsForZenReveal();
      }
    }
  } else if (top_chrome_animation_.IsShowing()) {
    top_chrome_animation_.Hide();
  }

  if (reveal_side) {
    if (!side_chrome_animation_.IsShowing()) {
      if (toolbar_in_sidebar) {
        view_->toolbar()->AbortToolbarContainerAnimationsForZenReveal();
      }
      side_chrome_animation_.Show();
    }
  } else if (side_chrome_animation_.IsShowing()) {
    side_chrome_animation_.Hide();
  }
}

void ZenModeController::RevealTopChromeImmediately() {
  if (!enabled_) {
    return;
  }

  cursor_exit_timer_.Stop();
  top_chrome_animation_.Reset(1);
  UpdateTopChromeLayout();
  view_->DeprecatedLayoutImmediately();
}

void ZenModeController::RevealSideChromeImmediately() {
  if (!enabled_ || !view_->ShouldDrawVerticalTabStrip()) {
    return;
  }

  cursor_exit_timer_.Stop();
  if (view_->IsToolbarInSidebar()) {
    view_->toolbar()->AbortToolbarContainerAnimationsForZenReveal();
  }
  side_chrome_animation_.Reset(1);
  AnimationProgressed(&side_chrome_animation_);
  view_->DeprecatedLayoutImmediately();
}

void ZenModeController::UpdateTopChromeLayout() {
  if (view_->vertical_tab_strip_region_view_) {
    view_->vertical_tab_strip_region_view_->UpdateInteriorMargin();
  }

  if (view_->multi_contents_view()) {
    view_->multi_contents_view()->MaybeUpdateBorderForZenReveal();
  }

  view_->InvalidateLayout();
  UpdateCaptionButtons();
}

void ZenModeController::UpdateCaptionButtons() {
  if (auto* frame_view = view_->GetFrameView()) {
    frame_view->SetCaptionButtonsOpacity(view_->IsToolbarInSidebar()
                                             ? GetSideChromeRevealRatio()
                                             : GetTopChromeRevealRatio());
  }
}

bool ZenModeController::IsEnabled() const {
  auto* controller = HeliumLayoutStateController::From(view_->browser());
  return controller && controller->IsZenModeEnabled() &&
         view_->GetIsNormalType() && view_->GetSupportsTabStrip() &&
         view_->GetWidget() && IsFullscreenCompatible();
}

void ZenModeController::UpdateCollapseButtonVisibility() {
  if (view_->toolbar()) {
    view_->toolbar()->UpdateVerticalTabsCollapseButton();
  }
}

bool ZenModeController::IsPointInTopTrigger(const gfx::Point& point,
                                            int thickness) const {
  return point.y() >= 0 && point.y() < thickness;
}

bool ZenModeController::IsPointInSideTrigger(const gfx::Point& point,
                                             int thickness) const {
  if (!view_->ShouldDrawVerticalTabStrip()) {
    return false;
  }

  if (IsSidebarOnRight()) {
    return point.x() >= view_->width() - thickness;
  }

  return point.x() < thickness;
}

bool ZenModeController::IsSidebarOnRight() const {
  // The alignment is logical, while points here are physical.
  return view_->IsVerticalTabStripRightAligned() != base::i18n::IsRTL();
}

namespace {

bool IsOpenBubbleAnchoredInViewSubtree(views::Widget* widget,
                                       const views::View* anchor_root) {
  if (!widget || widget->IsClosed() || !widget->IsVisible()) {
    return false;
  }

  views::WidgetDelegate* widget_delegate = widget->widget_delegate();
  if (!widget_delegate) {
    return false;
  }

  auto* bubble_delegate = widget_delegate->AsBubbleDialogDelegate();
  if (!bubble_delegate) {
    return false;
  }

  // Toasts are anchored to the top container, but since they're passive
  // notifications, such as link copy success, we ignore them.
  views::View* contents_view = bubble_delegate->GetContentsView();
  if (contents_view &&
      contents_view->GetProperty(views::kElementIdentifierKey) ==
          toasts::ToastView::kToastViewId) {
    return false;
  }

  views::View* anchor_view = bubble_delegate->GetAnchorView();
  return anchor_view && anchor_root->Contains(anchor_view);
}

bool IsSidePanelOpen(const SidePanel* side_panel) {
  if (!side_panel) {
    return false;
  }

  switch (side_panel->state()) {
    case SidePanel::State::kOpening:
    case SidePanel::State::kOpen:
      return true;
    case SidePanel::State::kClosing:
    case SidePanel::State::kClosed:
      return false;
  }

  NOTREACHED();
}

}  // namespace

bool ZenModeController::HasOpenBubbleFromTopContainer() const {
  if (IsSidePanelOpen(view_->side_panel())) {
    return true;
  }

  if (!view_->top_container() || !view_->GetWidget()) {
    return false;
  }

  if (auto* host = view_->GetTabSearchBubbleHost();
      host && host->IsBubbleShowing() && host->button() &&
      view_->top_container()->Contains(host->button())) {
    return true;
  }

  for (views::Widget* widget :
       views::Widget::GetAllOwnedWidgets(view_->GetWidget()->GetNativeView())) {
    if (IsOpenBubbleAnchoredInViewSubtree(widget, view_->top_container())) {
      return true;
    }
  }

  return false;
}

bool ZenModeController::HasOpenBubbleFromSideChrome() const {
  if (!view_->vertical_tab_strip_region_view_ || !view_->GetWidget()) {
    return false;
  }

  if (auto* host = view_->GetTabSearchBubbleHost();
      host && host->IsBubbleShowing() && host->button() &&
      view_->vertical_tab_strip_region_view_->Contains(host->button())) {
    return true;
  }

  for (views::Widget* widget :
       views::Widget::GetAllOwnedWidgets(view_->GetWidget()->GetNativeView())) {
    if (IsOpenBubbleAnchoredInViewSubtree(
            widget, view_->vertical_tab_strip_region_view_)) {
      return true;
    }
  }

  return false;
}

bool ZenModeController::IsOmniboxFocusedOrPopupOpen() const {
  auto* const location_bar_view =
      view_->toolbar() ? view_->toolbar()->location_bar_view() : nullptr;
  if (!location_bar_view) {
    return false;
  }
  if (location_bar_view->HasFocus()) {
    return true;
  }
  auto* const omnibox_controller = location_bar_view->GetOmniboxController();
  return omnibox_controller && omnibox_controller->IsPopupOpen();
}

bool ZenModeController::ShouldKeepSideChromeRevealed() const {
  if (!view_->IsToolbarInSidebar()) {
    return false;
  }
  if (IsOmniboxFocusedOrPopupOpen()) {
    return true;
  }
  if (const auto* app_menu_control = app_menu_control_observation_.GetSource();
      app_menu_control && app_menu_control->IsMenuShowing()) {
    return true;
  }
  if (const auto* tab_search_button = view_->GetSidebarTabSearchButton();
      tab_search_button && tab_search_button->IsMenuShowing()) {
    return true;
  }
  if (auto* const focus_manager = view_->GetFocusManager()) {
    views::View* const focused_view = focus_manager->GetFocusedView();
    if (focused_view && view_->vertical_tab_strip_region_view_ &&
        view_->vertical_tab_strip_region_view_->Contains(focused_view)) {
      return true;
    }
  }
  return HasOpenBubbleFromSideChrome();
}

void ZenModeController::AppMenuShown() {
  if (!enabled_) {
    return;
  }
  if (view_->IsToolbarInSidebar()) {
    if (GetSideChromeRevealRatio() < 1.f) {
      RevealSideChromeImmediately();
    }
    UpdateReveal(/*reveal_top=*/false, /*reveal_side=*/true);
    return;
  }
  UpdateReveal(/*reveal_top=*/true, /*reveal_side=*/false);
}

void ZenModeController::AppMenuClosed() {
  if (enabled_) {
    UpdateRevealFromCursor();
  }
}

bool ZenModeController::IsPointInTopChromeBounds(
    const gfx::Point& point) const {
  if (!view_->top_container() || !view_->top_container()->parent()) {
    return false;
  }

  gfx::Rect bounds = views::View::ConvertRectToTarget(
      view_->top_container()->parent(), &view_.get(),
      view_->top_container()->bounds());
  // Extend the hit region to always include the full area from the top of
  // the window to below the top container.  The top container's y-position
  // changes during animation, so a fixed leeway above it would cause the
  // cursor to flicker in and out of the region.
  bounds.set_height(bounds.bottom() + kChromeHoverLeeway);
  bounds.set_y(0);
  bounds.Inset(gfx::Insets::VH(0, -kChromeHoverLeeway));
  return bounds.Contains(point);
}

bool ZenModeController::IsPointInSideChromeBounds(
    const gfx::Point& point) const {
  if (!view_->vertical_tab_strip_region_view_ ||
      !view_->vertical_tab_strip_region_view_->parent()) {
    return false;
  }

  gfx::Rect bounds = views::View::ConvertRectToTarget(
      view_->vertical_tab_strip_region_view_->parent(), &view_.get(),
      view_->vertical_tab_strip_region_view_->GetMirroredBounds());
  bounds.Outset(gfx::Outsets::VH(kChromeHoverLeeway, kChromeHoverLeeway));
  return bounds.Contains(point);
}

bool ZenModeController::GetCursorLocationInBrowserView(
    gfx::Point* cursor_location) const {
  if (!event_monitor_) {
    return false;
  }
  *cursor_location = event_monitor_->GetLastMouseLocation();
  views::View::ConvertPointFromScreen(&view_.get(), cursor_location);
  return true;
}
void ZenModeController::OnEvent(const ui::Event& event) {
  if (!enabled_ || !event.IsMouseEvent()) {
    return;
  }

  // Mouse exit events can also come from internal view transitions. Only use
  // the longer window-exit grace period after confirming the cursor left the
  // BrowserView bounds.
  if (event.type() == ui::EventType::kMouseExited) {
    gfx::Point cursor;
    if (GetCursorLocationInBrowserView(&cursor) &&
        view_->GetLocalBounds().Contains(cursor)) {
      UpdateRevealFromCursor();
      return;
    }
    last_cursor_.reset();
    StartCollapseTimer(kCursorExitGracePeriod);
    return;
  }

  UpdateRevealFromCursor();
}

void ZenModeController::AnimationProgressed(const gfx::Animation* animation) {
  if (animation == &top_chrome_animation_) {
    UpdateTopChromeLayout();
  } else {
    if (view_->IsToolbarInSidebar()) {
      UpdateCaptionButtons();
    }
    view_->InvalidateLayout();
  }
}

void ZenModeController::AnimationEnded(const gfx::Animation* animation) {
  AnimationProgressed(animation);
}

void ZenModeController::OnWebContentsDragUpdate(const gfx::PointF& point) {
  if (!enabled_ || !view_->multi_contents_view() ||
      !view_->GetActiveContentsWebView()) {
    return;
  }

  // In a split, `point` may be from either pane, so it's only trusted along
  // the top edge that side-by-side panes share when top chrome takes
  // precedence. When the toolbar lives in the sidebar, top-edge triggers do
  // not block side triggers, so a misplaced x from the other pane would
  // reveal the sidebar.
  const gfx::Point point_in_view = views::View::ConvertPointToTarget(
      view_->GetActiveContentsWebView(), &view_.get(),
      gfx::ToRoundedPoint(point));
  if (!view_->multi_contents_view()->IsInSplitView() ||
      (!view_->IsToolbarInSidebar() &&
       view_->multi_contents_view()->GetSplitLayout() ==
           split_tabs::SplitTabLayout::kSideBySide &&
       IsPointInTopTrigger(point_in_view, kDragRevealTriggerThickness))) {
    UpdateRevealForDrag(point_in_view);
  } else {
    StartCollapseTimer(kHoverExitGracePeriod);
  }
}

void ZenModeController::OnThemeChanged() {
  // Theme changes may recreate caption buttons, resetting their opacity.
  // Reapply zen mode state so buttons stay hidden during zen mode.
  if (enabled_) {
    UpdateCaptionButtons();
  }
}
