// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import 'chrome://resources/cr_elements/cr_input/cr_input.js';
import 'chrome://resources/cr_elements/cr_radio_button/cr_radio_button.js';
import 'chrome://resources/cr_elements/cr_radio_group/cr_radio_group.js';
import 'chrome://resources/cr_elements/icons.html.js';
import '../settings_page/settings_subpage.js';
import './sync_controls.js';

import type {SyncStatus} from '/shared/settings/people_page/sync_browser_proxy.js';
import {SyncBrowserProxyImpl} from '/shared/settings/people_page/sync_browser_proxy.js';
import {I18nMixinLit} from 'chrome://resources/cr_elements/i18n_mixin_lit.js';
import {WebUiListenerMixinLit} from 'chrome://resources/cr_elements/web_ui_listener_mixin_lit.js';
import {PluralStringProxyImpl} from 'chrome://resources/js/plural_string_proxy.js';
import {CrLitElement} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {loadTimeData} from '../i18n_setup.js';
import type {PrivateSyncStatus} from '../private_sync.mojom-webui.js';
import {PrivateSyncError, PrivateSyncHandler, PrivateSyncPageCallbackRouter, PrivateSyncSetupStep, PrivateSyncState} from '../private_sync.mojom-webui.js';
import type {Route} from '../router.js';
import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js';

import {getCss} from './private_sync.css.js';
import {getHtml} from './private_sync.html.js';

const ERROR_MESSAGES: Record<PrivateSyncError, string> = {
  [PrivateSyncError.kNone]: '',
  [PrivateSyncError.kProviderUnavailable]:
      'privateSyncErrorProviderUnavailable',
  [PrivateSyncError.kAuthenticationRequired]:
      'privateSyncErrorAuthenticationRequired',
  [PrivateSyncError.kNetworkError]: 'privateSyncErrorNetwork',
  [PrivateSyncError.kQuotaExceeded]: 'privateSyncErrorQuotaExceeded',
  [PrivateSyncError.kAccessDenied]: 'privateSyncErrorAccessDenied',
  [PrivateSyncError.kWrongRecoveryKey]: 'privateSyncErrorWrongRecoveryKey',
  [PrivateSyncError.kInvalidRecoveryKey]: 'privateSyncErrorInvalidRecoveryKey',
  [PrivateSyncError.kUnsupportedVersion]: 'privateSyncErrorUnsupportedVersion',
  [PrivateSyncError.kIntegrityError]: 'privateSyncErrorIntegrity',
  [PrivateSyncError.kFailed]: 'privateSyncErrorFailed',
};

function formatBytes(bytes: number): string {
  const units = ['byte', 'kilobyte', 'megabyte', 'gigabyte', 'terabyte'];
  let unit = 0;
  while (bytes >= 1000 && unit < units.length - 1) {
    bytes /= 1000;
    unit++;
  }
  return new Intl.NumberFormat(undefined, {
           style: 'unit',
           unit: units[unit],
           maximumFractionDigits: 1,
         })
      .format(bytes);
}

function formatTimeAgo(time: Date): string {
  const seconds = Math.round((time.getTime() - Date.now()) / 1000);
  const format = new Intl.RelativeTimeFormat(undefined, {numeric: 'auto'});
  if (seconds > -60) {
    return format.format(0, 'second');
  }
  if (seconds > -3600) {
    return format.format(Math.round(seconds / 60), 'minute');
  }
  if (seconds > -86400) {
    return format.format(Math.round(seconds / 3600), 'hour');
  }
  return format.format(Math.round(seconds / 86400), 'day');
}

const SettingsPrivateSyncElementBase =
    SettingsViewMixinLit(I18nMixinLit(WebUiListenerMixinLit(CrLitElement)));

