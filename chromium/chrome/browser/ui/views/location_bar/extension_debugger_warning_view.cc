// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/location_bar/extension_debugger_warning_view.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/numerics/safe_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/extensions/api/debugger/extension_debugger_warning_status.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/grit/generated_resources.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/layout_provider.h"
#include "ui/views/style/typography.h"
#include "ui/views/widget/widget.h"

namespace extensions {

namespace {

void StopExtensionNow(base::WeakPtr<Profile> profile,
                      ExtensionId extension_id) {
  if (profile) {
    ExtensionDebuggerWarningStatus::Get(*profile).StopExtension(extension_id);
  }
}

void StopExtension(base::WeakPtr<Profile> profile,
                   ExtensionId extension_id) {
  // Detaching can synchronously close the bubble through its status observer.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&StopExtensionNow, std::move(profile),
                                std::move(extension_id)));
}

std::unique_ptr<views::View> CreateExtensionRow(
    base::WeakPtr<Profile> profile,
    const ExtensionDebuggerWarningStatus::ExtensionInfo& extension) {
  auto row = std::make_unique<views::BoxLayoutView>();
  row->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  row->SetBetweenChildSpacing(
      ChromeLayoutProvider::Get()->GetDistanceMetric(
          views::DISTANCE_RELATED_CONTROL_HORIZONTAL));

  auto label = std::make_unique<views::Label>(
      extension.extension_name, views::style::CONTEXT_LABEL,
      views::style::STYLE_PRIMARY);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetAllowCharacterBreak(true);
  label->SetElideBehavior(gfx::NO_ELIDE);
  label->SetMultiLine(true);
  views::Label* label_ptr = row->AddChildView(std::move(label));
  row->SetFlexForView(label_ptr, 1);

  const std::u16string accessible_name = l10n_util::GetStringFUTF16(
      IDS_EXTENSION_DEBUGGER_STOP, extension.extension_name);
  auto button = std::make_unique<views::MdTextButton>(
      base::BindRepeating(&StopExtension, std::move(profile),
                          extension.extension_id),
      l10n_util::GetStringUTF16(IDS_EXTENSION_DEBUGGER_STOP_BUTTON));
  button->SetTooltipText(accessible_name);
  button->GetViewAccessibility().SetName(accessible_name);
  row->AddChildView(std::move(button));
  return row;
}

void RebuildExtensionRows(
    Profile& profile,
    const std::vector<ExtensionDebuggerWarningStatus::ExtensionInfo>&
        extension_infos,
    views::BoxLayoutView& extension_list) {
  extension_list.RemoveAllChildViews();
  base::WeakPtr<Profile> profile_weak = profile.GetWeakPtr();
  for (const auto& extension : extension_infos) {
    extension_list.AddChildView(CreateExtensionRow(profile_weak, extension));
  }
}

std::unique_ptr<views::BoxLayoutView> CreateExtensionList(
    Profile& profile,
    const std::vector<ExtensionDebuggerWarningStatus::ExtensionInfo>&
        extension_infos) {
  auto extension_list = std::make_unique<views::BoxLayoutView>();
  extension_list->SetOrientation(views::BoxLayout::Orientation::kVertical);
  extension_list->SetCrossAxisAlignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  extension_list->SetBetweenChildSpacing(
      ChromeLayoutProvider::Get()->GetDistanceMetric(
          views::DISTANCE_CONTROL_LIST_VERTICAL));
  RebuildExtensionRows(profile, extension_infos, *extension_list);
  return extension_list;
}

std::unique_ptr<views::BubbleDialogModelHost>
CreateExtensionDebuggerWarningBubble(
    views::View* anchor_view,
    int extension_count,
    std::unique_ptr<views::BoxLayoutView> extension_list) {
  auto dialog_model =
      ui::DialogModel::Builder()
          .SetInternalName("ExtensionDebuggerWarningBubble")
          .SetTitle(l10n_util::GetStringUTF16(IDS_EXTENSION_DEBUGGER_ACTIVE))
          .SetIsAlertDialog()
          .OverrideShowCloseButton(true)
          .AddParagraph(
              ui::DialogModelLabel(l10n_util::GetPluralStringFUTF16(
                  IDS_EXTENSION_DEBUGGER_BUBBLE_MESSAGE, extension_count))
                  .set_allow_character_break())
          .AddCustomField(
              std::make_unique<views::BubbleDialogModelHost::CustomView>(
                  std::move(extension_list),
                  views::BubbleDialogModelHost::FieldType::kControl))
          .Build();

  auto bubble = std::make_unique<views::BubbleDialogModelHost>(
      std::move(dialog_model), anchor_view, views::BubbleBorder::TOP_LEFT);
  bubble->set_fixed_width(views::LayoutProvider::Get()->GetDistanceMetric(
      views::DISTANCE_BUBBLE_PREFERRED_WIDTH));
  return bubble;
}

}  // namespace

