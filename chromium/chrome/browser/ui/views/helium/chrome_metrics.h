// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_HELIUM_CHROME_METRICS_H_
#define CHROME_BROWSER_UI_VIEWS_HELIUM_CHROME_METRICS_H_

#include <optional>

// The sizes of Helium's browser UI. They're applied on top of the sizes in
// ChromeLayoutProvider. The sizes of basic components, such as buttons and
// menus, are in ui/views/layout/helium_metrics.h.

// Returns the size for the ChromeDistanceMetric, if it's not the same as in
// Chromium.
std::optional<int> GetHeliumChromeDistanceMetric(int metric);

#endif  // CHROME_BROWSER_UI_VIEWS_HELIUM_CHROME_METRICS_H_
