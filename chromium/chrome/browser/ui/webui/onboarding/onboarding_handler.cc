// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/webui/onboarding/onboarding_handler.h"

#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/extensions/webstore_install_with_prompt.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profiles_state.h"
#include "extensions/browser/webstore_install_result.h"
#include "components/helium_services/pref_names.h"
#include "components/helium_services/schema.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/unloaded_extension_reason.h"
#include "extensions/common/extension.h"

#if BUILDFLAG(IS_MAC)
#include "base/mac/mac_util.h"
#endif

OnboardingMessageHandler::OnboardingMessageHandler(
    content::BrowserContext* browser_context)
    : browser_context_(browser_context),
      profile_(Profile::FromBrowserContext(browser_context)),
      pref_service_(profile_->GetPrefs()) {
  pref_change_registrar_.Init(pref_service_);

  for (const auto [key, _] : GetPreferencesDict()) {
    pref_change_registrar_.Add(
        prefs::kHeliumPrefPrefix + key,
        base::BindRepeating(&OnboardingMessageHandler::OnPreferencesChanged,
                            base::Unretained(this)));
  }
}

OnboardingMessageHandler::~OnboardingMessageHandler() = default;

base::DictValue OnboardingMessageHandler::GetPreferencesDict() {
  std::vector<PrefService::PreferenceValueAndStore> values =
      pref_service_->GetPreferencesValueAndStore();
  base::DictValue output;

  for (const auto& [name, value, _] : values) {
    if (!base::StartsWith(name, prefs::kHeliumPrefPrefix,
                          base::CompareCase::SENSITIVE)) {
      continue;
    }

    output.Set(name.substr(sizeof(prefs::kHeliumPrefPrefix) - 1),
               value.Clone());
  }

  return output;
}

void OnboardingMessageHandler::OnPreferencesChanged() {
  AllowJavascript();
  FireWebUIListener("helium-prefs-changed", GetPreferencesDict());
}

void OnboardingMessageHandler::OnExtensionLoaded(
    content::BrowserContext*,
    const extensions::Extension* extension) {
  AllowJavascript();
  FireWebUIListener("extension-state-changed",
                    base::DictValue().Set(extension->id(), true));
}

void OnboardingMessageHandler::OnExtensionUnloaded(
    content::BrowserContext*,
    const extensions::Extension* extension,
    extensions::UnloadedExtensionReason reason) {
  using extensions::UnloadedExtensionReason;
  if (reason != UnloadedExtensionReason::DISABLE &&
      reason != UnloadedExtensionReason::UNINSTALL) {
    return;
  }

  AllowJavascript();
  FireWebUIListener("extension-state-changed",
                    base::DictValue().Set(extension->id(), false));
}

void OnboardingMessageHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "getPrefs",
      base::BindRepeating(&OnboardingMessageHandler::HandleGetPreferences,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setPref",
      base::BindRepeating(&OnboardingMessageHandler::HandleSetPreference,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "acceptLatestSchema",
      base::BindRepeating(&OnboardingMessageHandler::HandleAcceptSchema,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getProfileName",
      base::BindRepeating(&OnboardingMessageHandler::HandleGetProfileName,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setProfileName",
      base::BindRepeating(&OnboardingMessageHandler::HandleSetProfileName,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "getExtensions",
      base::BindRepeating(&OnboardingMessageHandler::HandleGetExtensions,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "installExtension",
      base::BindRepeating(&OnboardingMessageHandler::HandleInstallExtension,
                          base::Unretained(this)));
#if BUILDFLAG(IS_MAC)
  web_ui()->RegisterMessageCallback(
      "openFilesAndFoldersSettings",
      base::BindRepeating(
          &OnboardingMessageHandler::HandleOpenFilesAndFoldersSettings,
          base::Unretained(this)));
#endif
}

void OnboardingMessageHandler::HandleGetExtensions(
    const base::ListValue& args) {
  CHECK_EQ(1U, args.size());
  const auto& callback_id = args[0].GetString();
  auto* registry = extensions::ExtensionRegistry::Get(browser_context_);

  base::DictValue filtered_extension_data;
  for (const auto& extension : registry->enabled_extensions()) {
    filtered_extension_data.Set(extension->id(), true);
  }

  for (const auto& extension : registry->disabled_extensions()) {
    filtered_extension_data.Set(extension->id(), false);
  }

  // If no one asked for a list of extensions yet, they probably don't
  // care about extension changes, so we defer the observer init to here
  // to avoid sending useless events.
  if (!extension_registry_observation_.IsObserving()) {
    extension_registry_observation_.Observe(registry);
  }

  AllowJavascript();
  ResolveJavascriptCallback(base::Value(std::move(callback_id)),
                            std::move(filtered_extension_data));
}

void OnboardingMessageHandler::HandleInstallExtension(
    const base::ListValue& args) {
  CHECK_EQ(2U, args.size());
  const auto& callback_id = args[0].GetString();
  const auto& extension_id = args[1].GetString();

  // If the extension is already installed, but disabled, enable it.
  const auto* registry = extensions::ExtensionRegistry::Get(browser_context_);
  if (const auto* extension = registry->GetInstalledExtension(extension_id)) {
    DoEnableExtension(callback_id, extension->id());
    return;
  }

  // Otherwise, do the whole dance of installing an extension.
  DoInstallExtension(callback_id, extension_id);
}

void OnboardingMessageHandler::DoEnableExtension(
    const std::string& callback_id,
    const std::string& extension_id) {
  extensions::ExtensionRegistrar::Get(browser_context_)
      ->EnableExtension(extension_id);
  AllowJavascript();
  ResolveJavascriptCallback(base::Value(callback_id), base::Value());
}

void OnboardingMessageHandler::DoInstallExtension(
    const std::string& callback_id,
    const std::string& extension_id) {
  gfx::NativeWindow window =
      web_ui()->GetWebContents()->GetTopLevelNativeWindow();

  // Pass a weak_ptr for the callback, as WebstoreInstallWithPrompt is
  // ref-counted and might outlive OnboardingMessageHandler.
  auto installer = base::MakeRefCounted<extensions::WebstoreInstallWithPrompt>(
      extension_id, profile_, window,
      base::BindOnce(&OnboardingMessageHandler::OnExtensionInstallFinished,
                     weak_ptr_factory_.GetWeakPtr(), callback_id));

  installer->BeginInstall();
}

void OnboardingMessageHandler::OnExtensionInstallFinished(
    std::string callback_id,
    bool success,
    const std::string& error,
    extensions::webstore_install::Result result) {
  AllowJavascript();
  if (success) {
    ResolveJavascriptCallback(base::Value(callback_id), base::Value());
    return;
  }

  RejectJavascriptCallback(
      base::Value(callback_id),
      base::DictValue().Set("error", error).Set("code", result));
}

void OnboardingMessageHandler::HandleGetPreferences(
    const base::ListValue& args) {
  CHECK_EQ(1U, args.size());
  const auto& callback_id = args[0].GetString();

  AllowJavascript();
  ResolveJavascriptCallback(base::Value(callback_id),
                            base::Value(GetPreferencesDict()));
}

void OnboardingMessageHandler::HandleGetProfileName(
    const base::ListValue& args) {
  CHECK_EQ(1U, args.size());
  const auto& callback_id = args[0].GetString();

  ProfileAttributesEntry* entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(profile_->GetPath());

  if (!entry) {
    return RejectJavascriptCallback(callback_id, "entry not found");
  }

  AllowJavascript();
  ResolveJavascriptCallback(base::Value(callback_id),
                            base::Value(entry->GetLocalProfileName()));
}

void OnboardingMessageHandler::HandleSetProfileName(
    const base::ListValue& args) {
  CHECK_EQ(1U, args.size());
  std::u16string new_name = base::UTF8ToUTF16(args[0].GetString());
  base::TrimWhitespace(new_name, base::TRIM_ALL, &new_name);

  if (!new_name.empty()) {
    profiles::UpdateProfileName(profile_, new_name);
  }
}

void OnboardingMessageHandler::HandleSetPreference(
    const base::ListValue& args) {
  if (args.size() == 0) {
    return;
  }

  AllowJavascript();

  const auto& callback_id = args[0].GetString();
  if (args.size() != 3) {
    return RejectJavascriptCallback(callback_id, "invalid arguments");
  }

  if (!args[1].is_string()) {
    return RejectJavascriptCallback(callback_id, "pref is not a string");
  }

  const auto& pref_name = prefs::kHeliumPrefPrefix + args[1].GetString();
  auto* pref = pref_service_->FindPreference(pref_name);
  if (!pref) {
    return RejectJavascriptCallback(callback_id, pref_name + " does not exist");
  }

  if (args[2].type() != pref->GetType()) {
    return RejectJavascriptCallback(callback_id, "invalid value type");
  }

  pref_service_->Set(pref_name, args[2].Clone());

  ResolveJavascriptCallback(callback_id, {});
}

void OnboardingMessageHandler::HandleAcceptSchema(const base::ListValue&) {
  helium::AcceptCurrentSchema(*pref_service_);
}

#if BUILDFLAG(IS_MAC)
void OnboardingMessageHandler::HandleOpenFilesAndFoldersSettings(
    const base::ListValue&) {
  base::mac::OpenSystemSettingsPane(
      base::mac::SystemSettingsPane::kPrivacySecurity_FilesAndFolders);
}
#endif
