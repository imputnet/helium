// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_HELIUM_ZEN_MODE_STATE_H_
#define CHROME_BROWSER_UI_VIEWS_HELIUM_ZEN_MODE_STATE_H_

struct ZenModeState {
  bool enabled = false;
  bool top_pinned = false;
  bool side_pinned = false;
  float top_chrome_ratio = 1.f;
  float side_chrome_ratio = 1.f;
};

#endif  // CHROME_BROWSER_UI_VIEWS_HELIUM_ZEN_MODE_STATE_H_
