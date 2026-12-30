// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {SettingsResetPreferencesDialogElement} from './reset_preferences_dialog.js';

export function getHtml(this: SettingsResetPreferencesDialogElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<cr-dialog id="dialog" close-text="$i18n{close}" ignore-popstate
    ignore-enter-key>
  <div slot="title">
    $i18n{resetPreferencesDialogTitle}
  </div>
  <div id="dialog-body" slot="body">
    <div class="explanation">
      $i18n{resetPreferencesDialogExplanation}
    </div>
    <div class="preserved-note cr-secondary-text">
      $i18n{resetPreferencesDialogPreservedNote}
    </div>
    <div class="options">
      <div class="option">
        <cr-checkbox id="includeSharedSettings"
            ?checked="${this.includeSharedSettings_}"
            ?disabled="${this.clearingInProgress_}"
            @checked-changed="${this.onIncludeSharedSettingsChanged_}">
          <div class="option-label">
            $i18n{resetPreferencesIncludeSharedSettings}
          </div>
          <div class="option-description cr-secondary-text">
            $i18n{resetPreferencesIncludeSharedSettingsDescription}
          </div>
        </cr-checkbox>
      </div>
      <div class="option">
        <cr-checkbox id="restoreDisabledServices"
            ?checked="${this.restoreDisabledServices_}"
            ?disabled="${this.clearingInProgress_}"
            @checked-changed="${this.onRestoreDisabledServicesChanged_}">
          <div class="option-label">
            $i18n{resetPreferencesRestoreDisabledServices}
          </div>
          <div class="option-description cr-secondary-text">
            $i18n{resetPreferencesRestoreDisabledServicesDescription}
          </div>
        </cr-checkbox>
      </div>
      <div class="option">
        <cr-checkbox id="resetSitePermissions"
            ?checked="${this.resetSitePermissions_}"
            ?disabled="${this.clearingInProgress_}"
            @checked-changed="${this.onResetSitePermissionsChanged_}">
          <div class="option-label">
            $i18n{resetPreferencesResetSitePermissions}
          </div>
          <div class="option-description cr-secondary-text">
            $i18n{resetPreferencesResetSitePermissionsDescription}
          </div>
        </cr-checkbox>
        ${this.resetSitePermissions_ ? html`
          <div id="notificationsWarning" class="warning" role="note">
            $i18n{resetPreferencesNotificationsWarning}
          </div>
        ` : ''}
      </div>
    </div>
  </div>
  <div slot="button-container">
    <div class="spinner" ?hidden="${!this.clearingInProgress_}"></div>
    <cr-button class="cancel-button" @click="${this.onCancelClick_}" id="cancel"
        ?disabled="${this.clearingInProgress_}">
      $i18n{cancel}
    </cr-button>
    <cr-button class="action-button" @click="${this.onResetClick_}" id="reset"
        ?disabled="${this.clearingInProgress_}">
      $i18n{resetPreferencesDialogCommit}
    </cr-button>
  </div>
</cr-dialog>
<!--_html_template_end_-->`;
  // clang-format on
}
