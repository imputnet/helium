// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/color/helium_chrome_color_mixer.h"

#include <map>
#include <set>

#include "base/memory/ref_counted.h"
#include "chrome/browser/themes/custom_theme_supplier.h"
#include "chrome/browser/themes/theme_properties.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/color/chrome_color_mixers.h"
#include "chrome/grit/theme_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixers.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/gfx/color_utils.h"

namespace {

using ThemeType = ui::ColorProviderKey::ThemeInitializerSupplier::ThemeType;

// A CustomThemeSupplier with a fixed set of colors, like an extension theme.
class TestThemeSupplier : public CustomThemeSupplier {
 public:
  explicit TestThemeSupplier(ThemeType type) : CustomThemeSupplier(type) {}
  ~TestThemeSupplier() override = default;

  void SetColor(int id, SkColor color) override { colors_[id] = color; }

  void SetCustomImage(int id) { custom_image_ids_.insert(id); }

  bool GetColor(int id, SkColor* color) const override {
    const auto it = colors_.find(id);
    if (it == colors_.end()) {
      return false;
    }
    *color = it->second;
    return true;
  }

  bool HasCustomImage(int id) const override {
    return custom_image_ids_.count(id) != 0;
  }

 private:
  std::map<int, SkColor> colors_;
  std::set<int> custom_image_ids_;
};

struct ThemeColors {
  SkColor frame;
  SkColor tab;
  SkColor omnibox;
  bool has_omnibox;
};

scoped_refptr<TestThemeSupplier> MakeExtensionTheme(const ThemeColors& colors) {
  auto theme = base::MakeRefCounted<TestThemeSupplier>(ThemeType::kExtension);
  theme->SetColor(ThemeProperties::COLOR_FRAME_ACTIVE, colors.frame);
  theme->SetColor(ThemeProperties::COLOR_TOOLBAR, colors.tab);
  if (colors.has_omnibox) {
    theme->SetColor(ThemeProperties::COLOR_OMNIBOX_BACKGROUND,
                    colors.omnibox);
  }
  return theme;
}

void BuildProvider(ui::ColorProvider* provider,
                   const ui::ColorProviderKey& key) {
  ui::AddColorMixers(provider, key);
  AddChromeColorMixers(provider, key);
}

}  // namespace

TEST(HeliumChromeColorMixerTest, SolidExtensionTheme) {
  constexpr SkColor kFrame = SkColorSetRGB(0x10, 0x20, 0x30);
  constexpr SkColor kTab = SkColorSetRGB(0xF0, 0xE0, 0xD0);
  ui::ColorProvider provider;
  ui::ColorProviderKey key;
  key.custom_theme = MakeExtensionTheme({kFrame, kTab, SK_ColorTRANSPARENT,
                                         /*has_omnibox=*/false});
  BuildProvider(&provider, key);

  EXPECT_EQ(provider.GetColor(ui::kColorFrameActive), kFrame);
  EXPECT_EQ(provider.GetColor(kColorToolbar), kFrame);
  EXPECT_EQ(provider.GetColor(kColorTabBackgroundActiveFrameActive), kTab);
  EXPECT_EQ(provider.GetColor(kColorTabBackgroundActiveFrameInactive), kTab);
  EXPECT_EQ(provider.GetColor(kColorLocationBarBackground), kTab);
  EXPECT_EQ(provider.GetColor(kColorOmniboxResultsBackground), kTab);
  EXPECT_EQ(provider.GetColor(kColorToolbarBackgroundSubtleEmphasis), kTab);
  EXPECT_EQ(provider.GetColor(kColorStatusBubbleBackgroundFrameActive), kTab);
  EXPECT_GE(color_utils::GetContrastRatio(provider.GetColor(kColorToolbarText),
                                          kFrame),
            color_utils::kMinimumReadableContrastRatio);
  EXPECT_GE(
      color_utils::GetContrastRatio(
          provider.GetColor(kColorTabForegroundActiveFrameActive), kTab),
      color_utils::kMinimumReadableContrastRatio);
  EXPECT_GE(color_utils::GetContrastRatio(provider.GetColor(kColorOmniboxText),
                                          kTab),
            color_utils::kMinimumReadableContrastRatio);
}
