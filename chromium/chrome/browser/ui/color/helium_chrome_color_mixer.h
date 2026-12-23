// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_COLOR_HELIUM_CHROME_COLOR_MIXER_H_
#define CHROME_BROWSER_UI_COLOR_HELIUM_CHROME_COLOR_MIXER_H_

#include "ui/color/color_provider_key.h"

namespace ui {
class ColorProvider;
}  // namespace ui

// Adds a color mixer to `provider` with the colors of Helium's browser UI. It
// overrides colors from the material mixers, so it has to be added after them.
void AddHeliumChromeColorMixer(ui::ColorProvider* provider,
                               const ui::ColorProviderKey& key);

// Adapts solid custom themes (extensions and policy colors) to Helium's
// frame-first layout. It has to be added after the custom theme's own mixer,
// which it overrides.
void AddHeliumCustomThemeColorMixer(ui::ColorProvider* provider,
                                    const ui::ColorProviderKey& key);

#endif  // CHROME_BROWSER_UI_COLOR_HELIUM_CHROME_COLOR_MIXER_H_
