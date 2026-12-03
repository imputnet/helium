/* Copyright 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_UTILITY_IMPORTER_BRAVE_EXTERNAL_PROCESS_IMPORTER_BRIDGE_H_
#define BRAVE_UTILITY_IMPORTER_BRAVE_EXTERNAL_PROCESS_IMPORTER_BRIDGE_H_

#include <string>

#include "chrome/common/importer/chrome_profile_import.mojom.h"
#include "chrome/utility/importer/external_process_importer_bridge.h"

class BraveExternalProcessImporterBridge : public ExternalProcessImporterBridge {
 public:
  BraveExternalProcessImporterBridge(
      const base::flat_map<uint32_t, std::string>& localized_strings,
      mojo::SharedRemote<chrome::mojom::ProfileImportObserver> observer);

  BraveExternalProcessImporterBridge(
      const BraveExternalProcessImporterBridge&) = delete;
  BraveExternalProcessImporterBridge& operator=(
      const BraveExternalProcessImporterBridge&) = delete;

 private:
  ~BraveExternalProcessImporterBridge() override;
};

#endif  // BRAVE_UTILITY_IMPORTER_BRAVE_EXTERNAL_PROCESS_IMPORTER_BRIDGE_H_
