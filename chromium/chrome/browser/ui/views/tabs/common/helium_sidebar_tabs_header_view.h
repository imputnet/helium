// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_COMMON_HELIUM_SIDEBAR_TABS_HEADER_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_COMMON_HELIUM_SIDEBAR_TABS_HEADER_VIEW_H_

#include "base/memory/raw_ptr.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

class BrowserWindowInterface;
class ToolbarButton;

namespace views {
class Label;
}  // namespace views

// Section heading ("Tabs") displayed between pinned and regular tabs when the
// toolbar is hosted in the vertical sidebar, with an optional trailing Tab
// Search button slot.
class HeliumSidebarTabsHeaderView final : public views::View {
  METADATA_HEADER(HeliumSidebarTabsHeaderView, views::View)

 public:
  explicit HeliumSidebarTabsHeaderView(BrowserWindowInterface* browser_window);
  HeliumSidebarTabsHeaderView(const HeliumSidebarTabsHeaderView&) = delete;
  HeliumSidebarTabsHeaderView& operator=(const HeliumSidebarTabsHeaderView&) =
      delete;
  ~HeliumSidebarTabsHeaderView() override;

  views::Label* label() const { return label_; }
  ToolbarButton* tab_search_button() const { return tab_search_button_; }

  void SetTabSearchButtonVisible(bool visible);
  bool IsPositionInWindowCaption(const gfx::Point& point) const;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;

 private:
  int GetFixedHeight() const;

  raw_ptr<views::Label> label_ = nullptr;
  raw_ptr<ToolbarButton> tab_search_button_ = nullptr;
};

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_COMMON_HELIUM_SIDEBAR_TABS_HEADER_VIEW_H_
