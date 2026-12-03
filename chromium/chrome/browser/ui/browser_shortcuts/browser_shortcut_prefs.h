// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_PREFS_H_
#define CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_PREFS_H_

class PrefRegistrySimple;

namespace browser_shortcuts::prefs {

inline constexpr char kCustomAccelerators[] =
    "helium.browser.custom_accelerators";

void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace browser_shortcuts::prefs

#endif  // CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_PREFS_H_
