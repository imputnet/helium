// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/containers/core/browser/default_containers_list.h"

#include "components/strings/grit/components_strings.h"
#include "ui/base/l10n/l10n_util.h"

namespace containers {

std::vector<mojom::ContainerPtr> CreateDefaultContainersList() {
  std::vector<mojom::ContainerPtr> default_containers;

  default_containers.push_back(mojom::Container::New(
      kDefaultContainerIds[0],
      l10n_util::GetStringUTF8(IDS_CONTAINERS_DEFAULT_PERSONAL_NAME),
      mojom::Icon::kPersonal,
      kContainerBackgroundColors[1]));
  default_containers.push_back(mojom::Container::New(
      kDefaultContainerIds[1],
      l10n_util::GetStringUTF8(IDS_CONTAINERS_DEFAULT_WORK_NAME),
      mojom::Icon::kWork,
      kContainerBackgroundColors[2]));
  default_containers.push_back(mojom::Container::New(
      kDefaultContainerIds[2],
      l10n_util::GetStringUTF8(IDS_CONTAINERS_DEFAULT_SOCIAL_NAME),
      mojom::Icon::kSocial,
      kContainerBackgroundColors[6]));
  default_containers.push_back(mojom::Container::New(
      kDefaultContainerIds[3],
      l10n_util::GetStringUTF8(IDS_CONTAINERS_DEFAULT_SCHOOL_NAME),
      mojom::Icon::kSchool,
      kContainerBackgroundColors[4]));

  DCHECK_EQ(default_containers.size(), kDefaultContainerIds.size());

  return default_containers;
}

}  // namespace containers
