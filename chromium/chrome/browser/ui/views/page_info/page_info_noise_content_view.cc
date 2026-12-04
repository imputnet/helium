// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/page_info/page_info_noise_content_view.h"

#include <memory>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "chrome/browser/helium_noise/helium_noise_settings.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/page_info/chrome_page_info_ui_delegate.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/controls/rich_controls_container_view.h"
#include "chrome/browser/ui/views/controls/rich_hover_button.h"
#include "chrome/browser/ui/views/page_info/page_info_view_factory.h"
#include "components/page_info/page_info.h"
#include "components/strings/grit/components_strings.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/styled_label.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/style/typography.h"

PageInfoNoiseContentView::PageInfoNoiseContentView(
    PageInfo* presenter,
    ChromePageInfoUiDelegate* ui_delegate)
    : presenter_(presenter), ui_delegate_(ui_delegate),
      web_contents_(ui_delegate_->GetWebContents()->GetWeakPtr()) {

  ChromeLayoutProvider* layout_provider = ChromeLayoutProvider::Get();
  SetOrientation(views::LayoutOrientation::kVertical);
  SetProperty(
      views::kMarginsKey,
      gfx::Insets::TLBR(
          0, 0,
          layout_provider->GetDistanceMetric(
              DISTANCE_CONTENT_LIST_VERTICAL_MULTI),
          0));

  const helium_noise::HeliumNoiseState noise_state =
      helium_noise::GetHeliumNoiseState(web_contents_->GetBrowserContext(),
                                        presenter_->site_url());

  const auto button_insets = layout_provider->GetInsetsMetric(
      ChromeInsetsMetric::INSETS_PAGE_INFO_HOVER_BUTTON);
  auto* description_label =
      AddChildView(std::make_unique<views::StyledLabel>());
  description_label->SetText(
      l10n_util::GetStringUTF16(IDS_PAGE_INFO_HELIUM_NOISE_DESCRIPTION));
  description_label->SetDefaultTextStyle(views::style::STYLE_BODY_3);
  description_label->SetDefaultEnabledColorId(kColorPageInfoForeground);
  description_label->SetProperty(views::kMarginsKey, button_insets);
  description_label->SizeToFit(PageInfoViewFactory::kMinBubbleWidth -
                               button_insets.width());

  const int vertical_margin = layout_provider->GetDistanceMetric(
      DISTANCE_CONTENT_LIST_VERTICAL_MULTI);
  const int side_margin =
      layout_provider->GetInsetsMetric(views::INSETS_DIALOG).left();
  if (noise_state == helium_noise::HeliumNoiseState::kGloballyDisabled) {
    auto* globally_disabled_label = AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(
            IDS_PAGE_INFO_HELIUM_NOISE_GLOBALLY_DISABLED),
        views::style::CONTEXT_LABEL, views::style::STYLE_BODY_4));
    globally_disabled_label->SetEnabledColor(
        kColorPageInfoSubtitleForeground);
    globally_disabled_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    globally_disabled_label->SetMultiLine(true);
    globally_disabled_label->SetMaximumWidth(
        PageInfoViewFactory::kMinBubbleWidth - side_margin * 2);
    globally_disabled_label->SetProperty(
        views::kMarginsKey, gfx::Insets::VH(vertical_margin, side_margin));
  } else {
    auto* breakage_container =
        AddChildView(std::make_unique<views::BoxLayoutView>());
    breakage_container->SetOrientation(views::LayoutOrientation::kVertical);
    breakage_container->SetProperty(
        views::kMarginsKey, gfx::Insets::VH(vertical_margin, side_margin));

    auto* breakage_title = breakage_container->AddChildView(
        std::make_unique<views::Label>(
            l10n_util::GetStringUTF16(
                IDS_PAGE_INFO_COOKIES_SITE_NOT_WORKING_TITLE),
            views::style::CONTEXT_DIALOG_BODY_TEXT,
            views::style::STYLE_BODY_3_MEDIUM));
    breakage_title->SetEnabledColor(kColorPageInfoForeground);
    breakage_title->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto* breakage_description = breakage_container->AddChildView(
        std::make_unique<views::Label>(
            l10n_util::GetStringUTF16(IDS_PAGE_INFO_HELIUM_NOISE_BREAKAGE),
            views::style::CONTEXT_LABEL, views::style::STYLE_BODY_4));
    breakage_description->SetEnabledColor(kColorPageInfoSubtitleForeground);
    breakage_description->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    breakage_description->SetMultiLine(true);
    breakage_description->SetMaximumWidth(
        PageInfoViewFactory::kMinBubbleWidth - side_margin * 2);

    setting_row_ =
        AddChildView(std::make_unique<RichControlsContainerView>());
    setting_row_->SetIcon(PageInfoViewFactory::GetNoiseIcon(
        noise_state == helium_noise::HeliumNoiseState::kEnabled));
    setting_row_->SetTitle(
        l10n_util::GetStringUTF16(IDS_PAGE_INFO_HELIUM_NOISE_HEADER));

    toggle_button_ = setting_row_->AddControl(
        std::make_unique<views::ToggleButton>(base::BindRepeating(
            &PageInfoNoiseContentView::OnToggleButtonPressed,
            base::Unretained(this))));
    toggle_button_->SetID(
        PageInfoViewFactory::VIEW_ID_PAGE_INFO_HELIUM_NOISE_TOGGLE);
    toggle_button_->GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_PAGE_INFO_HELIUM_NOISE_HEADER));
    toggle_button_->SetIsOn(noise_state ==
                            helium_noise::HeliumNoiseState::kEnabled);
    toggle_button_->SetEnabled(
        noise_state != helium_noise::HeliumNoiseState::kUnavailable);
    toggle_button_->SetPreferredSize(gfx::Size(
        toggle_button_->GetPreferredSize().width(),
        setting_row_->GetFirstLineHeight()));
  }

  AddChildView(PageInfoViewFactory::CreateSeparator(
      layout_provider->GetDistanceMetric(
          DISTANCE_HORIZONTAL_SEPARATOR_PADDING_PAGE_INFO_VIEW)));
  auto* settings_button = AddChildView(std::make_unique<RichHoverButton>(
      base::BindRepeating(&ChromePageInfoUiDelegate::ShowNoiseSettings,
                          base::Unretained(ui_delegate_)),
      PageInfoViewFactory::GetSiteSettingsIcon(),
      l10n_util::GetStringUTF16(IDS_PAGE_INFO_HELIUM_NOISE_SETTINGS_BUTTON),
      std::u16string(), PageInfoViewFactory::GetLaunchIcon()));
  settings_button->SetTitleTextStyleAndColor(
      views::style::STYLE_BODY_3_MEDIUM, kColorPageInfoForeground);

  presenter_->InitializeUiState(this, base::DoNothing());
}

PageInfoNoiseContentView::~PageInfoNoiseContentView() = default;

void PageInfoNoiseContentView::OnToggleButtonPressed() {
  if (!web_contents_ || !setting_row_ || !toggle_button_ ||
      !toggle_button_->GetEnabled()) {
    return;
  }

  helium_noise::SetHeliumNoiseEnabledForOrigin(
      web_contents_->GetBrowserContext(), presenter_->site_url(),
      toggle_button_->GetIsOn());
  setting_row_->SetIcon(
      PageInfoViewFactory::GetNoiseIcon(toggle_button_->GetIsOn()));
  presenter_->OnHeliumNoiseSettingChanged();
}
