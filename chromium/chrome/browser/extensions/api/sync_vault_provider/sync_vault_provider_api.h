// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_EXTENSIONS_API_SYNC_VAULT_PROVIDER_SYNC_VAULT_PROVIDER_API_H_
#define CHROME_BROWSER_EXTENSIONS_API_SYNC_VAULT_PROVIDER_SYNC_VAULT_PROVIDER_API_H_

#include "extensions/browser/extension_function.h"

namespace extensions {

class SyncVaultProviderRespondFunction : public ExtensionFunction {
 private:
  ~SyncVaultProviderRespondFunction() override;
  ResponseAction Run() override;

  DECLARE_EXTENSION_FUNCTION("syncVaultProvider.respond",
                             SYNCVAULTPROVIDER_RESPOND)
};

class SyncVaultProviderNotifyVaultChangedFunction : public ExtensionFunction {
 private:
  ~SyncVaultProviderNotifyVaultChangedFunction() override;
  ResponseAction Run() override;

  DECLARE_EXTENSION_FUNCTION("syncVaultProvider.notifyVaultChanged",
                             SYNCVAULTPROVIDER_NOTIFYVAULTCHANGED)
};

class SyncVaultProviderNotifyProviderStateChangedFunction
    : public ExtensionFunction {
 private:
  ~SyncVaultProviderNotifyProviderStateChangedFunction() override;
  ResponseAction Run() override;

  DECLARE_EXTENSION_FUNCTION("syncVaultProvider.notifyProviderStateChanged",
                             SYNCVAULTPROVIDER_NOTIFYPROVIDERSTATECHANGED)
};

}  // namespace extensions

#endif  // CHROME_BROWSER_EXTENSIONS_API_SYNC_VAULT_PROVIDER_SYNC_VAULT_PROVIDER_API_H_
