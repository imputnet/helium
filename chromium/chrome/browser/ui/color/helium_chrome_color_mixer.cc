// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/color/helium_chrome_color_mixer.h"

#include "chrome/browser/themes/theme_properties.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/color/chrome_color_provider_utils.h"
#include "chrome/grit/theme_resources.h"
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
  mixer[kColorInfoBarBackground] = {kColorToolbar};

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

// Used if the contrast is increased in the system settings, except on platforms
// where the system also provides the colors. Everything keeps the colors of the
// current theme, but text is as readable as possible, and the active tab has an
// outline. Its background can't have enough contrast with both the frame and
// the text of the tab.
void AddHighContrastColors(ui::ColorMixer& mixer, bool dark_mode) {
  if (dark_mode) {
    mixer[ui::kColorFrameActive] = {ui::kColorSysHeader};
    mixer[kColorTabBackgroundActiveFrameActive] = {ui::kColorSysBase};
  }
  mixer[kColorTabBackgroundActiveFrameInactive] = {
      kColorTabBackgroundActiveFrameActive};
  for (const ui::ColorId id : {kColorTabBackgroundSelectedFrameActive,
                               kColorTabBackgroundSelectedFrameInactive,
                               kColorTabBackgroundSelectedHoverFrameActive,
                               kColorTabBackgroundSelectedHoverFrameInactive}) {
    mixer[id] = {kColorTabBackgroundActiveFrameActive};
  }
  mixer[kColorTabForegroundActiveFrameActive] =
      ui::GetColorWithMaxContrast(kColorTabBackgroundActiveFrameActive);

  // Text, icons and separators on the frame.
  mixer[kColorToolbarText] = ui::GetColorWithMaxContrast(kColorToolbar);
  for (const ui::ColorId id :
       {kColorFrameCaptionActive, kColorFrameCaptionInactive,
        kColorInfoBarContentAreaSeparator, kColorLocationBarBorder,
        kColorNewTabButtonCRForegroundFrameActive,
        kColorNewTabButtonCRForegroundFrameInactive,
        kColorTabForegroundInactiveFrameActive, kColorTabOutline,
        kColorToolbarButtonIcon, kColorToolbarButtonText,
        kColorToolbarContentAreaSeparator,
        kColorToolbarExtensionSeparatorEnabled}) {
    mixer[id] = {kColorToolbarText};
  }
  mixer[kColorToolbarButtonIconInactive] =
      ui::BlendForMinContrast(ui::kColorSysOnSurfaceSubtle, kColorToolbar);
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

  // Only visible if the contrast is increased.
  mixer[kColorTabOutline] = {SK_ColorTRANSPARENT};

  // The status bubble looks like the address bar, with the text of the active
  // tab. kColorStatusBubbleShadow is the color of its outline.
  mixer[kColorStatusBubbleBackgroundFrameActive] = {
      ui::kColorSysOmniboxContainer};
  mixer[kColorStatusBubbleBackgroundFrameInactive] = {
      kColorStatusBubbleBackgroundFrameActive};
  mixer[kColorStatusBubbleForegroundFrameActive] = {
      kColorTabForegroundActiveFrameActive};
  mixer[kColorStatusBubbleForegroundFrameInactive] = {
      kColorTabForegroundActiveFrameInactive};
  mixer[kColorStatusBubbleShadow] = {kColorToolbarSeparator};

  // The content area separator blended with the toolbar, so that it's opaque.
  mixer[kColorToolbarContentAreaSeparatorSolid] = ui::GetResultingPaintColor(
      kColorToolbarContentAreaSeparator, kColorToolbar);

  if (!ShouldApplyChromeMaterialOverrides(key)) {
    return;
  }

  AddDefaultThemeColors(mixer, key, dark_mode);
  if (ShouldApplyHighContrastColors(key)) {
    AddHighContrastColors(mixer, dark_mode);
  }
}

