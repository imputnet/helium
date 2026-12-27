// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/location_bar/location_bar_progress_view.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/time/time.h"
#include "cc/paint/draw_looper.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace {

struct ProgressGeometry {
  float bar_height = 1.25f;
  float shine_height = 0.5f;
  float glow_height = 4.0f;
  float glow_sigma = 4.0f;
  float edge_glow_radius = 2.5f;
  float glow_head_width = 280.0f;
  float exit_feather_width = 140.0f;
  float glow_exit_outset_in_sigmas = 3.0f;
};

constexpr ProgressGeometry kGeometry;

struct ProgressAppearance {
  float shine_white_mix = 0.36f;
  double line_opacity = 0.64;
  double line_exit_opacity = 0.45;
  double glow_min_opacity = 0.50;
  double glow_max_opacity = 0.88;
  double glow_tail_opacity = 0.18;
  double glow_mid_opacity = 0.68;
  double head_min_opacity = 0.48;
  double head_max_opacity = 0.84;
  double head_tail_opacity = 0.16;
  double head_mid_opacity = 0.68;
  SkScalar gradient_positions[4] = {0.0f, 0.45f, 0.82f, 1.0f};
};

constexpr ProgressAppearance kAppearance;

// Progress and animation.
constexpr double kMinimumVisibleProgress = 0.05;
constexpr double kProgressExitStart = 0.90;
constexpr double kProgressRestingPulse = 0.5;
constexpr base::TimeDelta kProgressAnimationDuration = base::Milliseconds(180);
constexpr base::TimeDelta kProgressPulseDuration = base::Milliseconds(700);
constexpr base::TimeDelta kProgressFadeDuration = base::Milliseconds(320);

SkColor WithOpacity(SkColor color, double opacity) {
  return SkColorSetA(
      color,
      static_cast<SkAlpha>(std::clamp(opacity, 0.0, 1.0) * SK_AlphaOPAQUE));
}

SkColor4f WithOpacity4f(SkColor color, double opacity) {
  return SkColor4f::FromColor(WithOpacity(color, opacity));
}

sk_sp<cc::DrawLooper> MakeGlowLooper(SkColor color) {
  cc::DrawLooperBuilder builder;
  builder.AddShadow(SkPoint::Make(0, 0), kGeometry.glow_sigma,
                    SkColor4f::FromColor(color), 0);
  return builder.Detach();
}

}  // namespace

LocationBarProgressView::LocationBarProgressView(PrefService* pref_service)
    : views::AnimationDelegateViews(this),
      progress_animation_(this),
      pulse_animation_(this),
      fade_animation_(this) {
  SetCanProcessEventsWithinSubtree(false);
  SetFlipCanvasOnPaintForRTLUI(true);
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  SetVisible(false);
  GetViewAccessibility().SetIsIgnored(true);
  auto container = base::MakeRefCounted<gfx::AnimationContainer>();
  progress_animation_.SetContainer(container.get());
  pulse_animation_.SetContainer(container.get());
  fade_animation_.SetContainer(container.get());
  progress_animation_.SetTweenType(gfx::Tween::EASE_OUT);
  pulse_animation_.SetTweenType(gfx::Tween::EASE_IN_OUT);
  fade_animation_.SetTweenType(gfx::Tween::EASE_OUT);

  pref_change_registrar_.Init(pref_service);
  pref_change_registrar_.Add(
      prefs::kHeliumShowProgressBar,
      base::BindRepeating(&LocationBarProgressView::SyncFromWebContents,
                          base::Unretained(this)));
}

LocationBarProgressView::~LocationBarProgressView() = default;

void LocationBarProgressView::SetWebContents(content::WebContents* contents) {
  if (contents == web_contents()) {
    return;
  }

  Observe(contents);
  SyncFromWebContents();
}

void LocationBarProgressView::SetLocationBarFocused(bool focused) {
  if (location_bar_focused_ == focused) {
    return;
  }
  location_bar_focused_ = focused;
  UpdateVisibility();
}

double LocationBarProgressView::GetDisplayedProgress() const {
  return progress_animation_.CurrentValueBetween(progress_start_,
                                                 progress_target_);
}

void LocationBarProgressView::BeginLoading(double progress) {
  ResetState();
  has_active_progress_ = true;
  fade_animation_.Reset(1.0);
  pulse_animation_.Reset(kProgressRestingPulse);

  UpdateVisibility();
  if (!std::isfinite(progress)) {
    progress = kMinimumVisibleProgress;
  }
  SetProgress(std::max(progress, kMinimumVisibleProgress));
}

void LocationBarProgressView::SetProgress(double progress) {
  DCHECK(progress >= 0.0 && progress <= 1.0);
  if (progress <= progress_target_) {
    return;
  }

  progress_start_ = GetDisplayedProgress();
  progress_target_ = progress;
  progress_animation_.Reset(0.0);
  progress_animation_.SetSlideDuration(
      gfx::Animation::RichAnimationDuration(kProgressAnimationDuration));
  progress_animation_.Show();
}

