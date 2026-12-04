// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_SETTINGS_BROWSER_SHORTCUTS_HANDLER_H_
#define CHROME_BROWSER_UI_WEBUI_SETTINGS_BROWSER_SHORTCUTS_HANDLER_H_

#include "chrome/browser/ui/browser_shortcuts/browser_shortcut_service.h"
#include "chrome/browser/ui/webui/settings/browser_shortcuts.mojom.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace settings {

class BrowserShortcutsHandler
    : public mojom::BrowserShortcutsHandler,
      public browser_shortcuts::BrowserShortcutService::Observer {
 public:
  BrowserShortcutsHandler(
      mojo::PendingRemote<mojom::BrowserShortcutsPage> page,
      mojo::PendingReceiver<mojom::BrowserShortcutsHandler> receiver,
      browser_shortcuts::BrowserShortcutService* service);
  BrowserShortcutsHandler(const BrowserShortcutsHandler&) = delete;
  BrowserShortcutsHandler& operator=(const BrowserShortcutsHandler&) = delete;
  ~BrowserShortcutsHandler() override;

  // mojom::BrowserShortcutsHandler:
  void GetCommands(GetCommandsCallback callback) override;
  void AssignAcceleratorToCommand(
      int32_t command_id,
      const std::string& serialized_accelerator,
      AssignAcceleratorToCommandCallback callback) override;
  void UnassignAcceleratorFromCommand(
      int32_t command_id,
      const std::string& serialized_accelerator,
      UnassignAcceleratorFromCommandCallback callback) override;
  void ResetAcceleratorsForCommand(
      int32_t command_id,
      ResetAcceleratorsForCommandCallback callback) override;
  void ResetAccelerators(ResetAcceleratorsCallback callback) override;
  void GetAcceleratorDisplayText(
      const std::string& serialized_accelerator,
      GetAcceleratorDisplayTextCallback callback) override;

  // browser_shortcuts::BrowserShortcutService::Observer:
  void OnBrowserShortcutsChanged() override;

 private:
  mojom::BrowserShortcutCommandPtr MakeCommand(
      const browser_shortcuts::CommandInfo& command) const;
  mojom::BrowserShortcutsEventPtr MakeFullEvent() const;

  mojo::Remote<mojom::BrowserShortcutsPage> page_;
  mojo::Receiver<mojom::BrowserShortcutsHandler> receiver_;
  raw_ptr<browser_shortcuts::BrowserShortcutService> service_;
};

}  // namespace settings

#endif  // CHROME_BROWSER_UI_WEBUI_SETTINGS_BROWSER_SHORTCUTS_HANDLER_H_
