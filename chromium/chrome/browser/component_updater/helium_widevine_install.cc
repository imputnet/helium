// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/component_updater/helium_widevine_install.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/component_updater/widevine_cdm_component_installer.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/pref_names.h"
#include "components/component_updater/component_updater_service.h"
#include "components/prefs/pref_service.h"
#include "components/update_client/cancellation.h"
#include "components/update_client/update_client_errors.h"
#include "content/public/browser/browser_thread.h"

namespace component_updater {

namespace {

struct WidevineInstall {
  bool registering = false;
  bool activating = false;
  bool ready = false;

  // True while the component's files are being deleted.
  bool cleaning = false;

  // Set once the user removes Widevine. The CDM registry cannot forget it, so
  // this overrides what is registered until it is installed again.
  bool removed = false;

  // Activates the component on disk again, if its last activation failed.
  base::RepeatingCallback<void(int)> activate;

  // Bumped on uninstall, so an activation that began earlier is ignored.
  int generation = 0;

  // The first CDM given to the registry, which keeps using it.
  base::FilePath registered_path;

  // Set once a removal has deleted that CDM and another one replaced it.
  bool needs_relaunch = false;

  std::vector<base::OnceCallback<void(bool)>> waiters;
  std::vector<base::OnceCallback<void(bool)>> checks;
};

WidevineInstall& InstallState() {
  CHECK_CURRENTLY_ON(content::BrowserThread::UI);
  static base::NoDestructor<WidevineInstall> state;
  return *state;
}

void FinishInstall(bool ready) {
  auto& state = InstallState();

  // Consent may have been withdrawn while the CDM was being activated.
  ready = ready && HasWidevineConsent();

  state.activating = false;
  state.ready = ready;
  if (ready) {
    state.removed = false;
  }

  for (auto& callback : std::exchange(state.waiters, {})) {
    std::move(callback).Run(ready);
  }
}

bool IsInstalled(const WidevineInstall& state) {
  return !state.removed && (state.ready || state.activating);
}

void Activate() {
  auto& state = InstallState();
  state.activating = true;
  state.activate.Run(state.generation);
}

// Without consent, nothing in the Widevine directory may be used: sideloaded
// CDMs aren't supported, and a removed install leaves only leftovers. Deleting
// the whole directory also removes the Linux hint file that would load a CDM
// at startup.
void RemoveInstalledFiles() {
  auto& state = InstallState();
  base::FilePath dir;
  if (state.cleaning ||
      !base::PathService::Get(chrome::DIR_COMPONENT_UPDATED_WIDEVINE_CDM,
                              &dir)) {
    return;
  }

  // Windows keeps retrying a failed deletion after the first attempt, and the
  // directory may only be reused once the deletion reports back.
  state.cleaning = true;
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::GetDeletePathRecursivelyCallback(
          dir, base::IgnoreArgs<bool>(
                   base::BindOnce(&widevine_install::OnUninstalled))));
}

// Drops the install, stops any download and unregisters the component. Its
// files are deleted once an update past the point of cancelling has finished,
// and nothing is installed again until then.
void Uninstall(ComponentUpdateService* service) {
  auto& state = InstallState();
  state.activate.Reset();
  ++state.generation;
  FinishInstall(false);

  service->Cancel(kWidevineComponentId,
                  update_client::CancelMode::kDeletePartialDownload);
  if (service->UnregisterComponent(kWidevineComponentId)) {
    state.cleaning = true;
  }
}

}  // namespace

// Befriended by OnDemandUpdater, which keeps on-demand updates private.
class HeliumWidevineInstaller {
 public:
  static void DownloadIfNeeded(ComponentUpdateService* service) {
    auto& state = InstallState();
    if (state.waiters.empty() || state.activating) {
      return;
    }

    if (!HasWidevineConsent()) {
      FinishInstall(false);
      return;
    }

    // An update that is already running queues this one behind it.
    service->GetOnDemandUpdater().OnDemandUpdate(
        kWidevineComponentId, OnDemandUpdater::Priority::FOREGROUND,
        base::BindOnce(&HeliumWidevineInstaller::OnUpdated,
                       state.generation));
  }