void LocationBarProgressView::FinishLoading() {
  if (!has_active_progress_ || finishing_) {
    return;
  }
  // Animations only step on compositor frames, so a finish that isn't on
  // screen would only fade out once the window comes back.
  if (!IsShownInWindow()) {
    ResetState();
    return;
  }
  finishing_ = true;
  if (!progress_animation_.is_animating() && GetDisplayedProgress() >= 1.0) {
    StartFadeOut();
  } else {
    SetProgress(1.0);
  }
}

void LocationBarProgressView::StartFadeOut() {
  if (fade_animation_.is_animating()) {
    return;
  }
  pulse_animation_.Reset(kProgressRestingPulse);
  fade_animation_.SetSlideDuration(
      gfx::Animation::RichAnimationDuration(kProgressFadeDuration));
  fade_animation_.Hide();
}

void LocationBarProgressView::ResetState() {
  progress_animation_.Reset(0.0);
  pulse_animation_.Reset(0.0);
  fade_animation_.Reset(0.0);
  progress_start_ = 0.0;
  progress_target_ = 0.0;
  has_active_progress_ = false;
  finishing_ = false;
  UpdateVisibility();
}

void LocationBarProgressView::UpdateVisibility() {
  SetVisible(IsProgressBarEnabled() && has_active_progress_ &&
             !location_bar_focused_);
}

bool LocationBarProgressView::IsShownInWindow() const {
  return IsDrawn() && GetWidget() && GetWidget()->IsVisible() &&
         !GetWidget()->IsMinimized();
}

bool LocationBarProgressView::IsProgressBarEnabled() const {
  return pref_change_registrar_.prefs()->GetBoolean(
      prefs::kHeliumShowProgressBar);
}

void LocationBarProgressView::SyncFromWebContents() {
  content::WebContents* contents = web_contents();
  if (IsProgressBarEnabled() && contents && contents->ShouldShowLoadingUI() &&
      contents->GetVisibleURL().SchemeIsHTTPOrHTTPS()) {
    BeginLoading(contents->GetLoadProgress());
    progress_animation_.Reset(1.0);
    SchedulePaint();
  } else {
    ResetState();
  }
}

void LocationBarProgressView::DidStartNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInPrimaryMainFrame() ||
      navigation_handle->IsSameDocument()) {
    return;
  }

  if (!IsProgressBarEnabled() ||
      !navigation_handle->GetURL().SchemeIsHTTPOrHTTPS()) {
    ResetState();
    return;
  }

  BeginLoading(kMinimumVisibleProgress);
}

void LocationBarProgressView::LoadProgressChanged(double progress) {
  if (has_active_progress_ && !finishing_) {
    SetProgress(progress);
  }
}

void LocationBarProgressView::DidStopLoading() {
  FinishLoading();
}

void LocationBarProgressView::WebContentsDestroyed() {
  ResetState();
}

