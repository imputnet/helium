/* Copyright 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "chrome/utility/importer/brave_external_process_importer_bridge.h"

#include <utility>

BraveExternalProcessImporterBridge::BraveExternalProcessImporterBridge(
    const base::flat_map<uint32_t, std::string>& localized_strings,
    mojo::SharedRemote<chrome::mojom::ProfileImportObserver> observer)
    : ExternalProcessImporterBridge(std::move(localized_strings),
                                         std::move(observer)) {}

BraveExternalProcessImporterBridge::
    ~BraveExternalProcessImporterBridge() = default;
