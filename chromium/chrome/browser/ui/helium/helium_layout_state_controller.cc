// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/helium/helium_layout_state_controller.h"

#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"

DEFINE_USER_DATA(HeliumLayoutStateController);

HeliumLayoutStateController::HeliumLayoutStateController(
    BrowserWindowInterface* browser_window,
    PrefService* pref_service)
    : pref_service_(pref_service),
      scoped_unowned_user_data_(browser_window->GetUnownedUserDataHost(),
                                *this) {
  pref_change_registrar_.Init(pref_service_);

  pref_change_registrar_.AddMultiple(
      {prefs::kHeliumLayout, prefs::kHeliumZenMode,
       prefs::kHeliumSidebarToolbar},
      base::BindRepeating(&HeliumLayoutStateController::NotifyStateChanged,
                          base::Unretained(this)));
}

HeliumLayoutStateController::~HeliumLayoutStateController() = default;

// static
HeliumLayoutStateController* HeliumLayoutStateController::From(
    BrowserWindowInterface* browser_window) {
  return Get(browser_window->GetUnownedUserDataHost());
}

bool HeliumLayoutStateController::IsClassicLayout() const {
  return GetBrowserLayout() == HeliumLayoutType::kClassic;
}

bool HeliumLayoutStateController::IsCompactLayout() const {
  return GetBrowserLayout() == HeliumLayoutType::kCompact;
}

bool HeliumLayoutStateController::IsVerticalLayout() const {
  return GetBrowserLayout() == HeliumLayoutType::kVertical;
}

bool HeliumLayoutStateController::IsDynamicLayout() const {
  return GetBrowserLayout() == HeliumLayoutType::kDynamic;
}

bool HeliumLayoutStateController::IsZenModeEnabled() const {
  return pref_service_->GetBoolean(prefs::kHeliumZenMode);
}

bool HeliumLayoutStateController::IsSidebarToolbarEnabled() const {
  return pref_service_->GetBoolean(prefs::kHeliumSidebarToolbar);
}

void HeliumLayoutStateController::SetBrowserLayout(HeliumLayoutType layout) {
  pref_service_->SetInteger(prefs::kHeliumLayout, std::to_underlying(layout));
}

HeliumLayoutType HeliumLayoutStateController::GetBrowserLayout() const {
  int layout_value = pref_service_->GetInteger(prefs::kHeliumLayout);

  if (layout_value < std::to_underlying(HeliumLayoutType::kClassic) ||
      layout_value > std::to_underlying(HeliumLayoutType::kMaxValue)) {
    return HeliumLayoutType::kClassic;
  }

  return static_cast<HeliumLayoutType>(layout_value);
}

base::CallbackListSubscription
HeliumLayoutStateController::RegisterOnStateChanged(
    StateChangedCallback callback) {
  return on_state_changed_callback_list_.Add(std::move(callback));
}

void HeliumLayoutStateController::NotifyStateChanged() {
  on_state_changed_callback_list_.Notify(this);
}