void AddHeliumCustomThemeColorMixer(ui::ColorProvider* provider,
                                    const ui::ColorProviderKey& key) {
  const auto& theme = key.custom_theme;
  using ThemeType =
      ui::ColorProviderKey::ThemeInitializerSupplier::ThemeType;
  if (!theme || key.app_controller ||
      key.contrast_mode != ui::ColorProviderKey::ContrastMode::kNormal ||
      key.forced_colors != ui::ColorProviderKey::ForcedColors::kNone ||
      (theme->get_theme_type() != ThemeType::kExtension &&
       theme->get_theme_type() != ThemeType::kAutogenerated)) {
    return;
  }
  for (const int image_id :
       {IDR_THEME_FRAME, IDR_THEME_FRAME_INACTIVE, IDR_THEME_FRAME_OVERLAY,
        IDR_THEME_FRAME_OVERLAY_INACTIVE, IDR_THEME_TOOLBAR,
        IDR_THEME_TAB_BACKGROUND, IDR_THEME_TAB_BACKGROUND_INACTIVE}) {
    if (theme->HasCustomImage(image_id)) {
      return;
    }
  }

  // Read the theme's colors before overriding them: the toolbar color becomes
  // the active tab color, so it has to be kept as a plain color.
  SkColor frame_color;
  SkColor tab_color;
  if (!theme->GetColor(ThemeProperties::COLOR_FRAME_ACTIVE, &frame_color) ||
      !theme->GetColor(ThemeProperties::COLOR_TOOLBAR, &tab_color)) {
    return;
  }
  SkColor omnibox_color = tab_color;
  SkColor explicit_omnibox_color;
  if (theme->GetColor(ThemeProperties::COLOR_OMNIBOX_BACKGROUND,
                      &explicit_omnibox_color)) {
    omnibox_color = explicit_omnibox_color;
  }

  ui::ColorMixer& mixer = provider->AddMixer();
  mixer[kColorToolbar] = {frame_color};
  mixer[kColorTabBackgroundActiveFrameActive] = {tab_color};
  mixer[kColorTabBackgroundActiveFrameInactive] = {
      kColorTabBackgroundActiveFrameActive};
  mixer[kColorLocationBarBackground] = {omnibox_color};
  mixer[kColorToolbarBackgroundSubtleEmphasis] = {
      kColorLocationBarBackground};
  mixer[kColorLocationBarBackgroundHovered] =
      ui::BlendTowardMaxContrast(kColorLocationBarBackground, 0x0A);
  mixer[kColorOmniboxResultsBackground] = {kColorLocationBarBackground};
  mixer[kColorOmniboxText] = ui::BlendForMinContrast(
      ui::FromTransformInput(), kColorLocationBarBackground);
  mixer[kColorStatusBubbleBackgroundFrameActive] = {
      kColorLocationBarBackground};
  mixer[kColorStatusBubbleForegroundFrameActive] = {kColorOmniboxText};
  mixer[kColorStatusBubbleForegroundFrameInactive] = {kColorOmniboxText};

  // The theme's foregrounds were tuned for its own toolbar and active tab
  // colors. Keep their hue, but make them readable on the new backgrounds.
  for (const ui::ColorId id :
       {kColorToolbarText, kColorToolbarButtonIcon,
        kColorToolbarButtonIconHovered, kColorToolbarButtonIconPressed,
        kColorBookmarkBarForeground}) {
    mixer[id] = ui::BlendForMinContrast(ui::FromTransformInput(),
                                        kColorToolbar);
  }
  mixer[kColorTabForegroundActiveFrameActive] = ui::BlendForMinContrast(
      ui::FromTransformInput(), kColorTabBackgroundActiveFrameActive);
  mixer[kColorTabForegroundActiveFrameInactive] = ui::BlendForMinContrast(
      ui::FromTransformInput(), kColorTabBackgroundActiveFrameInactive);
}
