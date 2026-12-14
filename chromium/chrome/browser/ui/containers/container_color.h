// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_CONTAINERS_CONTAINER_COLOR_H_
#define CHROME_BROWSER_UI_CONTAINERS_CONTAINER_COLOR_H_

#include "components/tab_groups/tab_group_color.h"
#include "third_party/skia/include/core/SkColor.h"

namespace containers {

// Returns the tab group color that shows a container whose stored color is
// `background_color`, so that containers follow the theme like tab groups do.
tab_groups::TabGroupColorId GetContainerColorId(SkColor background_color);

}  // namespace containers

#endif  // CHROME_BROWSER_UI_CONTAINERS_CONTAINER_COLOR_H_
