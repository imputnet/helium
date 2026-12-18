// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/common/tab_outline.h"

#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"

void PaintTabOutline(gfx::Canvas* canvas,
                     const SkPath& path,
                     float scale,
                     TabStyle::TabSelectionState selection_state,
                     const ui::ColorProvider* color_provider) {
  if (!color_provider ||
      selection_state == TabStyle::TabSelectionState::kInactive) {
    return;
  }
  const SkColor color = color_provider->GetColor(kColorTabOutline);
  if (SkColorGetA(color) == SK_AlphaTRANSPARENT) {
    return;
  }

  // The active tab has a thicker outline than other selected tabs.
  const int thickness =
      selection_state == TabStyle::TabSelectionState::kActive ? 2 : 1;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  // The outer half is clipped.
  flags.setStrokeWidth(2 * thickness * scale);
  canvas->DrawPath(path, flags);
}
