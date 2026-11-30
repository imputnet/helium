// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_PERMISSIONS_HELIUM_WIDEVINE_PERMISSION_BUBBLE_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_PERMISSIONS_HELIUM_WIDEVINE_PERMISSION_BUBBLE_VIEW_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/views/permissions/permission_prompt_bubble_one_origin_view.h"
#include "ui/base/metadata/metadata_header_macros.h"

namespace helium {
class WidevineRequest;
}

namespace views {
class Checkbox;
class Label;
class ProgressBar;
}  // namespace views

// Asks to use Widevine, then shows installation progress and its result.
class WidevinePermissionBubbleView final
    : public PermissionPromptBubbleOneOriginView {
  // The one-origin view has no metadata of its own.
  METADATA_HEADER(WidevinePermissionBubbleView, PermissionPromptBubbleBaseView)

 public:
  WidevinePermissionBubbleView(
      content::WebContents* web_contents,
      base::WeakPtr<permissions::PermissionPrompt::Delegate> delegate,
      PermissionPromptStyle prompt_style);
  ~WidevinePermissionBubbleView() override;

  // PermissionPromptBubbleBaseView:
  void Show() override;
  void RunButtonCallback(int button_id) override;

 private:
  // Returns false to keep the bubble open.
  bool OnAccept();
  void StoreBlockByDefault();

  // Returns the request this bubble shows, or null once it is gone or another
  // request has taken its place.
  helium::WidevineRequest* GetRequest();
  void ScheduleUpdate();
  void UpdateStage();

  raw_ptr<views::Label> message_ = nullptr;
  raw_ptr<views::ProgressBar> progress_ = nullptr;
  raw_ptr<views::Checkbox> block_by_default_ = nullptr;
  base::WeakPtr<helium::WidevineRequest> request_;
  base::WeakPtrFactory<WidevinePermissionBubbleView> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_PERMISSIONS_HELIUM_WIDEVINE_PERMISSION_BUBBLE_VIEW_H_
