// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_WIN_WINSPARKLE_GLUE_H_
#define CHROME_BROWSER_WIN_WINSPARKLE_GLUE_H_

class PrefService;
class Profile;

namespace helium {

bool WinSparkleEnabled(PrefService* prefs);
void InitializeWinSparkle(Profile* profile);
bool ApplicationIsNearlyUpdated();
bool MaybeElevateSystemUpdateOnRelaunch();

}  // namespace helium

#endif  // CHROME_BROWSER_WIN_WINSPARKLE_GLUE_H_