 private:
  static void OnUpdated(int generation, update_client::Error error) {
    // A cancelled update still reports back after Widevine was removed.
    auto& state = InstallState();
    if (generation != state.generation) {
      return;
    }

    // ComponentReady() starts activation before the update finishes. Only
    // report success after CDM registration or writing the Linux hint.
    if (state.activating || state.ready) {
      return;
    }

    // An up-to-date component is not installed again, so one whose
    // activation failed has to be activated from here.
    if (state.activate && HasWidevineConsent()) {
      Activate();
      return;
    }

    FinishInstall(false);
  }
};

void EnsureWidevineInstalled(ComponentUpdateService* service,
                             base::OnceCallback<void(bool)> done) {
  auto& state = InstallState();
  if (!HasWidevineConsent()) {
    std::move(done).Run(false);
    return;
  }

  if (state.ready) {
    std::move(done).Run(true);
    return;
  }

  state.waiters.push_back(std::move(done));
  if (state.waiters.size() > 1 || state.registering || state.activating ||
      state.cleaning) {
    return;
  }

  if (std::ranges::contains(service->GetComponentIDs(), kWidevineComponentId)) {
    HeliumWidevineInstaller::DownloadIfNeeded(service);
  } else {
    RegisterWidevineCdmComponent(service);
  }
}

void CheckWidevineInstalled(base::OnceCallback<void(bool)> done) {
  auto& state = InstallState();
  if (state.registering) {
    state.checks.push_back(std::move(done));
    return;
  }

  std::move(done).Run(IsInstalled(state));
}

bool HasWidevineConsent() {
  return g_browser_process && g_browser_process->local_state() &&
         g_browser_process->local_state()->GetBoolean(
             prefs::kHeliumWidevineConsent);
}

void GrantWidevineConsent() {
  g_browser_process->local_state()->SetBoolean(prefs::kHeliumWidevineConsent,
                                               true);
}

bool IsWidevineReady() {
  return InstallState().ready;
}

void RemoveWidevine(ComponentUpdateService* service) {
  g_browser_process->local_state()->SetBoolean(prefs::kHeliumWidevineConsent,
                                               false);
  InstallState().removed = true;
  Uninstall(service);
}

bool IsWidevineRemoved() {
  return InstallState().removed || IsWidevineRelaunchNeeded();
}

bool IsWidevineRelaunchNeeded() {
  return InstallState().needs_relaunch;
}

namespace widevine_install {

bool StartRegistration() {
  auto& state = InstallState();
  if (state.registering) {
    return false;
  }

  if (!HasWidevineConsent()) {
    RemoveInstalledFiles();
    return false;
  }

  state.registering = true;
  return true;
}

void OnRegistered(ComponentUpdateService* service) {
  auto& state = InstallState();
  state.registering = false;

  const bool installed = IsInstalled(state);
  for (auto& check : std::exchange(state.checks, {})) {
    std::move(check).Run(installed);
  }

  // Consent may have been withdrawn while registration was under way.
  if (!HasWidevineConsent()) {
    Uninstall(service);
  }

  HeliumWidevineInstaller::DownloadIfNeeded(service);
}

update_client::InstallerAttributes GetInstallerAttributes() {
  if (!HasWidevineConsent()) {
    return {};
  }

  return {{"_consent", "1"}};
}

void OnComponentReady(base::RepeatingCallback<void(int generation)> activate) {
  auto& state = InstallState();

  // The component was unregistered and its files are about to be deleted.
  if (state.cleaning) {
    return;
  }

  state.activate = std::move(activate);
  Activate();
}

bool IsCurrentActivation(int generation) {
  return generation == InstallState().generation;
}

void OnCdmRegistered(const base::FilePath& cdm_path) {
  auto& state = InstallState();
  if (state.registered_path.empty()) {
    state.registered_path = cdm_path;
  } else if (state.removed && state.registered_path != cdm_path) {
    state.needs_relaunch = true;
  }
}

void OnActivated(int generation, bool ready) {
  if (IsCurrentActivation(generation)) {
    FinishInstall(ready);
  }
}

void OnUninstalled() {
  auto& state = InstallState();
  state.cleaning = false;

  if (state.waiters.empty()) {
    return;
  }

  // The user agreed to install Widevine while the files were deleted.
  if (HasWidevineConsent() && g_browser_process->component_updater()) {
    RegisterWidevineCdmComponent(g_browser_process->component_updater());
  } else {
    FinishInstall(false);
  }
}

}  // namespace widevine_install

}  // namespace component_updater
