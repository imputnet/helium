// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/containers/core/browser/temporary_container.h"

#include <array>
#include <optional>
#include <string>

#include "base/check.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "brave/components/containers/core/mojom/containers.mojom-shared.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "brave/components/containers/core/browser/default_containers_list.h"
#include "components/strings/grit/components_strings.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/l10n/l10n_util.h"

namespace containers {
namespace {

// Generates a temporary container name with a short random tag, so that
// several temporary containers can be told apart in menus.
std::string GenerateTemporaryContainerName() {
  return l10n_util::GetStringFUTF8(
      IDS_CONTAINERS_TEMPORARY_NAME,
      base::ASCIIToUTF16(base::ToUpperASCII(
          base::Uuid::GenerateRandomV4().AsLowercaseString().substr(0, 4))));
}

// Picks a random container icon from the available icons.
mojom::Icon PickTemporaryContainerIcon() {
  static constexpr auto kIconIds = std::to_array({
      mojom::Icon::kPersonal,
      mojom::Icon::kWork,
      mojom::Icon::kShopping,
      mojom::Icon::kSocial,
      mojom::Icon::kEvents,
      mojom::Icon::kBanking,
      mojom::Icon::kStar,
      mojom::Icon::kTravel,
      mojom::Icon::kSchool,
      mojom::Icon::kPrivate,
      mojom::Icon::kMessaging,
  });
  return base::RandomChoice(kIconIds);
}

// Picks a random container background color from the available colors.
SkColor PickTemporaryContainerBackground() {
  return base::RandomChoice(kContainerBackgroundColors);
}

}  // namespace

bool IsTemporaryContainerId(std::string_view container_id) {
  // Temporary container ids are prefixed with "t-" and should have the actual
  // id after the prefix.
  return container_id.size() > kTemporaryContainerIdPrefix.size() &&
         container_id.starts_with(kTemporaryContainerIdPrefix);
}

mojom::ContainerPtr CreateTemporaryContainer(
    std::optional<std::string_view> name) {
  return mojom::Container::New(
      base::StrCat({kTemporaryContainerIdPrefix,
                    base::Uuid::GenerateRandomV4().AsLowercaseString()}),
      name ? std::string(*name) : GenerateTemporaryContainerName(),
      PickTemporaryContainerIcon(), PickTemporaryContainerBackground());
}

}  // namespace containers
