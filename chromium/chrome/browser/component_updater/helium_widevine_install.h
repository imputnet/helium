// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_COMPONENT_UPDATER_HELIUM_WIDEVINE_INSTALL_H_
#define CHROME_BROWSER_COMPONENT_UPDATER_HELIUM_WIDEVINE_INSTALL_H_

#include "base/functional/callback_forward.h"
#include "components/update_client/update_client.h"

namespace base {
class FilePath;
}  // namespace base

// Installs the Widevine component on demand, once the user has agreed to it.
// Everything here runs on the UI sequence.
namespace component_updater {

class ComponentUpdateService;

// The ID of the component that widevine_cdm_component_installer.cc
// registers, derived from its kWidevineSha2Hash.
inline constexpr char kWidevineComponentId[] =
    "oimompecagnajdejgnnjijobebaeigek";

// Registers and downloads Widevine if needed, then runs `done` with whether
// the CDM is ready. On Linux, that means its hint file is written and it loads
// after a relaunch. Concurrent callers share one install. `done` may run
// synchronously.
void EnsureWidevineInstalled(ComponentUpdateService* service,
                             base::OnceCallback<void(bool)> done);

// Reports whether the CDM is installed, once any pending registration settles.
// A component that still lacks the required consent counts as missing. `done`
// may run synchronously.
void CheckWidevineInstalled(base::OnceCallback<void(bool)> done);

// Whether the user has agreed to download and use Widevine.
bool HasWidevineConsent();

// Records that the user agreed to download and use Widevine.
void GrantWidevineConsent();

// True once the CDM is installed and usable, without waiting for registration.
bool IsWidevineReady();

// Withdraws the user's consent, stops updating the CDM and deletes it. The
// running browser cannot unload a CDM, so IsWidevineRemoved() reports it as
// gone until it is installed again, or until a relaunch if the new CDM isn't
// the one the browser has registered.
void RemoveWidevine(ComponentUpdateService* service);
bool IsWidevineRemoved();

// True if the CDM installed after a removal is not the one the running
// browser has registered, so that it only loads after a relaunch.
bool IsWidevineRelaunchNeeded();

// Hooks for the installer policy in widevine_cdm_component_installer.cc.
namespace widevine_install {

// Returns false if the component must not register: either it is already
// registering, or the user has not agreed to install Widevine, in which case
// the Widevine directory is deleted.
bool StartRegistration();

// Called once the component is registered. Answers pending install checks and
// starts a requested download, or unregisters the component if consent was
// withdrawn meanwhile.
void OnRegistered(ComponentUpdateService* service);

// Installer attributes for Widevine update checks. Helium's component server
// only serves Widevine to checks that say the user agreed to install it.
update_client::InstallerAttributes GetInstallerAttributes();

// Called with a compatible component on disk. `activate` makes the CDM usable
// and reports back through OnActivated() with the `generation` it was given.
// It runs again if an on-demand update finds the component up to date after
// a failed activation.
void OnComponentReady(base::RepeatingCallback<void(int generation)> activate);

// False if Widevine was removed after the activation with `generation` began.
bool IsCurrentActivation(int generation);

// Called before OnActivated() once the CDM at `cdm_path` is registered with
// the browser, to detect a CDM that only loads after a relaunch.
void OnCdmRegistered(const base::FilePath& cdm_path);

// Finishes the activation with `generation`, unless it is no longer current.
void OnActivated(int generation, bool ready);

// Called on the UI thread once the component's files are deleted, after it is
// unregistered or when it starts without consent.
void OnUninstalled();

}  // namespace widevine_install

}  // namespace component_updater

#endif  // CHROME_BROWSER_COMPONENT_UPDATER_HELIUM_WIDEVINE_INSTALL_H_
