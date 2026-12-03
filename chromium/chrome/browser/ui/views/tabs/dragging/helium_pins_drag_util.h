// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_DRAGGING_HELIUM_PINS_DRAG_UTIL_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_DRAGGING_HELIUM_PINS_DRAG_UTIL_H_

#include <vector>

class TabStripModel;
struct TabDragData;

namespace helium_pins {

// Pins or unpins the dragged tabs in `model`.
void SetDraggedTabsPinned(TabStripModel& model,
                          const std::vector<TabDragData>& tab_drag_data,
                          bool pinned);

// Gives the dragged tabs in `model` back the pinned state they had when the
// drag started, since tabs can be pinned or unpinned while they are dragged.
void RestoreDraggedTabsPinned(TabStripModel& model,
                              const std::vector<TabDragData>& tab_drag_data);

}  // namespace helium_pins

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_DRAGGING_HELIUM_PINS_DRAG_UTIL_H_
