// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/permissions/helium_widevine_permission_bubble_view.h"

#include <memory>
#include <string>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/notreached.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/media/helium_widevine_permission.h"
#include "chrome/grit/generated_resources.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_util.h"
#include "components/permissions/request_type.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/ui_base_types.h"
#include "ui/views/controls/button/checkbox.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/progress_bar.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

WidevinePermissionBubbleView::WidevinePermissionBubbleView(
    content::WebContents* web_contents,
    base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate,
    PermissionPromptStyle prompt_style)
    : PermissionPromptBubbleOneOriginView(web_contents,
                                          delegate,
                                          prompt_style) {
  SetButtonStyle(ui::mojom::DialogButton::kCancel, ui::ButtonStyle::kDefault);
  SetButtonStyle(ui::mojom::DialogButton::kOk, ui::ButtonStyle::kDefault);

  // The factory only creates this view for a single Widevine request.
  auto* request = delegate->Requests().front().get();
  CHECK(request->request_type() == permissions::RequestType::kWidevineInstall ||
        request->request_type() == permissions::RequestType::kWidevinePlayback);
  request_ = static_cast<helium::WidevineRequest*>(request)->GetWeakPtr();

  SetAcceptCallbackWithClose(base::BindRepeating(
      &WidevinePermissionBubbleView::OnAccept, base::Unretained(this)));

  CreateExtraTextLabel(std::u16string());
  message_ = views::AsViewClass<views::Label>(
      GetViewByID(permissions::PermissionPromptViewID::
                      VIEW_ID_PERMISSION_PROMPT_EXTRA_TEXT));
  CHECK(message_);

  progress_ = AddChildView(std::make_unique<views::ProgressBar>());

  // Private and guest windows can't change default settings.
  if (!web_contents->GetBrowserContext()->IsOffTheRecord()) {
    block_by_default_ = AddChildView(std::make_unique<views::Checkbox>(
        l10n_util::GetStringUTF16(IDS_HELIUM_DRM_BLOCK_BY_DEFAULT)));
  }

  request_->SetObserver(
      base::BindRepeating(&WidevinePermissionBubbleView::ScheduleUpdate,
                          weak_factory_.GetWeakPtr()));
  UpdateStage();
}

WidevinePermissionBubbleView::~WidevinePermissionBubbleView() = default;

void WidevinePermissionBubbleView::Show() {
  PermissionPromptBubbleOneOriginView::Show();

  // The base view sets up both buttons while it creates the widget, and its
  // caller keeps using the widget once it is shown. Changes that replace the
  // buttons or close the bubble wait until then.
  ScheduleUpdate();
}

bool WidevinePermissionBubbleView::OnAccept() {
  // Installation continues in this bubble.
  auto* widevine = GetRequest();
  StoreBlockByDefault();
  if (widevine && widevine->OnAccepted()) {
    return false;
  }

  // The buttons of a result only run an action. Accepting would also grant
  // requests that other same-origin frames merged into this one.
  if (widevine && widevine->stage() != helium::WidevineRequest::Stage::kAsk) {
    ClosingPermission();
    return true;
  }

  PermissionPromptBubbleOneOriginView::RunButtonCallback(
      static_cast<int>(PermissionDialogButton::kAccept));
  return true;
}

void WidevinePermissionBubbleView::RunButtonCallback(int button_id) {
  if (GetPermissionDialogButton(button_id) == PermissionDialogButton::kDeny) {
    // Cancel on an install result dismisses the request like Escape does. A
    // denial would also reach requests that other same-origin frames merged
    // into this one, and block the site for them.
    auto* widevine = GetRequest();
    if (widevine && widevine->stage() != helium::WidevineRequest::Stage::kAsk) {
      ClosingPermission();
      return;
    }

    StoreBlockByDefault();
  }

  PermissionPromptBubbleOneOriginView::RunButtonCallback(button_id);
}

void WidevinePermissionBubbleView::StoreBlockByDefault() {
  // The checkbox is only shown while the prompt asks.
  auto* widevine = GetRequest();
  if (widevine && block_by_default_ && block_by_default_->GetVisible()) {
    widevine->set_block_by_default(block_by_default_->GetChecked());
  }
}

helium::WidevineRequest* WidevinePermissionBubbleView::GetRequest() {
  // Another request may preempt this one while the bubble closes.
  if (!request_ || !delegate() || delegate()->Requests().empty() ||
      delegate()->Requests().front().get() != request_.get()) {
    return nullptr;
  }

  return request_.get();
}

void WidevinePermissionBubbleView::ScheduleUpdate() {
  // A change may arrive while a button of this bubble handles a click, and
  // updating replaces the buttons or closes the bubble.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WidevinePermissionBubbleView::UpdateStage,
                                weak_factory_.GetWeakPtr()));
}

void WidevinePermissionBubbleView::UpdateStage() {
  using Stage = helium::WidevineRequest::Stage;

  // A bubble that is closing must not act on the request any more.
  auto* widevine = GetRequest();
  if (!widevine || (GetWidget() && GetWidget()->IsClosed())) {
    return;
  }

  const Stage stage = widevine->stage();
  if (stage == Stage::kDone) {
    // A bubble created for a finished request closes once it is shown.
    // Accepting would also grant requests that other same-origin frames merged
    // into this one, and allow the site again for them.
    if (GetWidget()) {
      ClosingPermission();
    }
    return;
  }

  int message_id = IDS_HELIUM_DRM_PLAYBACK_EXPLANATION;
  switch (stage) {
    case Stage::kAsk:
      if (widevine->request_type() ==
          permissions::RequestType::kWidevineInstall) {
        message_id = IDS_HELIUM_DRM_INSTALL_EXPLANATION;
      }
      break;

    case Stage::kInstalling:
      message_id = IDS_HELIUM_DRM_DOWNLOADING;
      break;

    case Stage::kFailed:
      message_id = IDS_HELIUM_DRM_FAILED;
      break;

    case Stage::kUpdatesDisabled:
      message_id = IDS_HELIUM_DRM_SERVICES_DISABLED;
      break;

    case Stage::kRelaunch:
      message_id = IDS_HELIUM_DRM_RELAUNCH_MESSAGE;
      break;

    case Stage::kDone:
      NOTREACHED();
  }

  message_->SetText(l10n_util::GetStringUTF16(message_id));
  progress_->SetVisible(stage == Stage::kInstalling);
  progress_->SetValue(widevine->progress());
  if (block_by_default_) {
    block_by_default_->SetVisible(stage == Stage::kAsk);
  }

  // A bubble restored during an install drops its buttons once it is shown.
  const bool hide_buttons = stage == Stage::kInstalling && GetWidget();
  SetButtons(hide_buttons
                 ? static_cast<int>(ui::mojom::DialogButton::kNone)
                 : static_cast<int>(ui::mojom::DialogButton::kOk) |
                       static_cast<int>(ui::mojom::DialogButton::kCancel));

  SetButtonLabel(ui::mojom::DialogButton::kOk,
                 widevine->GetAllowAlwaysText().value_or(std::u16string()));
  SetButtonLabel(ui::mojom::DialogButton::kCancel,
                 widevine->GetBlockText().value_or(std::u16string()));

  if (GetWidget()) {
    SizeToContents();
  }
}

BEGIN_METADATA(WidevinePermissionBubbleView)
END_METADATA
