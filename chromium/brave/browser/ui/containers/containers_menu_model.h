// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_CONTAINERS_CONTAINERS_MENU_MODEL_H_
#define BRAVE_BROWSER_UI_CONTAINERS_CONTAINERS_MENU_MODEL_H_

#include <string>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/memory/raw_ref.h"
#include "brave/browser/ui/containers/container_model.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "ui/menus/simple_menu_model.h"

class BrowserWindowInterface;

namespace containers {

namespace test {
class ContainersMenuModelTestApi;
}  // namespace test

class ContainersService;

// A menu model that represents a list of Containers. This menu can be used in
// various UI components, such as renderer context menus, tab context menus,
// etc. Not only containers, but also a command to open the settings page for
// containers is included in the menu model.
class ContainersMenuModel : public ui::SimpleMenuModel,
                            public ui::SimpleMenuModel::Delegate {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    virtual void OnContainerSelected(const mojom::ContainerPtr& container) = 0;
    virtual void OnNoContainerSelected() = 0;
    virtual void OnNewTemporaryContainerSelected() = 0;
    virtual base::flat_set<std::string> GetCurrentContainerIds() = 0;
    // Whether "No container" is checked, which by default it is when no
    // container is.
    virtual bool IsNoContainerChecked();
    virtual BrowserWindowInterface* GetBrowserToOpenSettings() = 0;
    virtual float GetScaleFactor() = 0;
  };

  ContainersMenuModel(Delegate& delegate, const ContainersService& service);
  ~ContainersMenuModel() override;

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;
  bool IsCommandIdChecked(int command_id) const override;
  bool IsCommandIdEnabled(int command_id) const override;

 private:
  friend class test::ContainersMenuModelTestApi;

  ContainersMenuModel(Delegate& delegate, std::vector<ContainerModel> items);

  void BuildMenuItems();
  void OpenContainerSettingsPage();
  void ContainerSelected(int command_id);

  int CommandIdToItemIndex(int command_id) const;
  int ItemIndexToCommandId(int item_index) const;

  base::raw_ref<Delegate> delegate_;
  base::flat_set<std::string> current_container_ids_;
  std::vector<ContainerModel> items_;
};

}  // namespace containers

#endif  // BRAVE_BROWSER_UI_CONTAINERS_CONTAINERS_MENU_MODEL_H_
