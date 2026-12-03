// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_LOCATION_BAR_PROGRESS_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_LOCATION_BAR_PROGRESS_VIEW_H_

#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/throb_animation.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/view.h"

class PrefService;

class LocationBarProgressView : public views::View,
                                public content::WebContentsObserver,
                                public views::AnimationDelegateViews {
  METADATA_HEADER(LocationBarProgressView, views::View)

 public:
  explicit LocationBarProgressView(PrefService* pref_service);
  LocationBarProgressView(const LocationBarProgressView&) = delete;
  LocationBarProgressView& operator=(const LocationBarProgressView&) = delete;
  ~LocationBarProgressView() override;

  void SetWebContents(content::WebContents* contents);
  void SetLocationBarFocused(bool focused);

 private:
  double GetDisplayedProgress() const;
  void BeginLoading(double progress);
  void SetProgress(double progress);
  void FinishLoading();
  void StartFadeOut();
  void ResetState();
  void UpdateVisibility();
  bool IsShownInWindow() const;
  bool IsProgressBarEnabled() const;
  void SyncFromWebContents();

  // content::WebContentsObserver:
  void DidStartNavigation(
      content::NavigationHandle* navigation_handle) override;
  void LoadProgressChanged(double progress) override;
  void DidStopLoading() override;
  void WebContentsDestroyed() override;

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;
  void AnimationCanceled(const gfx::Animation* animation) override;

  gfx::SlideAnimation progress_animation_;
  gfx::ThrobAnimation pulse_animation_;
  gfx::SlideAnimation fade_animation_;
  PrefChangeRegistrar pref_change_registrar_;
  double progress_start_ = 0.0;
  double progress_target_ = 0.0;
  bool has_active_progress_ = false;
  bool location_bar_focused_ = false;
  bool finishing_ = false;
};

#endif  // CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_LOCATION_BAR_PROGRESS_VIEW_H_
