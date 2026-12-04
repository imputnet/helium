// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_VERTICAL_NEW_TAB_BUTTON_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_VERTICAL_NEW_TAB_BUTTON_H_

#include "chrome/browser/ui/views/tabs/shared/new_tab_button.h"
#include "ui/base/metadata/metadata_header_macros.h"

class BrowserWindowInterface;

// A new tab button for the vertical tab strip bottom container. Uses the shared
// new tab button behavior while allowing a label in the expanded vertical strip.
class VerticalNewTabButton : public shared::NewTabButton {
  METADATA_HEADER(VerticalNewTabButton, shared::NewTabButton)
 public:
  explicit VerticalNewTabButton(BrowserWindowInterface* browser);
  ~VerticalNewTabButton() override;
};

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_VERTICAL_VERTICAL_NEW_TAB_BUTTON_H_
