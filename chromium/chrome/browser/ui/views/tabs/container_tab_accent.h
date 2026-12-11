// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_CONTAINER_TAB_ACCENT_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_CONTAINER_TAB_ACCENT_H_

#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/scoped_observation.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/browser/containers_service_observer.h"
#include "components/tab_groups/tab_group_color.h"

class TabStyleViews;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

namespace tabs {
class TabInterface;
}  // namespace tabs

// Outlines a tab in a container with the container's color, and names the
// container for its hover card and tooltip.
class ContainerTabAccent : public containers::ContainersServiceObserver {
 public:
  // |on_changed| runs when the tab's container, or its name or color, changes.
  explicit ContainerTabAccent(base::RepeatingClosure on_changed);
  ContainerTabAccent(const ContainerTabAccent&) = delete;
  ContainerTabAccent& operator=(const ContainerTabAccent&) = delete;
  ~ContainerTabAccent() override;

  void Update(tabs::TabInterface* tab);

  // Stops following edits to the containers and keeps the current accent.
  void StopObserving();

  void Paint(gfx::Canvas* canvas,
             const views::View& tab,
             const TabStyleViews& tab_style,
             bool is_active) const;

  // Empty if the tab isn't in a container.
  const std::u16string& container_name() const { return name_; }

  bool HasOutline() const { return color_.has_value(); }

 private:
  void ReadContainer();

  // containers::ContainersServiceObserver:
  void OnContainersListChanged() override;

  const base::RepeatingClosure on_changed_;
  std::string container_id_;
  std::u16string name_;
  std::optional<tab_groups::TabGroupColorId> color_;
  base::ScopedObservation<containers::ContainersService,
                          containers::ContainersServiceObserver>
      service_observation_{this};
};

// Adds the container of `tab`, if any, to its accessible `label`.
std::u16string AddContainerToAccessibleTabLabel(const tabs::TabInterface* tab,
                                                const std::u16string& label);

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_CONTAINER_TAB_ACCENT_H_
