// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import 'chrome://resources/cr_elements/cr_icon/cr_icon.js';
import 'chrome://resources/cr_elements/cr_icon_button/cr_icon_button.js';
import 'chrome://resources/cr_elements/cr_input/cr_input.js';
import 'chrome://resources/cr_elements/icons.html.js';
import '/shared/settings/md_select.css.js';
import '../controls/settings_toggle_button.js';
import '../icons.html.js';
import '../settings_page/settings_section.js';
import '../settings_shared.css.js';
import './containers_icons.html.js';

import {PrefServiceObserverMixin} from '/shared/settings/prefs2/pref_service_observer_mixin.js';
import {getTabGroupColorVar} from '/tab_group_shared/tab_group_color_helper.js';
import {Color} from '/tab_group_shared/tab_group_types.mojom-webui.js';
import type {CrDialogElement} from 'chrome://resources/cr_elements/cr_dialog/cr_dialog.js';
import {PolymerElement} from 'chrome://resources/polymer/v3_0/polymer/polymer_bundled.min.js';

import type {Container, NewTabTarget} from '../containers.mojom-webui.js';
import {ContainersSettingsHandler, ContainersSettingsUIReceiver, Icon} from '../containers.mojom-webui.js';
import {loadTimeData} from '../i18n_setup.js';

import {getTemplate} from './containers_page.html.js';

// The colors that containers store, and the tab group colors they're shown
// in. Keep in sync with kContainerBackgroundColors in
// //brave/components/containers/core/browser/default_containers_list.h.
const COLORS = new Map<number, {color: Color, label: string}>([
  [0x5f6368, {color: Color.kGrey, label: 'containersColorGrey'}],
  [0x5578f4, {color: Color.kBlue, label: 'containersColorBlue'}],
  [0xd93025, {color: Color.kRed, label: 'containersColorRed'}],
  [0xf9ab00, {color: Color.kYellow, label: 'containersColorYellow'}],
  [0x188038, {color: Color.kGreen, label: 'containersColorGreen'}],
  [0xd01884, {color: Color.kPink, label: 'containersColorPink'}],
  [0xa142f4, {color: Color.kPurple, label: 'containersColorPurple'}],
  [0x007b83, {color: Color.kCyan, label: 'containersColorCyan'}],
  [0xfa903e, {color: Color.kOrange, label: 'containersColorOrange'}],
]);

// Keep in sync with GetVectorIconFromIconType() in
// //brave/browser/ui/containers/containers_icon_generator.cc.
const ICONS = new Map<Icon, {icon: string, label: string}>([
  [
    Icon.kPersonal,
    {icon: 'settings20:account-circle', label: 'containersIconPersonal'}
  ],
  [Icon.kWork, {icon: 'settings20:work', label: 'containersIconWork'}],
  [
    Icon.kShopping,
    {icon: 'settings20:shopping-bag', label: 'containersIconShopping'}
  ],
  [Icon.kSocial, {icon: 'containers:group', label: 'containersIconSocial'}],
  [Icon.kEvents, {icon: 'cr:schedule', label: 'containersIconEvents'}],
  [
    Icon.kBanking,
    {icon: 'settings20:credit-card', label: 'containersIconBanking'}
  ],
  [Icon.kStar, {icon: 'containers:star', label: 'containersIconStar'}],
  [Icon.kTravel, {icon: 'containers:flight', label: 'containersIconTravel'}],
  [
    Icon.kSchool,
    {icon: 'settings20:lightbulb-2', label: 'containersIconSchool'}
  ],
  [
    Icon.kPrivate,
    {icon: 'settings20:incognito', label: 'containersIconPrivate'}
  ],
  [
    Icon.kMessaging,
    {icon: 'containers:mail', label: 'containersIconMessaging'}
  ],
]);

// Values of the "open new tabs in" menu.
const NO_CONTAINER = 'none';
const TEMPORARY_CONTAINER = 'temporary';
const CONTAINER_PREFIX = 'container:';

// Like tab groups, containers are shown in colors that follow the theme.
function toCssColor(color: number): string {
  return getTabGroupColorVar(
      COLORS.get(color & 0xffffff)?.color ?? Color.kGrey,
      loadTimeData.getBoolean('useTabGroupColorRefresh'));
}

