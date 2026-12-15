// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/helium/chrome_metrics.h"

#include "chrome/browser/ui/views/chrome_layout_provider.h"

std::optional<int> GetHeliumChromeDistanceMetric(int metric) {
  switch (metric) {
    case DISTANCE_INFOBAR_HEIGHT:
      return 44;
    case DISTANCE_TOAST_BUBBLE_BETWEEN_LABEL_ACTION_BUTTON_SPACING:
    case DISTANCE_TOAST_BUBBLE_BETWEEN_LABEL_MENU_BUTTON_SPACING:
      return 14;
    case DISTANCE_TOAST_BUBBLE_BROWSER_WINDOW_MARGIN:
      return 6;
    case DISTANCE_TOAST_BUBBLE_HEIGHT:
      return 32;
    case DISTANCE_TOAST_BUBBLE_HEIGHT_ACTION_BUTTON:
      return 28;
    case DISTANCE_TOAST_BUBBLE_ICON_SIZE:
    case DISTANCE_TOAST_BUBBLE_MENU_ICON_SIZE:
      return 18;
    case DISTANCE_TOAST_BUBBLE_MARGIN_LEFT:
      return 10;
    case DISTANCE_TOAST_BUBBLE_MARGIN_RIGHT_LABEL:
      return 14;
    default:
      return std::nullopt;
  }
}
