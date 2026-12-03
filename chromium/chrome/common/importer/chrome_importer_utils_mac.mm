/* Copyright (c) 2018 The Brave Authors, 2025 imput. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <Cocoa/Cocoa.h>
#include <sys/param.h>

#include "chrome/common/importer/chrome_importer_utils.h"

#include "base/apple/foundation_util.h"
#include "base/files/file_util.h"

base::FilePath GetChromeUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Google/Chrome");
}

base::FilePath GetChromeBetaUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Google/Chrome Beta");
}

base::FilePath GetChromeDevUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Google/Chrome Dev");
}

base::FilePath GetCanaryUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Google/Chrome Canary");
}

base::FilePath GetVivaldiUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Vivaldi");
}

base::FilePath GetChromiumUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Chromium");
}

base::FilePath GetEdgeUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Microsoft Edge");
}

base::FilePath GetOperaUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/com.operasoftware.Opera");
}

base::FilePath GetYandexUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support/Yandex/YandexBrowser");
}

base::FilePath GetWhaleUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support").Append("Naver").Append("Whale");
}

base::FilePath GetArcUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support").Append("Arc").Append("User Data");
}

base::FilePath GetDiaUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support").Append("Dia").Append("User Data");
}

base::FilePath GetCometUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support").Append("Comet");
}

base::FilePath GetBraveUserDataFolder() {
  base::FilePath result = base::apple::GetUserLibraryPath();
  return result.Append("Application Support").Append("BraveSoftware").Append("Brave-Browser");
}
