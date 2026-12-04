// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_PAGE_INFO_PAGE_INFO_NOISE_CONTENT_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_PAGE_INFO_PAGE_INFO_NOISE_CONTENT_VIEW_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "components/page_info/page_info_ui.h"
#include "ui/views/layout/flex_layout_view.h"

class ChromePageInfoUiDelegate;
class PageInfo;
class RichControlsContainerView;

namespace content {
class WebContents;
}

namespace views {
class ToggleButton;
}

// Content for the Helium Noise subpage in Page Info.
class PageInfoNoiseContentView : public views::FlexLayoutView,
                                 public PageInfoUI {
 public:
  PageInfoNoiseContentView(PageInfo* presenter,
                           ChromePageInfoUiDelegate* ui_delegate);
  ~PageInfoNoiseContentView() override;

 private:
  void OnToggleButtonPressed();

  const raw_ptr<PageInfo, DanglingUntriaged> presenter_;
  const raw_ptr<ChromePageInfoUiDelegate, DanglingUntriaged> ui_delegate_;
  base::WeakPtr<content::WebContents> web_contents_;
  raw_ptr<RichControlsContainerView> setting_row_ = nullptr;
  raw_ptr<views::ToggleButton> toggle_button_ = nullptr;
};

#endif  // CHROME_BROWSER_UI_VIEWS_PAGE_INFO_PAGE_INFO_NOISE_CONTENT_VIEW_H_
