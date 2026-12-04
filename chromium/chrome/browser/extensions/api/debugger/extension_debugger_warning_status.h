// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_EXTENSIONS_API_DEBUGGER_EXTENSION_DEBUGGER_WARNING_STATUS_H_
#define CHROME_BROWSER_EXTENSIONS_API_DEBUGGER_EXTENSION_DEBUGGER_WARNING_STATUS_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "base/supports_user_data.h"
#include "extensions/common/extension_id.h"

class Profile;

namespace extensions {

// Profile-wide state for extension debugger clients which require warning UI.
class ExtensionDebuggerWarningStatus : public base::SupportsUserData::Data {
 public:
  struct ExtensionInfo {
    ExtensionId extension_id;
    std::u16string extension_name;
  };

  ExtensionDebuggerWarningStatus();
  ExtensionDebuggerWarningStatus(const ExtensionDebuggerWarningStatus&) =
      delete;
  ExtensionDebuggerWarningStatus& operator=(
      const ExtensionDebuggerWarningStatus&) = delete;
  ~ExtensionDebuggerWarningStatus() override;

  // Returns the lazily-created status owned by `profile`.
  static ExtensionDebuggerWarningStatus& Get(Profile& profile);

  base::CallbackListSubscription RegisterClient(
      const ExtensionId& extension_id,
      const std::string& extension_name,
      base::OnceClosure stop_callback);
  base::CallbackListSubscription AddStatusChangedCallback(
      base::RepeatingClosure state_changed_callback);

  bool HasExtensions() const;
  std::vector<ExtensionInfo> GetExtensions() const;

  // Stops every debugger client registered by `extension_id`.
  void StopExtension(const ExtensionId& extension_id);

 private:
  struct ExtensionEntry;

  void OnClientRemoved(const ExtensionId& extension_id);
  void OnAutocloseTimer(const ExtensionId& extension_id);

  std::map<ExtensionId, std::unique_ptr<ExtensionEntry>> entries_;
  base::RepeatingClosureList status_changed_callbacks_;
};

}  // namespace extensions

#endif  // CHROME_BROWSER_EXTENSIONS_API_DEBUGGER_EXTENSION_DEBUGGER_WARNING_STATUS_H_
