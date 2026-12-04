// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/extensions/api/debugger/extension_debugger_warning_status.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"

namespace extensions {

namespace {

// Profile uses this object's address to identify the stored status. The
// integer value itself is never read.
int kExtensionDebuggerWarningStatusKey;

// Matches ExtensionDevToolsInfoBarDelegate::kAutoCloseDelay
constexpr base::TimeDelta kAutoCloseDelay = base::Seconds(5);

}  // namespace

struct ExtensionDebuggerWarningStatus::ExtensionEntry {
  ExtensionEntry(ExtensionDebuggerWarningStatus* owner,
                 const ExtensionId& extension_id,
                 std::u16string extension_name)
      : extension_name(std::move(extension_name)) {
    stop_callbacks.set_removal_callback(base::BindRepeating(
        &ExtensionDebuggerWarningStatus::OnClientRemoved,
        base::Unretained(owner), extension_id));
  }

  std::u16string extension_name;
  base::OnceClosureList stop_callbacks;
  base::OneShotTimer autoclose_timer;
};

ExtensionDebuggerWarningStatus::ExtensionDebuggerWarningStatus() = default;

ExtensionDebuggerWarningStatus::~ExtensionDebuggerWarningStatus() = default;

// static
ExtensionDebuggerWarningStatus& ExtensionDebuggerWarningStatus::Get(
    Profile& profile) {
  auto* status = static_cast<ExtensionDebuggerWarningStatus*>(
      profile.GetUserData(&kExtensionDebuggerWarningStatusKey));
  if (!status) {
    auto new_status = std::make_unique<ExtensionDebuggerWarningStatus>();
    status = new_status.get();
    profile.SetUserData(&kExtensionDebuggerWarningStatusKey,
                        std::move(new_status));
  }
  return *status;
}

base::CallbackListSubscription ExtensionDebuggerWarningStatus::RegisterClient(
    const ExtensionId& extension_id,
    const std::string& extension_name,
    base::OnceClosure stop_callback) {
  std::u16string display_name = base::UTF8ToUTF16(extension_name);
  auto [it, inserted] = entries_.try_emplace(extension_id);
  if (inserted) {
    it->second = std::make_unique<ExtensionEntry>(
        this, extension_id, std::move(display_name));
  } else {
    it->second->autoclose_timer.Stop();
    it->second->extension_name = std::move(display_name);
  }

  base::CallbackListSubscription subscription =
      it->second->stop_callbacks.Add(std::move(stop_callback));

  if (inserted) {
    status_changed_callbacks_.Notify();
  }
  return subscription;
}

base::CallbackListSubscription
ExtensionDebuggerWarningStatus::AddStatusChangedCallback(
    base::RepeatingClosure state_changed_callback) {
  return status_changed_callbacks_.Add(std::move(state_changed_callback));
}

bool ExtensionDebuggerWarningStatus::HasExtensions() const {
  return !entries_.empty();
}

std::vector<ExtensionDebuggerWarningStatus::ExtensionInfo>
ExtensionDebuggerWarningStatus::GetExtensions() const {
  std::vector<ExtensionInfo> result;
  for (const auto& [extension_id, entry] : entries_) {
    result.push_back({extension_id, entry->extension_name});
  }
  return result;
}

void ExtensionDebuggerWarningStatus::StopExtension(
    const ExtensionId& extension_id) {
  const auto it = entries_.find(extension_id);
  if (it != entries_.end()) {
    it->second->stop_callbacks.Notify();
    entries_.erase(it);
    status_changed_callbacks_.Notify();
  }
}

void ExtensionDebuggerWarningStatus::OnClientRemoved(
    const ExtensionId& extension_id) {
  const auto it = entries_.find(extension_id);
  if (it == entries_.end() || !it->second->stop_callbacks.empty()) {
    return;
  }

  it->second->autoclose_timer.Start(
      FROM_HERE, kAutoCloseDelay,
      base::BindOnce(&ExtensionDebuggerWarningStatus::OnAutocloseTimer,
                     base::Unretained(this), extension_id));
}

void ExtensionDebuggerWarningStatus::OnAutocloseTimer(
    const ExtensionId& extension_id) {
  const auto it = entries_.find(extension_id);
  if (it == entries_.end() || !it->second->stop_callbacks.empty()) {
    return;
  }

  entries_.erase(it);
  status_changed_callbacks_.Notify();
}

}  // namespace extensions
