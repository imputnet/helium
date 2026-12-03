// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/browser_shortcuts/browser_shortcut_prefs.h"

#include "components/prefs/pref_registry_simple.h"

namespace browser_shortcuts::prefs {

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kCustomAccelerators);
}

}  // namespace browser_shortcuts::prefs