// Renders the status pushed by the browser, which owns all setup state.
export class SettingsPrivateSyncElement extends SettingsPrivateSyncElementBase {
  static get is() {
    return 'settings-private-sync';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      isCurrentView_: {type: Boolean},
      status_: {type: Object},
      syncStatus_: {type: Object},
      usage_: {type: String},
      vaultUuid_: {type: String},
      vaultName_: {type: String},
      recoveryKey_: {type: String},
      recoveryKeyCopied_: {type: Boolean},
    };
  }

  // Whether the page is shown, as the key dialog would cover other pages.
  protected accessor isCurrentView_: boolean = false;
  protected accessor status_: PrivateSyncStatus|null = null;
  protected accessor syncStatus_: SyncStatus|null = null;
  // The stored items and their size.
  protected accessor usage_: string = '';
  protected accessor vaultUuid_: string = '';
  protected accessor vaultName_: string = '';
  protected accessor recoveryKey_: string = '';
  protected accessor recoveryKeyCopied_: boolean = false;

  private handler_ = PrivateSyncHandler.getRemote();
  private callbackRouter_ = new PrivateSyncPageCallbackRouter();
  // Keeps the time since the last sync current.
  private refreshTimer_?: number;

  override connectedCallback() {
    super.connectedCallback();
    this.callbackRouter_.statusChanged.addListener(
        (status: PrivateSyncStatus) => this.onStatusChanged_(status));
    this.handler_.setPage(this.callbackRouter_.$.bindNewPipeAndPassRemote());
    SyncBrowserProxyImpl.getInstance().getSyncStatus().then(
        status => this.syncStatus_ = status);
    this.addWebUiListener(
        'sync-status-changed',
        (status: SyncStatus) => this.syncStatus_ = status);
    this.refreshTimer_ = setInterval(() => this.requestUpdate(), 30 * 1000);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    clearInterval(this.refreshTimer_);
    this.callbackRouter_.$.close();
    this.callbackRouter_ = new PrivateSyncPageCallbackRouter();
  }

  override currentRouteChanged(newRoute: Route, oldRoute?: Route) {
    super.currentRouteChanged(newRoute, oldRoute);
    this.isCurrentView_ = newRoute.path === this.routePath;
  }

  override focusBackButton() {
    this.shadowRoot.querySelector('settings-subpage')!.focusBackButton();
  }

  private async onStatusChanged_(status: PrivateSyncStatus) {
    const previousStep = this.status_?.setup?.step;
    this.status_ = status;
    const setup = status.setup;
    if (setup?.step !== previousStep) {
      this.vaultUuid_ = setup?.vaults[0]?.uuid || '';
      this.vaultName_ = setup?.suggestedVaultName || '';
      this.recoveryKey_ = setup?.recoveryKey || '';
      this.recoveryKeyCopied_ = false;
    }
    if (!status.lastSynced) {
      this.usage_ = '';
      return;
    }
    const items = await PluralStringProxyImpl.getInstance().getPluralString(
        'privateSyncItems', Number(status.itemCount));
    this.usage_ = `${items} · ${formatBytes(Number(status.storedBytes))}`;
  }

  private step_(): PrivateSyncSetupStep|undefined {
    return this.status_?.setup?.step;
  }

  protected isStarting_(): boolean {
    return this.status_?.state === PrivateSyncState.kStarting;
  }

  protected isActive_(): boolean {
    return this.status_?.state === PrivateSyncState.kActive;
  }

  protected getStateIcon_(): string {
    return this.isActive_() ? 'cr:check-circle' : 'cr:error-filled';
  }

  protected getStateMessage_(): string {
    const name = this.status_!.provider!.name;
    switch (this.status_!.state) {
      case PrivateSyncState.kActive:
        return loadTimeData.getStringF('privateSyncActive', name);
      case PrivateSyncState.kStarting:
        return loadTimeData.getStringF('privateSyncStarting', name);
      default:
        return loadTimeData.getStringF('privateSyncPaused', name);
    }
  }

  protected getErrorMessage_(): string {
    if (!this.status_ || this.status_.error === PrivateSyncError.kNone) {
      return '';
    }
    const message = this.i18n(ERROR_MESSAGES[this.status_.error]);
    const providerMessage = this.status_.providerMessage;
    return providerMessage ? `${message} ${providerMessage}` : message;
  }

  protected getLastSyncedMessage_(): string {
    const lastSynced = this.status_?.lastSynced;
    return lastSynced ?
        this.i18n('privateSyncLastSynced', formatTimeAgo(lastSynced)) :
        this.i18n('privateSyncNotSyncedYet');
  }

  protected getSetupMessage_(): string {
    const setup = this.status_!.setup!;
    if (this.step_() === PrivateSyncSetupStep.kConfiguringProvider) {
      return loadTimeData.getStringF(
          setup.providerWaitingForUser ? 'privateSyncProviderWaitingForUser' :
                                         'privateSyncWaitingForProvider',
          setup.provider.name);
    }
    if (this.status_!.busy) {
      return this.i18n('privateSyncWorking');
    }
    return this.isChoosingVault_() ? this.i18n('privateSyncChooseVault') : '';
  }

  protected onConnectClick_(e: Event) {
    this.handler_.selectProvider(
        (e.currentTarget as HTMLElement).dataset['id']!);
  }

  protected isChoosingVault_(): boolean {
    return this.step_() === PrivateSyncSetupStep.kChoosingVault;
  }

  protected onVaultSelectedChanged_(e: CustomEvent<{value: string}>) {
    this.vaultUuid_ = e.detail.value === 'new' ? '' : e.detail.value;
  }

  protected onVaultNameValueChanged_(e: CustomEvent<{value: string}>) {
    this.vaultName_ = e.detail.value;
  }

  protected onRecoveryKeyValueChanged_(e: CustomEvent<{value: string}>) {
    this.recoveryKey_ = e.detail.value;
  }

  protected getCopyRecoveryKeyLabel_(): string {
    return this.i18n(
        this.recoveryKeyCopied_ ? 'privateSyncRecoveryKeyCopied' :
                                  'privateSyncCopyRecoveryKey');
  }

  protected async onCopyRecoveryKeyClick_() {
    await navigator.clipboard.writeText(this.recoveryKey_);
    this.recoveryKeyCopied_ = true;
  }

  protected isChooseVaultDisabled_(): boolean {
    return !!this.status_?.busy ||
        (!this.vaultUuid_ && !this.vaultName_.trim());
  }

  protected onChooseVaultClick_() {
    if (this.vaultUuid_) {
      this.handler_.connectVault(this.vaultUuid_);
    } else {
      this.handler_.createVault(this.vaultName_);
    }
  }

  protected onCancelClick_() {
    this.handler_.cancelSetup();
  }

  protected onDialogCancel_() {
    this.handler_.cancelSetup();
  }

  protected onRetryClick_() {
    this.handler_.retry();
  }

  protected onDisconnectClick_() {
    this.handler_.disconnect();
  }

  protected usesProviderKey_(): boolean {
    const step = this.step_();
    return step === PrivateSyncSetupStep.kProtectingKey ||
        step === PrivateSyncSetupStep.kRecoveringKey;
  }

  protected isSavingRecoveryKey_(): boolean {
    return this.step_() === PrivateSyncSetupStep.kSavingRecoveryKey;
  }

  protected isEnteringRecoveryKey_(): boolean {
    return this.step_() === PrivateSyncSetupStep.kEnteringRecoveryKey;
  }

  protected usesRecoveryKey_(): boolean {
    return this.isSavingRecoveryKey_() ||
        this.step_() === PrivateSyncSetupStep.kEnteringRecoveryKey;
  }

  protected isKeyStep_(): boolean {
    return this.usesProviderKey_() || this.usesRecoveryKey_();
  }

  protected getKeyStepTitle_(): string {
    const name = this.status_!.setup!.provider.name;
    switch (this.step_()) {
      case PrivateSyncSetupStep.kProtectingKey:
        return loadTimeData.getStringF('privateSyncProtectKeyTitle', name);
      case PrivateSyncSetupStep.kRecoveringKey:
        return loadTimeData.getStringF('privateSyncRecoverKeyTitle', name);
      case PrivateSyncSetupStep.kSavingRecoveryKey:
        return this.i18n('privateSyncSaveRecoveryKeyTitle');
      default:
        return this.i18n('privateSyncEnterRecoveryKeyTitle');
    }
  }

  protected getKeyStepDescription_(): string {
    switch (this.step_()) {
      case PrivateSyncSetupStep.kProtectingKey:
        return this.i18n('privateSyncProtectKeyDescription');
      case PrivateSyncSetupStep.kRecoveringKey:
        return this.i18n('privateSyncRecoverKeyDescription');
      case PrivateSyncSetupStep.kSavingRecoveryKey:
        return this.i18n('privateSyncSaveRecoveryKeyDescription');
      default:
        return this.i18n('privateSyncEnterRecoveryKeyDescription');
    }
  }

  protected getKeyStepSecondaryLabel_(): string {
    return this.i18n(
        this.usesProviderKey_() ? 'privateSyncUseRecoveryKey' : 'cancel');
  }

  protected getKeyStepContinueLabel_(): string {
    if (this.usesProviderKey_()) {
      return this.i18n('privateSyncAllow');
    }
    return this.i18n(
        this.isSavingRecoveryKey_() ? 'privateSyncRecoveryKeySaved' :
                                      'continue');
  }

  protected isKeyStepContinueDisabled_(): boolean {
    return !!this.status_?.busy ||
        (this.usesRecoveryKey_() && !this.recoveryKey_.trim());
  }

  protected onKeyStepSecondaryClick_() {
    if (this.usesProviderKey_()) {
      this.handler_.useProviderKey(false);
    } else {
      this.handler_.cancelSetup();
    }
  }

  protected onKeyStepContinueClick_() {
    switch (this.step_()) {
      case PrivateSyncSetupStep.kProtectingKey:
      case PrivateSyncSetupStep.kRecoveringKey:
        this.handler_.useProviderKey(true);
        break;
      case PrivateSyncSetupStep.kSavingRecoveryKey:
        this.handler_.confirmRecoveryKeySaved();
        break;
      case PrivateSyncSetupStep.kEnteringRecoveryKey:
        this.handler_.enterRecoveryKey(this.recoveryKey_);
        break;
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-private-sync': SettingsPrivateSyncElement;
  }
}

customElements.define(
    SettingsPrivateSyncElement.is, SettingsPrivateSyncElement);
