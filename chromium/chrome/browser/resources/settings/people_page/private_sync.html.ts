// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import {html} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import type {SettingsPrivateSyncElement} from './private_sync.js';

export function getHtml(this: SettingsPrivateSyncElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<settings-subpage page-title="$i18n{privateSyncTitle}" class="multi-card"
    route-path="${this.routePath}">
  ${this.status_?.provider ? html`
    <div class="card">
      <div class="cr-row first two-line">
        <img class="provider-icon large" alt=""
            src="${this.status_.provider.iconUrl}"
            ?hidden="${!this.status_.provider.iconUrl}">
        <div class="flex cr-padded-text">
          <div class="vault-name">
            ${this.status_.vaultName || this.status_.provider.name}
          </div>
          <div class="cr-secondary-text state">
            ${this.isStarting_() ? html`<div class="spinner"></div>` : html`
              <cr-icon icon="${this.getStateIcon_()}"></cr-icon>`}
            ${this.getStateMessage_()}
          </div>
        </div>
        ${this.status_.blocked ? html`
          <cr-button class="action-button" @click="${this.onRetryClick_}">
            $i18n{retry}
          </cr-button>
        ` : ''}
      </div>
      ${this.getErrorMessage_() ? html`
        <div class="cr-row continuation error" role="alert">
          <cr-icon icon="cr:error-filled"></cr-icon>
          <div class="flex cr-padded-text">${this.getErrorMessage_()}</div>
        </div>
      ` : ''}
      <div class="cr-row hr two-line">
        <cr-icon class="row-icon" icon="cr:sync"></cr-icon>
        <div class="flex cr-padded-text">
          <div>${this.getLastSyncedMessage_()}</div>
          <div class="cr-secondary-text" ?hidden="${!this.usage_}">
            ${this.usage_}
          </div>
        </div>
      </div>
      <div class="cr-row hr two-line">
        <cr-icon class="row-icon" icon="cr20:cloud-off"></cr-icon>
        <div class="flex cr-padded-text">
          <div>$i18n{privateSyncDisconnectLabel}</div>
          <div class="cr-secondary-text">$i18n{privateSyncDisconnectNote}</div>
        </div>
        <cr-button @click="${this.onDisconnectClick_}">
          $i18n{privateSyncDisconnect}
        </cr-button>
      </div>
    </div>
    ${this.isActive_() ? html`
      <div class="card">
        <settings-sync-controls custom-sync .syncStatus="${this.syncStatus_}">
        </settings-sync-controls>
      </div>
    ` : ''}
  ` : ''}

  ${this.status_ && !this.status_.provider ? html`
    <div class="card">
      <div class="cr-row first description">
        <div class="hero-icon"><cr-icon icon="cr:sync"></cr-icon></div>
        <div class="flex cr-padded-text cr-secondary-text">
          $i18n{privateSyncDescription}
        </div>
      </div>
    </div>

    ${this.status_.setup ? html`
      <div class="card">
        <div class="cr-row first two-line">
          <img class="provider-icon large" alt=""
              src="${this.status_.setup.provider.iconUrl}"
              ?hidden="${!this.status_.setup.provider.iconUrl}">
          <div class="flex cr-padded-text">
            <div>${this.status_.setup.provider.name}</div>
            <div class="cr-secondary-text state">
              ${this.status_.busy ? html`<div class="spinner"></div>` : ''}
              ${this.getSetupMessage_()}
            </div>
          </div>
          <cr-button @click="${this.onCancelClick_}">$i18n{cancel}</cr-button>
        </div>
        ${this.isChoosingVault_() ? html`
          <cr-radio-group class="vaults" .selected="${this.vaultUuid_ || 'new'}"
              ?disabled="${this.status_.busy}"
              @selected-changed="${this.onVaultSelectedChanged_}">
            ${this.status_.setup.vaults.map(vault => html`
              <cr-radio-button class="hr" name="${vault.uuid}"
                  label="${vault.name}">
              </cr-radio-button>
            `)}
            <cr-radio-button class="hr" name="new"
                label="$i18n{privateSyncNewVault}">
            </cr-radio-button>
          </cr-radio-group>
          ${!this.vaultUuid_ ? html`
            <div class="cr-row continuation vault-name-input">
              <cr-input class="flex" .value="${this.vaultName_}"
                  @value-changed="${this.onVaultNameValueChanged_}"
                  label="$i18n{privateSyncNewVaultNameLabel}" maxlength="128"
                  ?disabled="${this.status_.busy}">
              </cr-input>
            </div>
          ` : ''}
          <div class="cr-row hr buttons">
            <cr-button class="action-button"
                ?disabled="${this.isChooseVaultDisabled_()}"
                @click="${this.onChooseVaultClick_}">
              $i18n{continue}
            </cr-button>
          </div>
        ` : ''}
        ${this.getErrorMessage_() && !this.isKeyStep_() ? html`
          <div class="cr-row hr error" role="alert">
            <cr-icon icon="cr:error-filled"></cr-icon>
            <div class="flex cr-padded-text">${this.getErrorMessage_()}</div>
          </div>
        ` : ''}
      </div>
    ` : html`
      <div class="card">
        <div class="cr-row first">
          <h2 class="flex cr-title-text first">$i18n{privateSyncChooseProvider}</h2>
        </div>
        ${this.status_.providers.map(provider => html`
          <div class="cr-row hr">
            <img class="provider-icon" alt="" src="${provider.iconUrl}"
                ?hidden="${!provider.iconUrl}">
            <div class="flex cr-padded-text">${provider.name}</div>
            <cr-button class="action-button" data-id="${provider.id}"
                @click="${this.onConnectClick_}">
              $i18n{privateSyncConnect}
            </cr-button>
          </div>
        `)}
        ${!this.status_.providers.length ? html`
          <div class="cr-row hr">
            <cr-icon class="row-icon" icon="cr:chrome-extension-filled">
            </cr-icon>
            <div class="flex cr-padded-text cr-secondary-text">
              $i18n{privateSyncNoProviders}
            </div>
          </div>
        ` : ''}
        ${this.getErrorMessage_() ? html`
          <div class="cr-row hr error" role="alert">
            <cr-icon icon="cr:error-filled"></cr-icon>
            <div class="flex cr-padded-text">${this.getErrorMessage_()}</div>
          </div>
        ` : ''}
      </div>
    `}
  ` : ''}
</settings-subpage>

${this.isCurrentView_ && this.status_?.setup && this.isKeyStep_() ? html`
  <cr-dialog show-on-attach ignore-popstate
      ?no-cancel="${this.status_.busy}" @cancel="${this.onDialogCancel_}">
    <div slot="title" class="dialog-title">
      <img class="provider-icon" alt=""
          src="${this.status_.setup.provider.iconUrl}"
          ?hidden="${!this.usesProviderKey_() ||
                     !this.status_.setup.provider.iconUrl}">
      ${this.getKeyStepTitle_()}
    </div>
    <div slot="body">
      <div>${this.getKeyStepDescription_()}</div>
      ${this.usesProviderKey_() && this.status_.setup.keyAccessReason ? html`
        <div class="provider-reason">${this.status_.setup.keyAccessReason}</div>
      ` : ''}
      ${this.isSavingRecoveryKey_() ? html`
        <div class="recovery-key">
          <span class="flex key">${this.recoveryKey_}</span>
          <cr-button @click="${this.onCopyRecoveryKeyClick_}">
            ${this.getCopyRecoveryKeyLabel_()}
          </cr-button>
        </div>
      ` : ''}
      ${this.isEnteringRecoveryKey_() ? html`
        <cr-input class="recovery-key-input"
            label="$i18n{privateSyncRecoveryKeyLabel}"
            .value="${this.recoveryKey_}"
            @value-changed="${this.onRecoveryKeyValueChanged_}" autofocus>
        </cr-input>
      ` : ''}
      ${this.getErrorMessage_() ? html`
        <div class="dialog-error" role="alert">${this.getErrorMessage_()}</div>
      ` : ''}
    </div>
    <div slot="button-container">
      <cr-button class="cancel-button" ?disabled="${this.status_.busy}"
          @click="${this.onKeyStepSecondaryClick_}">
        ${this.getKeyStepSecondaryLabel_()}
      </cr-button>
      <cr-button class="action-button"
          ?disabled="${this.isKeyStepContinueDisabled_()}"
          @click="${this.onKeyStepContinueClick_}">
        ${this.getKeyStepContinueLabel_()}
      </cr-button>
    </div>
  </cr-dialog>
` : ''}
<!--_html_template_end_-->`;
  // clang-format on
}
