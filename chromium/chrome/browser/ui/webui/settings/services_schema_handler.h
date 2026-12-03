// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_SETTINGS_SERVICES_SCHEMA_HANDLER_H_
#define CHROME_BROWSER_UI_WEBUI_SETTINGS_SERVICES_SCHEMA_HANDLER_H_

#include <optional>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/values.h"
#include "content/public/browser/web_ui_message_handler.h"

class Profile;
class PrefService;

class HeliumServicesSchemaHandler : public content::WebUIMessageHandler {
 public:
  explicit HeliumServicesSchemaHandler(Profile* profile);
  HeliumServicesSchemaHandler(const HeliumServicesSchemaHandler&) = delete;
  HeliumServicesSchemaHandler& operator=(const HeliumServicesSchemaHandler&) =
      delete;
  ~HeliumServicesSchemaHandler() override;

  // SettingsPageUIHandler:
  void RegisterMessages() override;

 private:
  void HandleChangelogRequest(const base::ListValue&);
  void HandleChangelogAcknowledgment(const base::ListValue&);

  raw_ptr<PrefService> pref_service_ = nullptr;
};

#endif  // CHROME_BROWSER_UI_WEBUI_SETTINGS_SERVICES_SCHEMA_HANDLER_H_
