// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/color/helium_ui_color_mixer.h"

#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_recipe.h"

namespace ui {

void AddHeliumUiColorMixer(ColorProvider* provider,
                           const ColorProviderKey& key) {
  const bool dark_mode = key.color_mode == ColorProviderKey::ColorMode::kDark;
  ColorMixer& mixer = provider->AddMixer();

  mixer[kColorBubbleBorder] = {dark_mode ? kColorSysStateHoverOnSubtle
                                         : kColorSysSurfaceVariant};
}

}  // namespace ui