const ENABLED_PREF = 'helium.containers.enabled';

interface EditedContainer {
  id: string;
  name: string;
  icon: Icon;
  color: number;
}

const SettingsContainersPageElementBase =
    PrefServiceObserverMixin(PolymerElement);

export class SettingsContainersPageElement extends
    SettingsContainersPageElementBase {
  static get is() {
    return 'settings-containers-page';
  }

  static get template() {
    return getTemplate();
  }

  static get properties() {
    return {
      enabledPref_: Object,
      containers_: {
        type: Array,
        value: () => [],
      },
      newTabTarget_: {
        type: String,
        value: NO_CONTAINER,
      },
      edited_: {
        type: Object,
        value: null,
      },
      removed_: {
        type: Object,
        value: null,
      },
      colors_: {
        type: Array,
        value: () => [...COLORS.keys()],
      },
      icons_: {
        type: Array,
        value: () => [...ICONS.keys()],
      },
    };
  }

  declare private enabledPref_: chrome.settingsPrivate.PrefObject<boolean>;
  declare private containers_: Container[];
  declare private newTabTarget_: string;
  declare private edited_: EditedContainer|null;
  declare private removed_: Container|null;
  declare private colors_: number[];
  declare private icons_: Icon[];

  private handler_ = ContainersSettingsHandler.getRemote();
  private uiReceiver_ = new ContainersSettingsUIReceiver({
    onContainersChanged: (containers: Container[]) => {
      this.containers_ = containers;
      this.syncNewTabTargetSelect_();
    },
    onNewTabTargetChanged:
        (target: NewTabTarget|null) => {
          this.setNewTabTarget_(target);
        },
  });

  override async connectedCallback() {
    super.connectedCallback();
    this.mirrorPref(ENABLED_PREF, 'enabledPref_');
    this.handler_.bindUI(this.uiReceiver_.$.bindNewPipeAndPassRemote());

    this.containers_ = (await this.handler_.getContainers()).containers;
    this.setNewTabTarget_((await this.handler_.getNewTabTarget()).target);
  }

  private setNewTabTarget_(target: NewTabTarget|null) {
    if (target?.containerId) {
      this.newTabTarget_ = CONTAINER_PREFIX + target.containerId;
    } else if (target?.temporaryContainer) {
      this.newTabTarget_ = TEMPORARY_CONTAINER;
    } else {
      this.newTabTarget_ = NO_CONTAINER;
    }

    this.syncNewTabTargetSelect_();
  }

  // The select's options are stamped from containers_, so its value can only
  // be set once they're rendered.
  protected syncNewTabTargetSelect_() {
    requestAnimationFrame(() => {
      const select =
          this.shadowRoot!.querySelector<HTMLSelectElement>('#newTabTarget');

      if (select) {
        select.value = this.newTabTarget_;
      }
    });
  }

  protected async onNewTabTargetChange_(e: Event) {
    const value = (e.target as HTMLSelectElement).value;
    let target: NewTabTarget|null = null;
    if (value === TEMPORARY_CONTAINER) {
      target = {temporaryContainer: true};
    } else if (value.startsWith(CONTAINER_PREFIX)) {
      target = {containerId: value.substring(CONTAINER_PREFIX.length)};
    }

    this.newTabTarget_ = value;

    if ((await this.handler_.setNewTabTarget(target)).error) {
      this.setNewTabTarget_((await this.handler_.getNewTabTarget()).target);
    }
  }

  protected isTemporaryTarget_(target: string): boolean {
    return target === TEMPORARY_CONTAINER;
  }

  protected getNewTabTargetValue_(container: Container): string {
    return CONTAINER_PREFIX + container.id;
  }

  protected getIcon_(icon: Icon): string {
    return (ICONS.get(icon) || ICONS.get(Icon.kDefault)!).icon;
  }

  protected getIconLabel_(icon: Icon): string {
    return loadTimeData.getString(ICONS.get(icon)!.label);
  }

  protected getColorLabel_(color: number): string {
    return loadTimeData.getString(COLORS.get(color)!.label);
  }

  protected getContainerIconStyle_(container: Container): string {
    return `color: ${toCssColor(container.backgroundColor.value)}`;
  }

  // Colors the swatch and the ring of the selected one.
  protected getColorStyle_(color: number): string {
    return `--swatch-color: ${toCssColor(color)}`;
  }

  protected getIconChoiceStyle_(icon: Icon, edited: EditedContainer|null):
      string {
    return edited?.icon === icon ? `color: ${toCssColor(edited.color)}` : '';
  }

  protected getEditedIconStyle_(edited: EditedContainer|null): string {
    return edited ? `color: ${toCssColor(edited.color)}` : '';
  }

  protected isColorSelected_(color: number, edited: EditedContainer|null):
      string {
    return String(!!edited && (edited.color & 0xffffff) === (color & 0xffffff));
  }

  protected isIconSelected_(icon: Icon, edited: EditedContainer|null): string {
    return String(!!edited && edited.icon === icon);
  }

  protected getEditDialogTitle_(edited: EditedContainer|null): string {
    return loadTimeData.getString(
        edited?.id ? 'containersEditTitle' : 'containersAddTitle');
  }

  protected getRemoveDialogTitle_(removed: Container|null): string {
    return removed ?
        loadTimeData.getStringF('containersRemoveTitle', removed.name) :
        '';
  }

  protected getEditLabel_(container: Container): string {
    return loadTimeData.getStringF('containersEditLabel', container.name);
  }

  protected getRemoveLabel_(container: Container): string {
    return loadTimeData.getStringF('containersRemoveLabel', container.name);
  }

  protected canSave_(edited: EditedContainer|null): boolean {
    return !!edited && edited.name.trim().length > 0;
  }

  protected onAddClick_() {
    // Suggest the first color that's not taken yet, leaving grey for last as
    // it looks like no color.
    const used =
        new Set(this.containers_.map(c => c.backgroundColor.value & 0xffffff));
    const [grey, ...colors] = COLORS.keys();
    this.edited_ = {
      id: '',
      name: '',
      icon: Icon.kDefault,
      color: [...colors, grey].find(c => !used.has(c)) ?? colors[0],
    };
  }

  protected onEditClick_(e: {model: {item: Container}}) {
    const container = e.model.item;
    this.edited_ = {
      id: container.id,
      name: container.name,
      icon: container.icon,
      color: container.backgroundColor.value & 0xffffff,
    };
  }

  protected onNameInput_(e: Event) {
    this.edited_ = {
      ...this.edited_!,
      name: (e.target as HTMLInputElement).value
    };
  }

  protected onColorClick_(e: {model: {item: number}}) {
    this.edited_ = {...this.edited_!, color: e.model.item};
  }

  protected onIconClick_(e: {model: {item: Icon}}) {
    this.edited_ = {...this.edited_!, icon: e.model.item};
  }

  protected onSaveClick_() {
    const edited = this.edited_;
    if (!edited || !this.canSave_(edited)) {
      return;
    }

    // The dialog's close event comes later, so a second click would save the
    // same container again without this.
    this.edited_ = null;
    this.closeDialog_('#editDialog');

    const container: Container = {
      id: edited.id,
      name: edited.name.trim(),
      icon: edited.icon,
      backgroundColor: {value: (0xff000000 | edited.color) >>> 0},
    };

    if (edited.id) {
      this.handler_.updateContainer(container);
    } else {
      this.handler_.addContainer(container);
    }
  }

  protected onRemoveClick_(e: {model: {item: Container}}) {
    this.removed_ = e.model.item;
  }

  protected onRemoveConfirm_() {
    const removed = this.removed_;
    if (!removed) {
      return;
    }

    this.removed_ = null;
    this.closeDialog_('#removeDialog');
    this.handler_.removeContainer(removed.id);
  }

  protected onCancelClick_(e: Event) {
    const dialog = (e.target as HTMLElement).closest('cr-dialog');
    dialog?.cancel();
  }

  protected onEditDialogClose_() {
    this.edited_ = null;
  }

  protected onRemoveDialogClose_() {
    this.removed_ = null;
  }

  private closeDialog_(selector: string) {
    this.shadowRoot!.querySelector<CrDialogElement>(selector)?.close();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-containers-page': SettingsContainersPageElement;
  }
}

customElements.define(
    SettingsContainersPageElement.is, SettingsContainersPageElement);
