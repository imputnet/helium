// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/color/helium_chrome_color_mixer.h"

#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/color/chrome_color_provider_utils.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"
#include "ui/color/color_transform.h"

namespace {

// Opacity of inactive tabs on hover.
constexpr SkAlpha kTabInactiveHoverAlpha = 0.45 * 255;

// Used by the default themes. Custom themes keep their colors.
void AddDefaultThemeColors(ui::ColorMixer& mixer,
                           const ui::ColorProviderKey& key,
                           bool dark_mode) {
  // Frame and toolbar.
  mixer[ui::kColorFrameInactive] = {ui::kColorFrameActive};
  if (!dark_mode) {
    mixer[ui::kColorFrameActive] = {ui::kColorSysBase};
  }
  mixer[kColorToolbar] = {dark_mode ? ui::kColorFrameActive
                                    : ui::kColorSysBase};
  mixer[kColorToolbarContentAreaSeparator] = {
      dark_mode ? ui::kColorSysStateHoverOnSubtle
                : ui::kColorSysSurfaceVariant};
  const auto toolbar_separator_bg = dark_mode
                                        ? ui::ColorTransform(ui::kColorSysBase)
                                        : ui::ColorTransform(kColorToolbar);
  mixer[kColorToolbarSeparatorDefault] =
      ui::AlphaBlend(kColorToolbarButtonIcon, toolbar_separator_bg, 0x3A);

  // Let frame materials show through the location bar and its matching tabs.
  const SkAlpha location_bar_alpha =
      ShouldApplyHighContrastColors(key) ? SK_AlphaOPAQUE : 0xCC;
  mixer[kColorLocationBarBackground] = ui::SetAlpha(
      dark_mode ? ui::ColorTransform(kColorOmniboxResultsBackground)
                : ui::ColorTransform(ui::kColorSysOmniboxContainer),
      location_bar_alpha);

  // Tabs.
  mixer[kColorTabBackgroundActiveFrameActive] = {kColorLocationBarBackground};
  mixer[kColorTabBackgroundActiveFrameInactive] = {
      kColorLocationBarBackground};
  mixer[kColorTabBackgroundInactiveFrameActive] = ui::SetAlpha(
      kColorTabBackgroundActiveFrameActive, SK_AlphaTRANSPARENT);
  mixer[kColorTabBackgroundInactiveFrameInactive] = ui::SetAlpha(
      kColorTabBackgroundActiveFrameInactive, SK_AlphaTRANSPARENT);
  mixer[kColorTabBackgroundInactiveHoverFrameActive] = {ui::SetAlpha(
      kColorTabBackgroundActiveFrameActive, kTabInactiveHoverAlpha)};
  mixer[kColorTabBackgroundInactiveHoverFrameInactive] = {ui::SetAlpha(
      kColorTabBackgroundActiveFrameInactive, kTabInactiveHoverAlpha)};
  for (const ui::ColorId id : {kColorTabBackgroundSelectedFrameActive,
                               kColorTabBackgroundSelectedFrameInactive,
                               kColorTabBackgroundSelectedHoverFrameActive,
                               kColorTabBackgroundSelectedHoverFrameInactive}) {
    mixer[id] = {kColorLocationBarBackground};
  }
  mixer[kColorTabForegroundInactiveFrameActive] = {
      ui::kColorSysOnSurfaceSecondary};
  mixer[kColorTabForegroundInactiveFrameInactive] = {
      kColorTabForegroundInactiveFrameActive};
  mixer[kColorTabCloseButtonFocusRingInactive] = {
      ui::kColorSysStateFocusRing};
  mixer[kColorTabFocusRingInactive] = {ui::kColorSysStateFocusRing};
  // Match tab separators to the toolbar.
  mixer[kColorTabDividerFrameActive] = {kColorToolbarExtensionSeparatorEnabled};
  mixer[kColorTabDividerFrameInactive] = {
      kColorToolbarExtensionSeparatorEnabled};
  mixer[kColorNewTabButtonCRBackgroundFrameActive] = {kColorToolbar};
  mixer[kColorNewTabButtonCRBackgroundFrameInactive] = {kColorToolbar};

  // New tab page.
  if (dark_mode) {
    mixer[kColorNewTabPageBackground] = ui::BlendForMinContrast(
        ui::AlphaBlend({ui::kColorSysBase}, {kColorToolbar}, 0x55),
        ui::kColorSysOnSurface, ui::kColorSysBase);
    mixer[kColorNewTabPageMostVisitedTileBackground] = {
        kColorNewTabPageButtonBackground};
  } else if (key.user_color_source ==
                 ui::ColorProviderKey::UserColorSource::kAccent &&
             key.user_color.has_value()) {
    mixer[kColorNewTabPageMostVisitedTileBackground] = {
        ui::kColorSysOmniboxContainer};
  }
}

}  // namespace

void AddHeliumChromeColorMixer(ui::ColorProvider* provider,
                               const ui::ColorProviderKey& key) {
  const bool dark_mode =
      key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  ui::ColorMixer& mixer = provider->AddMixer();

  // Translucent, because the default color is the same as the background of the
  // list in some themes.
  mixer[kColorBookmarkManagerItemBackgroundSelected] =
      ui::SetAlpha(ui::kColorSysOnSurface, dark_mode ? 0x29 : 0x1A);

  // The content area separator blended with the toolbar, so that it's opaque.
  mixer[kColorToolbarContentAreaSeparatorSolid] = ui::GetResultingPaintColor(
      kColorToolbarContentAreaSeparator, kColorToolbar);

  if (!ShouldApplyChromeMaterialOverrides(key)) {
    return;
  }

  AddDefaultThemeColors(mixer, key, dark_mode);
}
