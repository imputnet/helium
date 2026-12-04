/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/importer/brave_external_process_importer_client.h"

#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/importer/brave_in_process_importer_bridge.h"
#include "chrome/grit/generated_resources.h"
#include "content/public/browser/service_process_host.h"

namespace {
bool ShouldUseBraveImporter(user_data_importer::ImporterType type) {
  switch (type) {
    case user_data_importer::TYPE_CHROME:
    case user_data_importer::TYPE_EDGE_CHROMIUM:
    case user_data_importer::TYPE_VIVALDI:
    case user_data_importer::TYPE_OPERA:
    case user_data_importer::TYPE_YANDEX:
    case user_data_importer::TYPE_WHALE:
    case user_data_importer::TYPE_ARC:
    case user_data_importer::TYPE_DIA:
    case user_data_importer::TYPE_PERPLEXITY_COMET:
    case user_data_importer::TYPE_BRAVE:
      return true;
    default:
      return false;
  }
}
}  // namespace

template <>
inline sandbox::mojom::Sandbox
content::GetServiceSandboxType<chrome::mojom::ChromeProfileImport>() {
  return sandbox::mojom::Sandbox::kNoSandbox;
}

BraveExternalProcessImporterClient::BraveExternalProcessImporterClient(
    base::WeakPtr<ExternalProcessImporterHost> importer_host,
    const user_data_importer::SourceProfile& source_profile,
    uint16_t items,
    InProcessImporterBridge* bridge)
    : ExternalProcessImporterClient(importer_host,
                                    source_profile,
                                    items,
                                    bridge) {}

BraveExternalProcessImporterClient::
    ~BraveExternalProcessImporterClient() = default;

void BraveExternalProcessImporterClient::Start() {
  if (!ShouldUseBraveImporter(source_profile_.importer_type)) {
    ExternalProcessImporterClient::Start();
    return;
  }

  AddRef();  // balanced in Cleanup.

  auto options = content::ServiceProcessHost::Options()
                     .WithDisplayName(IDS_UTILITY_PROCESS_PROFILE_IMPORTER_NAME)
                     .Pass();
  content::ServiceProcessHost::Launch(
      brave_profile_import_.BindNewPipeAndPassReceiver(), std::move(options));

  brave_profile_import_.set_disconnect_handler(
      base::BindOnce(&ExternalProcessImporterClient::OnProcessCrashed, this));

  base::flat_map<uint32_t, std::string> localized_strings;
  brave_profile_import_->StartImport(
      source_profile_, items_, localized_strings,
      receiver_.BindNewPipeAndPassRemote());
}

void BraveExternalProcessImporterClient::Cancel() {
  if (!ShouldUseBraveImporter(source_profile_.importer_type)) {
    ExternalProcessImporterClient::Cancel();
    return;
  }

  if (cancelled_)
    return;

  cancelled_ = true;
  brave_profile_import_->CancelImport();
  CloseMojoHandles();
  Release();
}

void BraveExternalProcessImporterClient::CloseMojoHandles() {
  if (!ShouldUseBraveImporter(source_profile_.importer_type)) {
    ExternalProcessImporterClient::CloseMojoHandles();
    return;
  }

  brave_profile_import_.reset();
  receiver_.reset();
}

void BraveExternalProcessImporterClient::OnImportItemFinished(
    user_data_importer::ImportItem import_item) {
  if (!ShouldUseBraveImporter(source_profile_.importer_type)) {
    ExternalProcessImporterClient::OnImportItemFinished(import_item);
    return;
  }

  if (cancelled_)
    return;

  bridge_->NotifyItemEnded(import_item);
  brave_profile_import_->ReportImportItemFinished(import_item);
}