ExtensionDebuggerWarningView::ExtensionDebuggerWarningView(
    Profile& profile,
    IconLabelBubbleView::Delegate* parent_delegate,
    const gfx::FontList& font_list)
    : IconLabelBubbleView(font_list, parent_delegate), profile_(profile) {
  SetUpForInOutAnimation();
  label()->SetTextContext(views::style::CONTEXT_BUTTON_MD);
  label()->SetTextStyle(views::style::STYLE_BODY_4_EMPHASIS);
  SetBackgroundVisibility(BackgroundVisibility::kAlways);
  SetCustomBackgroundColorId(
      kColorOmniboxChipInUseActivityIndicatorBackground);
  SetCustomForegroundColorId(
      kColorOmniboxChipInUseActivityIndicatorForeground);
  SetImageModel(ui::ImageModel::FromVectorIcon(
      kBugIcon, kColorOmniboxChipInUseActivityIndicatorForeground,
      GetLayoutConstant(LayoutConstant::kLocationBarLeadingIconSize)));
  UpdateBorder();
  SetTooltipText(
      l10n_util::GetStringUTF16(IDS_EXTENSION_DEBUGGER_ACTIVE));
  GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kDialog);
  SetVisible(false);

  status_changed_subscription_ =
      ExtensionDebuggerWarningStatus::Get(profile_.get())
          .AddStatusChangedCallback(base::BindRepeating(
              &ExtensionDebuggerWarningView::OnStatusChanged,
              weak_factory_.GetWeakPtr()));
  OnStatusChanged();
}

ExtensionDebuggerWarningView::~ExtensionDebuggerWarningView() = default;

bool ExtensionDebuggerWarningView::ShouldShowSeparator() const {
  return false;
}

bool ExtensionDebuggerWarningView::ShowBubble(const ui::Event&) {
  if (bubble_) {
    return true;
  }

  const auto extension_infos =
      ExtensionDebuggerWarningStatus::Get(profile_.get()).GetExtensions();
  if (extension_infos.empty()) {
    return false;
  }

  auto extension_list = CreateExtensionList(profile_.get(), extension_infos);
  extension_list_ = extension_list.get();

  auto bubble = CreateExtensionDebuggerWarningBubble(
      this, base::checked_cast<int>(extension_infos.size()),
      std::move(extension_list));
  bubble_ = bubble.get();
  bubble_->RegisterWindowClosingCallback(base::BindOnce(
      &ExtensionDebuggerWarningView::OnBubbleClosing,
      weak_factory_.GetWeakPtr()));
  views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(bubble),
      views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET)
      ->Show();
  return true;
}

bool ExtensionDebuggerWarningView::IsBubbleShowing() const {
  return bubble_ != nullptr;
}

void ExtensionDebuggerWarningView::UpdateBorder() {
  SetBorder(views::CreateEmptyBorder(
      GetLayoutInsets(LOCATION_BAR_PAGE_INFO_ICON_PADDING)));
}

void ExtensionDebuggerWarningView::OnStatusChanged() {
  const auto extension_infos =
      ExtensionDebuggerWarningStatus::Get(profile_.get()).GetExtensions();
  const bool should_show = !extension_infos.empty();

  if (bubble_) {
    if (should_show) {
      RebuildExtensionRows(profile_.get(), extension_infos, *extension_list_);
    } else {
      bubble_->Close();
    }
  }
  if (GetVisible() == should_show) {
    return;
  }

  if (should_show) {
    SetVisible(true);
    ResetSlideAnimation(false);
    AnimateIn(IDS_EXTENSION_DEBUGGER_ACTIVE);
  } else {
    ResetSlideAnimation(false);
    SetVisible(false);
  }
  PreferredSizeChanged();
}

void ExtensionDebuggerWarningView::OnBubbleClosing() {
  bubble_ = nullptr;
  extension_list_ = nullptr;
}

BEGIN_METADATA(ExtensionDebuggerWarningView)
END_METADATA

}  // namespace extensions
