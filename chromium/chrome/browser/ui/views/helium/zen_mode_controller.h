// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_HELIUM_ZEN_MODE_CONTROLLER_H_
#define CHROME_BROWSER_UI_VIEWS_HELIUM_ZEN_MODE_CONTROLLER_H_

#include <memory>
#include <optional>

#include "base/callback_list.h"
#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/views/frame/app_menu_button_observer.h"
#include "chrome/browser/ui/views/helium/zen_mode_state.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/animation/animation_delegate_views.h"

class AppMenuControl;
class BrowserView;

namespace views {
class EventMonitor;
}

class ZenModeController : public ui::EventObserver,
                          public views::AnimationDelegateViews,
                          public AppMenuButtonObserver {
 public:
  explicit ZenModeController(BrowserView& view);
  ~ZenModeController() override;

  ZenModeState GetState() const;
  bool IsEnabled() const;
  float GetTopChromeRevealRatio() const;
  float GetSideChromeRevealRatio() const;
  bool IsSideChromePinned() const;
  bool IsTopChromePinned() const;

  // In ordinary browsing this is a per-window choice. In Zen mode the
  // existing sidebar pin preference remains authoritative.
  void OnToolbarHostChanged();
  void ToggleSideChrome();
  void ToggleTopChrome();

  // Reveals or hides zen mode chrome for a drag at `point`, in this view's
  // coordinates, and lets it hide once the drag leaves the window.
  void UpdateRevealForDrag(const gfx::Point& point);
  void OnDragExited();

  // Lets the zen mode chrome go when a tab drag moves on to another window, and
  // follows the cursor when a drag starts or ends with this window on top.
  void OnTabDragLeft();
  void OnTabDragStateChanged();

  // Whether the unpinned zen mode sidebar floats on the given side.
  bool IsSidebarFloatingOnSide(bool right_aligned) const;

  void AddedToWidget(AppMenuControl* app_menu);
  void RemovedFromWidget();
  void OnWebContentsDragUpdate(const gfx::PointF& point);
  void OnWindowDeactivated();
  void OnThemeChanged();
  void OnFullscreenStateChanging();
  void OnFullscreenStateChanged();
  void UpdateState();
  void UpdateTabStripCollapse();
  bool TakeUncollapsedTabStripOwnership();
  void RestoreUncollapsedTabStripOwnership();
  void UpdateCollapseButtonVisibility();
  void UpdateRevealFromCursor();
  void RevealTopChromeImmediately();
  void RevealSideChromeImmediately();

  base::OneShotTimer* cursor_exit_timer_for_testing() {
    return &cursor_exit_timer_;
  }

 private:
  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  // AppMenuButtonObserver:
  void AppMenuShown() override;
  void AppMenuClosed() override;

  bool IsFullscreenCompatible() const;
  bool UsesRevealAnimations() const;
  void HideSidebarImmediately();
  void OnSideChromePinnedPrefChanged();
  void OnTopChromePinnedPrefChanged();
  void UpdatePinnedChromeLayout();
  void UpdateTopChromeLayout();
  void UpdateCaptionButtons();
  void UpdateEventMonitor(bool enabled);
  void StartCollapseTimer(base::TimeDelta delay);
  bool IsLeavingSideGap(const gfx::Point& previous_point,
                        const gfx::Point& point) const;
  void UpdateRevealForPoint(const gfx::Point& point, int trigger_thickness);
  void UpdateReveal(bool reveal_top, bool reveal_side);
  bool IsPointInTopTrigger(const gfx::Point& point, int thickness) const;
  bool IsPointInSideTrigger(const gfx::Point& point, int thickness) const;
  bool IsSidebarOnRight() const;
  bool IsPointInTopChromeBounds(const gfx::Point& point) const;
  bool IsPointInSideChromeBounds(const gfx::Point& point) const;
  bool HasOpenBubbleFromTopContainer() const;
  bool HasOpenBubbleFromSideChrome() const;
  bool IsOmniboxFocusedOrPopupOpen() const;
  bool ShouldKeepSideChromeRevealed() const;
  bool GetCursorLocationInBrowserView(gfx::Point* cursor_location) const;

  const raw_ref<BrowserView> view_;
  PrefChangeRegistrar registrar_;
  base::ScopedObservation<AppMenuControl, AppMenuButtonObserver>
      app_menu_control_observation_{this};
  base::CallbackListSubscription tab_dragging_subscription_;
  std::unique_ptr<views::EventMonitor> event_monitor_;
  // Whether zen mode uncollapsed the vertical tab strip for floating.
  bool uncollapsed_tab_strip_ = false;
  gfx::SlideAnimation top_chrome_animation_;
  gfx::SlideAnimation side_chrome_animation_;
  base::OneShotTimer cursor_exit_timer_;
  std::optional<gfx::Point> last_cursor_;
  // Animation and event monitoring are shared with the sidebar toggle.
  bool enabled_ = false;
  bool zen_mode_enabled_ = false;
  bool sidebar_auto_hide_ = false;
  bool reveal_paused_ = false;
};

#endif  // CHROME_BROWSER_UI_VIEWS_HELIUM_ZEN_MODE_CONTROLLER_H_
