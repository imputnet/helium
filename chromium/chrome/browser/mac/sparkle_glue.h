// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_MAC_SPARKLE_GLUE_H_
#define CHROME_BROWSER_MAC_SPARKLE_GLUE_H_

#include <optional>
#include <string>

// Sparkle browser updates. UI thread only.
namespace helium {

// Starts Sparkle, or shows a pending approval in a newly loaded profile. Checks
// only run while a profile allows updates.
void StartSparkleUpdater();

// Version of a downloaded update that awaits a relaunch.
std::optional<std::string> GetSparklePendingUpdateVersion();

// Installs the pending update and relaunches; false if there is none.
bool RelaunchToInstallSparkleUpdate();

}  // namespace helium

#endif  // CHROME_BROWSER_MAC_SPARKLE_GLUE_H_
