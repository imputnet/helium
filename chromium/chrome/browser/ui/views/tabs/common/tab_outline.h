// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_COMMON_TAB_OUTLINE_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_COMMON_TAB_OUTLINE_H_

#include "chrome/browser/ui/tabs/tab_style.h"

class SkPath;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace ui {
class ColorProvider;
}  // namespace ui

// Paints an outline inside of active and selected tabs, if the colors have one.
// This is only the case if the contrast is increased in the system settings.
// `canvas` has to be in physical pixels and clipped to `path`, the shape of the
// tab.
void PaintTabOutline(gfx::Canvas* canvas,
                     const SkPath& path,
                     float scale,
                     TabStyle::TabSelectionState selection_state,
                     const ui::ColorProvider* color_provider);

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_COMMON_TAB_OUTLINE_H_
