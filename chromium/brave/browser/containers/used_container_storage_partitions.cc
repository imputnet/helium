// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/containers/used_container_storage_partitions.h"

#include <string>

#include "base/containers/to_vector.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/browser/pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/storage_partition_config.h"

namespace containers {

std::vector<content::StoragePartitionConfig>
GetUsedContainerStoragePartitionConfigs(Profile* profile) {
  if (!profile) {
    return {};
  }

  std::vector<std::string> ids;
  if (ContainersService* service =
          ContainersServiceFactory::GetForProfile(profile)) {
    ids = service->GetUsedContainerIds();
  } else {
    for (const auto item :
         profile->GetPrefs()->GetDict(prefs::kLocallyUsedContainers)) {
      ids.push_back(item.first);
    }
  }

  return base::ToVector(ids,
                        [&](const std::string& id) {
                          return content::StoragePartitionConfig::Create(
                              profile, kContainersStoragePartitionDomain, id,
                              profile->IsOffTheRecord());
                        });
}

}  // namespace containers
