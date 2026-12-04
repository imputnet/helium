// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_METADATA_H_
#define CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_METADATA_H_

#include <optional>
#include <string>
#include <vector>

class PrefService;

namespace browser_shortcuts {

struct BrowserShortcutCommandLabel {
  int message_id = 0;
  std::optional<std::u16string> replacement;
};

// Returns the localized string id for a browser command exposed by
// chrome/browser/ui/accelerator_table.cc. This is intentionally switch-based so
// new accelerator-table commands fail loudly until they receive a user-visible
// label.
std::optional<BrowserShortcutCommandLabel> GetBrowserShortcutCommandLabel(
    int command_id,
    const PrefService* prefs);

// Commands that should be user-assignable even though they do not have a
// direct default accelerator in chrome/browser/ui/accelerator_table.cc.
std::vector<int> GetBrowserShortcutCommandsWithoutDefault(
    const PrefService* prefs);

bool IsBrowserShortcutDefaultUserModifiable(int command_id);

}  // namespace browser_shortcuts

#endif  // CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_METADATA_H_
