// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/extensions/api/sync_vault_provider/sync_vault_provider_api.h"

#include <optional>
#include <utility>

#include "chrome/browser/extensions/api/sync_vault_provider/sync_vault_provider_service.h"
#include "chrome/common/extensions/api/sync_vault_provider.h"

namespace extensions {

namespace provider_api = api::sync_vault_provider;

SyncVaultProviderRespondFunction::~SyncVaultProviderRespondFunction() = default;

ExtensionFunction::ResponseAction SyncVaultProviderRespondFunction::Run() {
  auto params = provider_api::Respond::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  SyncVaultProviderService* service =
      SyncVaultProviderServiceFactory::GetForBrowserContext(browser_context());
  if (!service) {
    return RespondNow(
        Error("Sync vault providers are unavailable in this profile."));
  }
  std::optional<std::string> error =
      service->Respond(extension_id(), std::move(params->response));
  return error ? RespondNow(Error(std::move(*error)))
               : RespondNow(NoArguments());
}

SyncVaultProviderNotifyVaultChangedFunction::
    ~SyncVaultProviderNotifyVaultChangedFunction() = default;

ExtensionFunction::ResponseAction
SyncVaultProviderNotifyVaultChangedFunction::Run() {
  auto params = provider_api::NotifyVaultChanged::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  SyncVaultProviderService* service =
      SyncVaultProviderServiceFactory::GetForBrowserContext(browser_context());
  if (!service) {
    return RespondNow(
        Error("Sync vault providers are unavailable in this profile."));
  }
  std::optional<std::string> error =
      service->NotifyVaultChanged(extension_id(), params->change.vault_uuid);
  return error ? RespondNow(Error(std::move(*error)))
               : RespondNow(NoArguments());
}

SyncVaultProviderNotifyProviderStateChangedFunction::
    ~SyncVaultProviderNotifyProviderStateChangedFunction() = default;

ExtensionFunction::ResponseAction
SyncVaultProviderNotifyProviderStateChangedFunction::Run() {
  auto params =
      provider_api::NotifyProviderStateChanged::Params::Create(args());
  EXTENSION_FUNCTION_VALIDATE(params);
  SyncVaultProviderService* service =
      SyncVaultProviderServiceFactory::GetForBrowserContext(browser_context());
  if (!service) {
    return RespondNow(
        Error("Sync vault providers are unavailable in this profile."));
  }
  std::optional<std::string> error =
      service->NotifyProviderStateChanged(extension_id(), params->change.state);
  return error ? RespondNow(Error(std::move(*error)))
               : RespondNow(NoArguments());
}

}  // namespace extensions
