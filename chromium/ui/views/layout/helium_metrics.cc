// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/layout/helium_metrics.h"

#include "ui/views/layout/layout_provider.h"

namespace views {

std::optional<int> GetHeliumDistanceMetric(int metric) {
  if (metric == DISTANCE_BUTTON_HORIZONTAL_PADDING) {
    return 14;
  }
  return std::nullopt;
}

std::optional<int> GetHeliumCornerRadius(int token) {
  switch (token) {
    case kButtonRadius:
      return 7;
    case kDialogRadius:
    case kMenuRadius:
    case kMenuAuxRadius:
    case kMenuTouchRadius:
      return 8;
    default:
      return std::nullopt;
  }
}

}  // namespace views
