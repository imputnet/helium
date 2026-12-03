// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_EXTENSION_DEBUGGER_WARNING_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_EXTENSION_DEBUGGER_WARNING_VIEW_H_

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/views/location_bar/icon_label_bubble_view.h"
#include "ui/base/metadata/metadata_header_macros.h"

class Profile;

namespace gfx {
class FontList;
}

namespace views {
class BubbleDialogModelHost;
class BoxLayoutView;
}

namespace extensions {

class ExtensionDebuggerWarningView : public IconLabelBubbleView {
  METADATA_HEADER(ExtensionDebuggerWarningView, IconLabelBubbleView)

 public:
  ExtensionDebuggerWarningView(
      Profile& profile,
      IconLabelBubbleView::Delegate* parent_delegate,
      const gfx::FontList& font_list);
  ExtensionDebuggerWarningView(const ExtensionDebuggerWarningView&) = delete;
  ExtensionDebuggerWarningView& operator=(
      const ExtensionDebuggerWarningView&) = delete;
  ~ExtensionDebuggerWarningView() override;

 private:
  // IconLabelBubbleView:
  bool ShouldShowSeparator() const override;
  bool ShowBubble(const ui::Event& event) override;
  bool IsBubbleShowing() const override;
  void UpdateBorder() override;

  void OnStatusChanged();
  void OnBubbleClosing();

  const raw_ref<Profile> profile_;
  raw_ptr<views::BubbleDialogModelHost> bubble_ = nullptr;
  raw_ptr<views::BoxLayoutView> extension_list_ = nullptr;
  base::CallbackListSubscription status_changed_subscription_;
  base::WeakPtrFactory<ExtensionDebuggerWarningView> weak_factory_{this};
};

}  // namespace extensions

#endif  // CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_EXTENSION_DEBUGGER_WARNING_VIEW_H_
