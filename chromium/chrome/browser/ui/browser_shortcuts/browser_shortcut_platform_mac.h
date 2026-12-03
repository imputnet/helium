// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_PLATFORM_MAC_H_
#define CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_PLATFORM_MAC_H_

#include <utility>
#include <vector>

#include "ui/base/accelerators/accelerator.h"

namespace browser_shortcuts {

struct BrowserShortcutPlatformDefaultAccelerator {
  int command_id = 0;
  ui::Accelerator accelerator;
  bool user_modifiable = false;
};

std::vector<BrowserShortcutPlatformDefaultAccelerator>
GetPlatformDefaultAccelerators();

void UpdatePlatformMenuAccelerators(
    const std::vector<std::pair<ui::Accelerator, int>>& accelerators);

}  // namespace browser_shortcuts

#endif  // CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_PLATFORM_MAC_H_
