// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <windows.h>

#include <cstdint>
#include <vector>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/strcat_win.h"
#include "base/strings/string_number_conversions_win.h"
#include "base/version.h"
#include "base/version_info/version_info.h"
#include "base/win/elevation_util.h"
#include "chrome/installer/helium_update_helper/helium_update_helper_internal.h"
#include "chrome/installer/util/helper.h"

namespace helium_updater {

namespace {

// Upper bound on the update payload we'll read into memory. The mini_installer
// is hundred to a few hundred MB; reject anything beyond 512 MiB as bogus.
constexpr int64_t kMaxPayloadBytes = int64_t{512} * 1024 * 1024;

base::FilePath InstalledChromeExe() {
  base::FilePath exe;
  if (!base::PathService::Get(base::FILE_EXE, &exe)) {
    return base::FilePath();
  }
  return exe.DirName().DirName().Append(FILE_PATH_LITERAL("chrome.exe"));
}

}  // namespace

int ApplyUpdate(const base::FilePath& payload, const std::string& signature) {
  if (!IsAcceptablePayloadPath(payload)) {
    LogEvent(EVENTLOG_ERROR_TYPE,
             L"Payload path missing or not a local absolute path");
    return kBadArgs;
  }

  base::File file(payload, base::File::FLAG_OPEN | base::File::FLAG_READ |
                               base::File::FLAG_WIN_EXCLUSIVE_WRITE);
  if (!file.IsValid()) {
    LogEvent(EVENTLOG_ERROR_TYPE, L"Cannot open payload.");
    return kCannotOpenPayload;
  }

  const int64_t length = file.GetLength();
  if (length <= 0 || length > kMaxPayloadBytes) {
    LogEvent(EVENTLOG_ERROR_TYPE, L"Payload too large or unreadable.");
    return kCannotOpenPayload;
  }

  std::vector<uint8_t> bytes(static_cast<size_t>(length));
  if (!file.ReadAndCheck(0, base::span(bytes))) {
    LogEvent(EVENTLOG_ERROR_TYPE, L"Cannot read payload.");
    return kCannotOpenPayload;
  }

  if (!VerifyPayload(file.GetPlatformFile(), payload, bytes, signature)) {
    LogEvent(EVENTLOG_ERROR_TYPE,
             L"Payload failed verification; refusing to install.");
    return kVerificationFailed;
  }

  const base::FilePath browser_exe = InstalledChromeExe();
  base::FilePath helper_dir;
  const bool has_browser_exe = !browser_exe.empty();
  const bool has_helper_dir =
      base::PathService::Get(base::DIR_EXE, &helper_dir);
  const bool can_update =
      has_browser_exe && has_helper_dir &&
      installer::CanUpdateInstallation(
          browser_exe, helper_dir,
          base::Version(version_info::GetHeliumVersionNumber()),
          /*system_install=*/true);

  if (!can_update) {
    LogEvent(EVENTLOG_ERROR_TYPE,
             L"Installation no longer supports updates; refusing to install.");
    return kInstallFailed;
  }

  base::FilePath system_temp;
  base::ScopedTempDir staging_dir;
  if (!base::PathService::Get(base::DIR_SYSTEM_TEMP, &system_temp) ||
      !staging_dir.CreateUniqueTempDirUnderPath(system_temp)) {
    LogEvent(EVENTLOG_ERROR_TYPE, L"Cannot create staging directory.");
    return kInstallFailed;
  }

  const base::FilePath staged_payload =
      staging_dir.GetPath().Append(FILE_PATH_LITERAL("mini_installer.exe"));
  if (!base::WriteFile(staged_payload, bytes)) {
    LogEvent(EVENTLOG_ERROR_TYPE, L"Cannot stage payload.");
    return kInstallFailed;
  }

  // The user could have changed the original while it was being verified.
  base::File staged_file(staged_payload,
                         base::File::FLAG_OPEN | base::File::FLAG_READ |
                             base::File::FLAG_WIN_EXCLUSIVE_WRITE);
  if (!staged_file.IsValid() ||
      !VerifyPayload(staged_file.GetPlatformFile(), staged_payload, bytes,
                     signature)) {
    LogEvent(EVENTLOG_ERROR_TYPE,
             L"Staged payload failed verification; refusing to install.");
    return kVerificationFailed;
  }

  // Run the installer. The browser has exited, so this is a clean install
  // (new version dir + rename), no deferral.
  base::CommandLine command(staged_payload);
  command.AppendSwitch("system-level");
  command.AppendSwitch("do-not-launch-chrome");
  base::LaunchOptions options;
  options.start_hidden = true;
  options.current_directory = system_temp;
  base::Process installer = base::LaunchProcess(command, options);
  if (!installer.IsValid()) {
    LogEvent(EVENTLOG_ERROR_TYPE, L"Failed to launch installer.");
    return kInstallLaunchFailed;
  }

  int exit_code = -1;
  if (!installer.WaitForExit(&exit_code) || exit_code != 0) {
    LogEvent(EVENTLOG_ERROR_TYPE,
             base::StrCat({L"Installer reported failure, exit code ",
                           base::NumberToWString(exit_code)}));
    return kInstallFailed;
  }

  LogEvent(EVENTLOG_INFORMATION_TYPE, L"System update installed.");
  return kOk;
}

bool RelaunchBrowser() {
  const base::FilePath chrome_exe = InstalledChromeExe();
  if (chrome_exe.empty()) {
    return false;
  }
  const HRESULT hr = base::win::RunDeElevatedNoWait(chrome_exe.value(),
                                                    L"--restore-last-session");
  if (FAILED(hr)) {
    LogEvent(EVENTLOG_WARNING_TYPE, L"Relaunch via shell failed.");
    return false;
  }
  return true;
}

}  // namespace helium_updater