void LocationBarProgressView::OnPaint(gfx::Canvas* canvas) {
  const double progress = GetDisplayedProgress();
  if (progress <= 0.0) {
    return;
  }

  const double fade = fade_animation_.GetCurrentValue();
  const double pulse = pulse_animation_.GetCurrentValue();
  const float progress_width =
      static_cast<float>(width()) * static_cast<float>(progress);
  if (progress_width <= 0.0f) {
    return;
  }
  const SkColor primary_color =
      GetColorProvider()->GetColor(ui::kColorSysPrimary);
  const SkColor shine_color = color_utils::AlphaBlend(
      SK_ColorWHITE, primary_color, kAppearance.shine_white_mix);

  canvas->Save();
  const SkScalar corner_radius = LocationBarView::ComputeBorderRadius(size());
  const SkRRect clip = SkRRect::MakeRectXY(
      gfx::RectToSkRect(GetLocalBounds()), corner_radius, corner_radius);
  canvas->ClipPath(SkPath::RRect(clip), /*do_anti_alias=*/true);

  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kFill_Style);

  const float bottom = static_cast<float>(height());
  const float exit_progress = finishing_ ? static_cast<float>(1.0 - fade) : 0.0f;
  const float glow_head =
      progress_width +
      exit_progress *
          (kGeometry.glow_head_width +
           kGeometry.glow_exit_outset_in_sigmas * kGeometry.glow_sigma);
  const float glow_shader_start = glow_head - kGeometry.glow_head_width;
  const float glow_start = std::max(0.0f, glow_shader_start);
  const float glow_end = std::min(static_cast<float>(width()), glow_head);
  const float glow_width = std::max(0.0f, glow_end - glow_start);
  const double pulsing_glow_opacity = gfx::Tween::DoubleValueBetween(
      pulse, kAppearance.glow_min_opacity, kAppearance.glow_max_opacity);
  const double glow_opacity = fade * pulsing_glow_opacity;
  const SkColor4f glow_colors[] = {
      WithOpacity4f(primary_color, 0.0),
      WithOpacity4f(primary_color, glow_opacity * kAppearance.glow_tail_opacity),
      WithOpacity4f(primary_color, glow_opacity * kAppearance.glow_mid_opacity),
      WithOpacity4f(primary_color, glow_opacity),
  };
  const SkPoint glow_points[] = {
      SkPoint::Make(glow_shader_start, bottom),
      SkPoint::Make(glow_head, bottom),
  };

  const float line_fade_start =
      -kGeometry.exit_feather_width +
      exit_progress * (progress_width + kGeometry.exit_feather_width);
  const SkPoint line_fade_points[] = {
      SkPoint::Make(line_fade_start, bottom),
      SkPoint::Make(line_fade_start + kGeometry.exit_feather_width, bottom),
  };
  const double line_opacity = gfx::Tween::DoubleValueBetween(
      fade, kAppearance.line_exit_opacity, kAppearance.line_opacity);
  const SkColor4f line_fade_colors[] = {
      WithOpacity4f(primary_color, 0.0),
      WithOpacity4f(primary_color, line_opacity),
  };
  flags.setColor(SK_ColorWHITE);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      line_fade_points, line_fade_colors, nullptr, std::size(line_fade_colors),
      SkTileMode::kClamp));
  canvas->DrawRoundRect(
      gfx::RectF(0, bottom - kGeometry.bar_height, progress_width,
                 kGeometry.bar_height),
      kGeometry.bar_height / 2.0f, flags);

  flags.setBlendMode(SkBlendMode::kScreen);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      glow_points, glow_colors, kAppearance.gradient_positions,
      std::size(glow_colors), SkTileMode::kClamp));
  flags.setLooper(MakeGlowLooper(primary_color));
  canvas->DrawRoundRect(
      gfx::RectF(glow_start, bottom - kGeometry.glow_height, glow_width,
                 kGeometry.glow_height),
      kGeometry.glow_height / 2.0f, flags);

  flags.setShader(nullptr);
  flags.setColor(WithOpacity(shine_color, glow_opacity));
  flags.setLooper(MakeGlowLooper(shine_color));
  canvas->DrawCircle(
      gfx::PointF(glow_head, bottom - kGeometry.bar_height / 2.0f),
      kGeometry.edge_glow_radius, flags);

  flags.setLooper(nullptr);
  const double pulsing_head_opacity = gfx::Tween::DoubleValueBetween(
      pulse, kAppearance.head_min_opacity, kAppearance.head_max_opacity);
  const double head_opacity = fade * pulsing_head_opacity;
  const SkColor4f head_colors[] = {
      WithOpacity4f(primary_color, 0.0),
      WithOpacity4f(primary_color, head_opacity * kAppearance.head_tail_opacity),
      WithOpacity4f(primary_color, head_opacity * kAppearance.head_mid_opacity),
      WithOpacity4f(shine_color, head_opacity),
  };
  flags.setColor(SK_ColorWHITE);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      glow_points, head_colors, kAppearance.gradient_positions,
      std::size(head_colors), SkTileMode::kClamp));
  canvas->DrawRoundRect(
      gfx::RectF(glow_start, bottom - kGeometry.bar_height, glow_width,
                 kGeometry.bar_height),
      kGeometry.bar_height / 2.0f, flags);
  canvas->DrawRoundRect(
      gfx::RectF(glow_start, bottom - kGeometry.bar_height, glow_width,
                 kGeometry.shine_height),
      kGeometry.shine_height / 2.0f, flags);
  canvas->Restore();
}

void LocationBarProgressView::VisibilityChanged(views::View* starting_from,
                                                bool is_visible) {
  views::View::VisibilityChanged(starting_from, is_visible);
  const bool visible = is_visible && IsShownInWindow();
  if (!visible && finishing_) {
    // The finish can't animate while hidden, so drop it now instead.
    ResetState();
    return;
  }
  const base::TimeDelta duration =
      gfx::Animation::RichAnimationDuration(kProgressPulseDuration);
  if (visible && has_active_progress_ && !finishing_ && !duration.is_zero()) {
    if (!pulse_animation_.is_animating()) {
      pulse_animation_.SetThrobDuration(duration);
      pulse_animation_.StartThrobbing(-1);
    }
    return;
  }

  pulse_animation_.Reset(kProgressRestingPulse);
}

void LocationBarProgressView::AnimationProgressed(
    const gfx::Animation* animation) {
  if (animation == &progress_animation_ && finishing_ &&
      GetDisplayedProgress() >= kProgressExitStart) {
    StartFadeOut();
  }
  SchedulePaint();
}

void LocationBarProgressView::AnimationEnded(
    const gfx::Animation* animation) {
  SchedulePaint();
  if (animation == &progress_animation_ && finishing_) {
    StartFadeOut();
  } else if (animation == &fade_animation_) {
    ResetState();
  }
}

void LocationBarProgressView::AnimationCanceled(const gfx::Animation*) {
  SchedulePaint();
}

BEGIN_METADATA(LocationBarProgressView)
END_METADATA
