/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_IMPORTER_BRAVE_EXTERNAL_PROCESS_IMPORTER_CLIENT_H_
#define BRAVE_BROWSER_IMPORTER_BRAVE_EXTERNAL_PROCESS_IMPORTER_CLIENT_H_

#include <string>

#include "base/memory/weak_ptr.h"
#include "chrome/common/importer/chrome_profile_import.mojom.h"
#include "chrome/browser/importer/external_process_importer_client.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

class BraveExternalProcessImporterClient
    : public ExternalProcessImporterClient {
 public:
  BraveExternalProcessImporterClient(
      base::WeakPtr<ExternalProcessImporterHost> importer_host,
      const user_data_importer::SourceProfile& source_profile,
      uint16_t items,
      InProcessImporterBridge* bridge);

  BraveExternalProcessImporterClient(
      const BraveExternalProcessImporterClient&) = delete;
  BraveExternalProcessImporterClient& operator=(
      const BraveExternalProcessImporterClient&) = delete;

  // ExternalProcessImportClient overrides:
  void Start() override;
  void Cancel() override;
  void CloseMojoHandles() override;
  void OnImportItemFinished(
      user_data_importer::ImportItem import_item) override;

 protected:
  ~BraveExternalProcessImporterClient() override;

 private:
  // Used to start and stop the actual brave importer running in a different
  // process.
  mojo::Remote<chrome::mojom::ChromeProfileImport> brave_profile_import_;
};

#endif  // BRAVE_BROWSER_IMPORTER_BRAVE_EXTERNAL_PROCESS_IMPORTER_CLIENT_H_
