// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "content/public/browser/browsing_data_remover_delegate.h"

#include "content/public/browser/storage_partition_config.h"

namespace content {

std::vector<StoragePartitionConfig>
BrowsingDataRemoverDelegate::GetAdditionalStoragePartitionConfigs() {
  return {};
}

}  // namespace content
