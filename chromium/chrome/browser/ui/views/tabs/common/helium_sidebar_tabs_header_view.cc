// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/common/helium_sidebar_tabs_header_view.h"

#include <algorithm>
#include <memory>
#include <string>

#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/actions/chrome_action_id.h"
#include "chrome/browser/ui/browser_actions.h"
#include "chrome/browser/ui/browser_element_identifiers.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/toolbar/pinned_toolbar/pinned_toolbar_actions_model.h"
#include "chrome/browser/ui/ui_features.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button_menu_model.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/grit/generated_resources.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/actions/actions.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/style/typography.h"
#include "ui/views/view_class_properties.h"

namespace {

constexpr int kTabSearchButtonSize = 24;
constexpr int kTabSearchIconSize = 16;

actions::ActionItem* FindTabSearchActionItem(
    BrowserWindowInterface* browser_window) {
  if (!browser_window) {
    return nullptr;
  }
  auto* const browser_actions = BrowserActions::From(browser_window);
  if (!browser_actions) {
    return nullptr;
  }
  return actions::ActionManager::Get().FindAction(
      kActionTabSearch, browser_actions->root_action_item());
}

class SidebarTabSearchButton final : public ToolbarButton {
  METADATA_HEADER(SidebarTabSearchButton, ToolbarButton)

 public:
  explicit SidebarTabSearchButton(BrowserWindowInterface* browser_window)
      : ToolbarButton(
            PressedCallback(),
            FindTabSearchActionItem(browser_window)
                ? std::make_unique<PinnedActionToolbarButtonMenuModel>(
                      browser_window, kActionTabSearch)
                : nullptr,
            nullptr,
            /*trigger_menu_on_long_press=*/false) {
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
    SetFlipCanvasOnPaintForRTLUI(false);
    SetProperty(views::kElementIdentifierKey, kTabSearchButtonElementId);
    SetLayoutInsets(
        gfx::Insets((kTabSearchButtonSize - kTabSearchIconSize) / 2));
    if (auto* focus_ring = views::FocusRing::Get(this)) {
      focus_ring->SetHaloInset(0.0f);
    }

    actions::ActionItem* const action_item =
        FindTabSearchActionItem(browser_window);
    if (action_item && action_item->GetImage().IsVectorIcon() &&
        action_item->GetImage().GetVectorIcon().vector_icon()) {
      SetVectorIcon(*action_item->GetImage().GetVectorIcon().vector_icon());
    } else {
      SetVectorIcon(features::IsRoundedIconsEnabled()
                        ? kManageSearchIcon
                        : kTabSearchTabStripOldIcon);
    }

    std::u16string tooltip;
    if (action_item) {
      tooltip = std::u16string(action_item->GetTooltipText());
      if (tooltip.empty()) {
        tooltip = std::u16string(action_item->GetText());
      }
    }
    if (tooltip.empty()) {
      tooltip = l10n_util::GetStringUTF16(IDS_TAB_SEARCH_MENU);
    }
    SetTooltipText(tooltip);

    std::u16string accessible_name =
        action_item ? std::u16string(action_item->GetAccessibleName())
                    : std::u16string();
    GetViewAccessibility().SetName(accessible_name.empty() ? tooltip
                                                           : accessible_name);
  }

  SidebarTabSearchButton(const SidebarTabSearchButton&) = delete;
  SidebarTabSearchButton& operator=(const SidebarTabSearchButton&) = delete;
  ~SidebarTabSearchButton() override = default;

  // ToolbarButton:
  int GetIconSize() const override { return kTabSearchIconSize; }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kTabSearchButtonSize, kTabSearchButtonSize);
  }
};

BEGIN_METADATA(SidebarTabSearchButton)
END_METADATA

}  // namespace

HeliumSidebarTabsHeaderView::HeliumSidebarTabsHeaderView(
    BrowserWindowInterface* browser_window) {
  auto* const layout = SetLayoutManager(std::make_unique<views::FlexLayout>());
  layout->SetOrientation(views::LayoutOrientation::kHorizontal)
      .SetCrossAxisAlignment(views::LayoutAlignment::kCenter)
      .SetCollapseMargins(true);

  label_ = AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_HELIUM_SIDEBAR_TABS_HEADING),
      views::style::CONTEXT_LABEL, views::style::STYLE_BODY_5_MEDIUM));
  label_->SetEnabledColor(kColorToolbarButtonIconInactive);
  label_->SetHorizontalAlignment(gfx::ALIGN_TO_HEAD);
  label_->SetElideBehavior(gfx::ELIDE_TAIL);
  label_->SetAutoColorReadabilityEnabled(false);
  label_->SetBackgroundColor(SK_ColorTRANSPARENT);
  label_->SetSkipSubpixelRenderingOpacityCheck(true);
  label_->SetSubpixelRenderingEnabled(false);
  label_->SetCanProcessEventsWithinSubtree(false);
  label_->SetFocusBehavior(FocusBehavior::NEVER);
  label_->GetViewAccessibility().SetRole(ax::mojom::Role::kHeading);
  label_->SetProperty(
      views::kMarginsKey,
      gfx::Insets::TLBR(0,
                        GetLayoutConstant(LayoutConstant::kTabHorizontalPadding),
                        0, GetLayoutConstant(LayoutConstant::kHeliumBasePadding)));
  label_->SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                               views::MaximumFlexSizeRule::kUnbounded));

  tab_search_button_ =
      AddChildView(std::make_unique<SidebarTabSearchButton>(browser_window));

  bool show_tab_search = false;
  if (browser_window && browser_window->GetProfile()) {
    if (auto* const model =
            PinnedToolbarActionsModel::Get(browser_window->GetProfile())) {
      show_tab_search = model->Contains(kActionTabSearch);
    }
  }
  tab_search_button_->SetVisible(show_tab_search);
}

HeliumSidebarTabsHeaderView::~HeliumSidebarTabsHeaderView() = default;

void HeliumSidebarTabsHeaderView::SetTabSearchButtonVisible(bool visible) {
  if (!tab_search_button_ || tab_search_button_->GetVisible() == visible) {
    return;
  }
  tab_search_button_->SetVisible(visible);
}

bool HeliumSidebarTabsHeaderView::IsPositionInWindowCaption(
    const gfx::Point& point) const {
  if (tab_search_button_ && tab_search_button_->GetVisible()) {
    gfx::Point point_in_button = point;
    views::View::ConvertPointToTarget(this, tab_search_button_,
                                      &point_in_button);
    if (tab_search_button_->HitTestPoint(point_in_button)) {
      return false;
    }
  }
  return true;
}

gfx::Size HeliumSidebarTabsHeaderView::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  gfx::Size size = View::CalculatePreferredSize(available_size);
  size.set_height(GetFixedHeight());
  return size;
}

int HeliumSidebarTabsHeaderView::GetFixedHeight() const {
  return std::max(label_->GetLineHeight(), kTabSearchButtonSize);
}

BEGIN_METADATA(HeliumSidebarTabsHeaderView)
END_METADATA
