// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
//
// Elevated apply helper for Helium's *system-level* auto-updates.
// Launched by the browser when the user clicks Relaunch.
// Args:  --payload=<mini_installer.exe>  --signature=<base64 ed25519>
//        --wait-pid=<browser process id>

#include <windows.h>

#include <cstdint>
#include <string>

#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/process/process.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/win/scoped_com_initializer.h"
#include "chrome/install_static/product_install_details.h"
#include "chrome/installer/helium_update_helper/helium_update_helper_internal.h"

namespace {
// How long to wait for the browser to exit before applying the update.
constexpr base::TimeDelta kBrowserExitTimeout = base::Minutes(2);
}  // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int) {
  base::AtExitManager exit_manager;
  ::SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
  base::CommandLine::Init(0, nullptr);
  install_static::InitializeProductDetailsForPrimaryModule();

  base::win::ScopedCOMInitializer com_initializer;
  const base::CommandLine& command = *base::CommandLine::ForCurrentProcess();
  const base::FilePath payload = command.GetSwitchValuePath("payload");
  const std::string signature =
      base::WideToUTF8(command.GetSwitchValueNative("signature"));

  uint32_t pid = 0;
  if (base::StringToUint(
          base::WideToUTF8(command.GetSwitchValueNative("wait-pid")), &pid) &&
      pid) {
    base::Process browser = base::Process::Open(pid);
    if (browser.IsValid() &&
        !browser.WaitForExitWithTimeout(kBrowserExitTimeout, nullptr)) {
      return helium_updater::kBrowserStillRunning;
    }
  }

  const int result = helium_updater::InstallWithProgressUI(payload, signature);
  if (result != helium_updater::kOk) {
    helium_updater::ShowUpdateFailedDialog();
  }

  helium_updater::RelaunchBrowser();
  return result;
}
