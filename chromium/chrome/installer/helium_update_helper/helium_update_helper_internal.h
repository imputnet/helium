// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_INSTALLER_HELIUM_UPDATE_HELPER_HELIUM_UPDATE_HELPER_INTERNAL_H_
#define CHROME_INSTALLER_HELIUM_UPDATE_HELPER_HELIUM_UPDATE_HELPER_INTERNAL_H_

#include <windows.h>

#include <cstdint>
#include <string>

#include "base/containers/span.h"
#include "base/files/file_path.h"

namespace helium_updater {

// Process exit codes, also returned by ApplyUpdate.
enum ExitCode {
  kOk = 0,
  kBadArgs = 2,
  kCannotOpenPayload = 3,
  kVerificationFailed = 4,
  kInstallLaunchFailed = 5,
  kInstallFailed = 6,
  kBrowserStillRunning = 7,
};

// Writes a message to the Windows Application event log under
// the helper source. `type` is an EVENTLOG_* severity.
void LogEvent(WORD type, const std::wstring& message);

// Reads the localized string identified by `base_message_id`
// (an installer IDS_*_BASE id) from the embedded string table
// for the OS UI language. Returns an empty string on failure.
std::wstring LocalizedString(int base_message_id);

// Returns true if `path` is a local, absolute, non-UNC path.
bool IsAcceptablePayloadPath(const base::FilePath& path);

// Returns true if the payload is Authenticode-trusted AND either signed by
// Helium's organization or carrying a valid EdDSA signature.
// - `file` is the open handle to the payload at `path`.
// - `signature_b64` is the base64 ed25519 detached signature of `bytes`.
bool VerifyPayload(HANDLE file,
                   const base::FilePath& path,
                   base::span<const uint8_t> bytes,
                   const std::string& signature_b64);

// Verifies and runs the payload (assuming the browser has already exited).
// Returns an ExitCode, does not relaunch.
int ApplyUpdate(const base::FilePath& payload, const std::string& signature);

// Relaunches the installed chrome.exe de-elevated via the shell.
// Returns false on failure.
bool RelaunchBrowser();

// Runs ApplyUpdate on a worker thread behind a marquee progress dialog
// and returns its ExitCode.
int InstallWithProgressUI(const base::FilePath& payload,
                          const std::string& signature);

// Shows a modal dialog reporting that the update failed.
void ShowUpdateFailedDialog();

}  // namespace helium_updater

#endif  // CHROME_INSTALLER_HELIUM_UPDATE_HELPER_HELIUM_UPDATE_HELPER_INTERNAL_H_
