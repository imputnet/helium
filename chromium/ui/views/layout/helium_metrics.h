// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_LAYOUT_HELIUM_METRICS_H_
#define UI_VIEWS_LAYOUT_HELIUM_METRICS_H_

#include <optional>

namespace views {

// Returns the size for the DistanceMetric, if it's not the same as in Chromium.
std::optional<int> GetHeliumDistanceMetric(int metric);

// Returns the corner radius for the ShapeContextToken, if it's not the same as
// in Chromium.
std::optional<int> GetHeliumCornerRadius(int token);

}  // namespace views

#endif  // UI_VIEWS_LAYOUT_HELIUM_METRICS_H_
