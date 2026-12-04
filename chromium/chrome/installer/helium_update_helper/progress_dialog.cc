// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <windows.h>

#include <commctrl.h>

#include <atomic>
#include <utility>

#include "base/threading/simple_thread.h"
#include "chrome/installer/helium_update_helper/helium_update_helper_internal.h"
#include "chrome/installer/util/installer_util_strings.h"

namespace helium_updater {

namespace {

class InstallJob : public base::DelegateSimpleThread::Delegate {
 public:
  InstallJob(base::FilePath payload, std::string signature)
      : payload_(std::move(payload)), signature_(std::move(signature)) {}

  void Run() override {
    result_.store(ApplyUpdate(payload_, signature_), std::memory_order_release);
    done_.store(true, std::memory_order_release);
  }

  bool done() const { return done_.load(std::memory_order_acquire); }
  int result() const { return result_.load(std::memory_order_acquire); }

 private:
  const base::FilePath payload_;
  const std::string signature_;
  std::atomic<bool> done_{false};
  std::atomic<int> result_{kInstallFailed};
};

HRESULT CALLBACK ProgressDialogCallback(HWND hwnd,
                                        UINT msg,
                                        WPARAM wparam,
                                        LPARAM lparam,
                                        LONG_PTR data) {
  auto* job = reinterpret_cast<InstallJob*>(data);
  switch (msg) {
    case TDN_CREATED:
      ::SendMessageW(hwnd, TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 30);
      // The install can't be safely interrupted; the Cancel button exists only
      // as the handle we use to close the dialog, so show it disabled.
      ::SendMessageW(hwnd, TDM_ENABLE_BUTTON, IDCANCEL, FALSE);
      break;
    case TDN_TIMER:
      if (job->done()) {
        ::SendMessageW(hwnd, TDM_ENABLE_BUTTON, IDCANCEL, TRUE);
        ::SendMessageW(hwnd, TDM_CLICK_BUTTON, IDCANCEL, 0);
      }
      break;
    case TDN_BUTTON_CLICKED:
      // Esc and the title-bar close also map to Cancel; block them until done.
      if (wparam == IDCANCEL && !job->done()) {
        return S_FALSE;
      }
      break;
  }
  return S_OK;
}

}  // namespace

int InstallWithProgressUI(const base::FilePath& payload,
                          const std::string& signature) {
  InstallJob job(payload, signature);
  base::DelegateSimpleThread thread(&job, "HeliumInstall");
  thread.Start();

  const std::wstring title = LocalizedString(IDS_PRODUCT_NAME_BASE);
  const std::wstring instruction = LocalizedString(IDS_INSTALLING_BASE);

  TASKDIALOGCONFIG config = {};
  config.cbSize = sizeof(config);
  config.dwFlags = TDF_SHOW_MARQUEE_PROGRESS_BAR | TDF_CALLBACK_TIMER;
  config.dwCommonButtons = TDCBF_CANCEL_BUTTON;  // disabled; close handle only
  config.pszWindowTitle = title.c_str();
  config.pszMainInstruction = instruction.c_str();
  config.pfCallback = &ProgressDialogCallback;
  config.lpCallbackData = reinterpret_cast<LONG_PTR>(&job);
  ::TaskDialogIndirect(&config, nullptr, nullptr, nullptr);

  thread.Join();
  return job.result();
}

void ShowUpdateFailedDialog() {
  const std::wstring title = LocalizedString(IDS_PRODUCT_NAME_BASE);
  const std::wstring message = LocalizedString(IDS_INSTALL_FAILED_BASE);

  TASKDIALOGCONFIG config = {};
  config.cbSize = sizeof(config);
  config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
  config.dwCommonButtons = TDCBF_OK_BUTTON;
  config.pszWindowTitle = title.c_str();
  config.pszMainIcon = TD_ERROR_ICON;
  config.pszMainInstruction = message.c_str();
  ::TaskDialogIndirect(&config, nullptr, nullptr, nullptr);
}

}  // namespace helium_updater
