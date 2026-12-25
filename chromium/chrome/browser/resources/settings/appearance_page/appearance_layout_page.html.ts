// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsAppearanceLayoutPageElement} from './appearance_layout_page.js';

export function getHtml(this: SettingsAppearanceLayoutPageElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<settings-section page-title="$i18n{layoutPageTitle}">
  <settings-radio-group id="browserLayout" is-horizontal
      pref-key="helium.browser.layout"
      group-aria-label="$i18n{browserLayout}">
    ${this.browserLayoutOptions_.map(item => html`
      <controlled-radio-button class="browser-layout-option"
          name="${item.value}" pref-key="helium.browser.layout"
          label="${item.name}" hide-label-text no-extension-indicator>
        <div class="browser-layout-preview ${item.preview}"
            ?sidebar-toolbar="${this.sidebarToolbarPref_?.value}"
            ?right-aligned="${this.verticalRightAlignedPref_?.value}"
            aria-hidden="true">
          <div class="preview-tabs"><div></div><div></div><div></div></div>
          <div class="preview-toolbar"></div>
          <div class="preview-content"></div>
        </div>
        <div aria-hidden="true">${item.name}</div>
      </controlled-radio-button>
    `)}
  </settings-radio-group>
  ${this.tabStripUnificationEnabled_ ? html`
    <settings-toggle-button class="hr" id="tabScrollAutoShowOnOverflow"
        ?hidden="${this.showVerticalSettings_()}"
        pref-key="tab_scroll_buttons.pinned_to_tabstrip"
        label="$i18n{tabScrollAutoShowOnOverflow}">
    </settings-toggle-button>
  ` : ''}
  <settings-toggle-button class="hr"
      ?hidden="${!this.showVerticalSettings_()}"
      pref-key="helium.browser.vertical_right_aligned"
      label="$i18n{tabStripRightAlign}">
  </settings-toggle-button>
  <settings-toggle-button class="hr" id="sidebarToolbar"
      ?hidden="${!this.showVerticalSettings_()}"
      pref-key="helium.browser.sidebar_toolbar"
      label="$i18n{sidebarToolbar}"
      sub-label="$i18n{sidebarToolbarDescription}">
  </settings-toggle-button>
  <settings-toggle-button class="hr" disabled
      ?hidden="${!this.showVerticalTabsExpandOnHoverSetting_() ||
                 !this.isExpandOnHoverForcedByZenMode_()}"
      pref-key="synthetic.settings.helium.forced_expand_on_hover"
      label="$i18n{showVerticalTabsExpandOnHover}">
  </settings-toggle-button>
  <settings-toggle-button class="hr" id="showVerticalTabsExpandOnHover"
      ?hidden="${!this.showVerticalTabsExpandOnHoverSetting_() ||
                 this.isExpandOnHoverForcedByZenMode_()}"
      pref-key="vertical_tabs.expand_on_hover"
      label="$i18n{showVerticalTabsExpandOnHover}">
  </settings-toggle-button>
  <settings-toggle-button class="hr"
      ?hidden="${!this.showCenteredLocationBarSetting_()}"
      pref-key="helium.browser.centered_location_bar"
      label="$i18n{centeredLocationBar}">
  </settings-toggle-button>
  <settings-toggle-button class="hr"
      pref-key="helium.browser.minimal_location_bar"
      label="$i18n{minimalLocationBar}">
  </settings-toggle-button>
  <settings-toggle-button class="hr"
      pref-key="helium.browser.show_progress_bar"
      label="$i18n{showProgressBar}">
  </settings-toggle-button>
  <settings-toggle-button class="hr"
      pref-key="helium.browser.zen_mode"
      label="$i18n{browserZenMode}"
      sub-label="$i18n{browserZenModeDescription}">
  </settings-toggle-button>
  <div class="list-frame indented-toggles"
      ?hidden="${!this.zenModePref_?.value}">
    <settings-toggle-button class="hr"
        pref-key="helium.browser.zen_mode_sidebar_pinned"
        ?hidden="${!this.showVerticalSettings_()}"
        label="$i18n{zenModePinSidebar}">
    </settings-toggle-button>
    <settings-toggle-button class="hr"
        ?hidden="${this.showSidebarToolbar_()}"
        pref-key="helium.browser.zen_mode_top_chrome_pinned"
        label="$i18n{zenModePinToolbar}">
    </settings-toggle-button>
  </div>
</settings-section>
<!--_html_template_end_-->`;
  // clang-format on
}
