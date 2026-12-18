// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/containers/container_color.h"

#include <algorithm>
#include <iterator>

#include "brave/components/containers/core/browser/default_containers_list.h"

namespace containers {

static_assert(kContainerBackgroundColors.size() ==
              static_cast<size_t>(tab_groups::TabGroupColorId::kNumEntries));

tab_groups::TabGroupColorId GetContainerColorId(SkColor background_color) {
  const auto it =
      std::ranges::find(kContainerBackgroundColors, background_color);
  if (it == kContainerBackgroundColors.end()) {
    return tab_groups::TabGroupColorId::kGrey;
  }

  return static_cast<tab_groups::TabGroupColorId>(
      std::distance(kContainerBackgroundColors.begin(), it));
}

}  // namespace containers
