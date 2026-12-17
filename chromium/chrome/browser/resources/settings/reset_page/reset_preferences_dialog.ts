// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview
 * 'settings-reset-preferences-dialog' is the dialog shown for resetting all
 * Helium browser preferences while keeping browsing data intact.
 */
import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js';
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';

import type {CrButtonElement} from 'chrome://resources/cr_elements/cr_button/cr_button.js';
import type {CrCheckboxElement} from 'chrome://resources/cr_elements/cr_checkbox/cr_checkbox.js';
import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {ResetBrowserProxy} from './reset_browser_proxy.js';
import {ResetBrowserProxyImpl} from './reset_browser_proxy.js';
import {getCss} from './reset_preferences_dialog.css.js';
import {getHtml} from './reset_preferences_dialog.html.js';

export interface SettingsResetPreferencesDialogElement {
  $: {
    cancel: CrButtonElement,
    dialog: CrDialogElement,
    includeSharedSettings: CrCheckboxElement,
    reset: CrButtonElement,
    resetSitePermissions: CrCheckboxElement,
    restoreDisabledServices: CrCheckboxElement,
  };
}

export class SettingsResetPreferencesDialogElement extends CrLitElement {
  static get is() {
    return 'settings-reset-preferences-dialog';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      clearingInProgress_: {type: Boolean},
      includeSharedSettings_: {type: Boolean},
      restoreDisabledServices_: {type: Boolean},
      resetSitePermissions_: {type: Boolean},
    };
  }

  protected accessor clearingInProgress_: boolean = false;
  protected accessor includeSharedSettings_: boolean = false;
  protected accessor restoreDisabledServices_: boolean = false;
  protected accessor resetSitePermissions_: boolean = false;
  private browserProxy_: ResetBrowserProxy =
      ResetBrowserProxyImpl.getInstance();

  show() {
    this.clearingInProgress_ = false;
    this.includeSharedSettings_ = false;
    this.restoreDisabledServices_ = false;
    this.resetSitePermissions_ = false;
    if (!this.$.dialog.open) {
      this.$.dialog.showModal();
    }
  }

  cancel() {
    if (this.$.dialog.open) {
      this.$.dialog.cancel();
    }
  }

  protected onCancelClick_() {
    this.cancel();
  }

  protected onIncludeSharedSettingsChanged_(e: CustomEvent<{value: boolean}>) {
    this.includeSharedSettings_ = e.detail.value;
  }

  protected onRestoreDisabledServicesChanged_(
      e: CustomEvent<{value: boolean}>) {
    this.restoreDisabledServices_ = e.detail.value;
  }

  protected onResetSitePermissionsChanged_(e: CustomEvent<{value: boolean}>) {
    this.resetSitePermissions_ = e.detail.value;
  }

  protected onResetClick_() {
    this.clearingInProgress_ = true;
    this.browserProxy_
        .performResetAllPreferences({
          includeSharedSettings: this.includeSharedSettings_,
          restoreDisabledHeliumServices: this.restoreDisabledServices_,
          resetSitePermissions: this.resetSitePermissions_,
        })
        .then(result => {
          this.clearingInProgress_ = false;
          if (this.$.dialog.open) {
            this.$.dialog.close();
          }
          this.fire('reset-preferences-done', {
            needsRestart: result.needsRestart,
          });
        });
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-reset-preferences-dialog': SettingsResetPreferencesDialogElement;
  }
}

customElements.define(
    SettingsResetPreferencesDialogElement.is,
    SettingsResetPreferencesDialogElement);
