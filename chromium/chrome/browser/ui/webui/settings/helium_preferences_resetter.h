// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_SETTINGS_HELIUM_PREFERENCES_RESETTER_H_
#define CHROME_BROWSER_UI_WEBUI_SETTINGS_HELIUM_PREFERENCES_RESETTER_H_

#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "build/build_config.h"
#include "chrome/browser/ui/layout_constants.h"

class PrefService;
class Profile;

namespace settings {

struct ResetPreferencesOptions {
  bool include_shared_settings = false;
  bool restore_disabled_helium_services = false;
  bool reset_site_permissions = false;
};

struct ResetPreferencesResult {
  bool needs_restart = false;
};

// Restores browser preferences for a profile without deleting user data such as
// cookies, logins, extensions, pinned tabs, bookmarks, history, saved
// passwords, container lists/storage, or Private Sync configuration.
//
// Shared local_state settings, disabled Helium services, and per-site
// permissions/exceptions are only reset when explicitly opted into via
// ResetPreferencesOptions.
class HeliumPreferencesResetter {
 public:
  struct RestartBaseline {
    HeliumUiDensity ui_density = HeliumUiDensity::kDefault;
    bool hardware_acceleration_enabled = true;
#if BUILDFLAG(IS_WIN)
    bool process_isolation_enabled = false;
    std::string application_locale;
    std::string default_application_locale;
#endif
  };

  explicit HeliumPreferencesResetter(Profile* profile);
  HeliumPreferencesResetter(Profile* profile,
                            PrefService* local_state,
                            std::optional<RestartBaseline> restart_baseline);
  HeliumPreferencesResetter(const HeliumPreferencesResetter&) = delete;
  HeliumPreferencesResetter& operator=(const HeliumPreferencesResetter&) =
      delete;
  ~HeliumPreferencesResetter();

  bool IsActive() const;

  // Resets browser preferences according to |options| and invokes |callback|
  // upon completion. Must not be called while another reset is already active.
  void ResetPreferences(
      const ResetPreferencesOptions& options,
      base::OnceCallback<void(ResetPreferencesResult)> callback);

  // Returns the local_state preference names that require a browser restart
  // when their post-reset value differs from the running session's startup
  // value.
  static std::vector<const char*> GetRestartRequiringLocalStatePrefs();

  // Prunes any previously tracked restart-requiring preferences whose current
  // value now matches the running session's startup value, and returns whether
  // a restart is still needed as a result of a preferences reset.
  static bool NeedsRestart(PrefService* local_state,
                           const RestartBaseline* baseline = nullptr);

  // Returns true while shared local_state preferences are mid-reset and the
  // pending restart set has not been updated yet.
  static bool IsUpdatingSharedPrefs();

  // Registers a callback notified whenever a shared preferences reset updates
  // the process-wide pending restart state.
  static base::CallbackListSubscription RegisterPendingRestartStateCallback(
      base::RepeatingClosure callback);

  static void ResetPendingRestartStateForTesting();

 private:
  void ResetProfilePreferences(const ResetPreferencesOptions& options);
  void ResetDefaultContentSettings();
  void ResetSitePermissionsAndExceptions();
  void ResetSharedLocalStatePreferences(const ResetPreferencesOptions& options);
  void ResetDefaultSearchEngine();
  void OnTemplateURLServiceLoaded();
  void FinishReset();
  PrefService* GetLocalState() const;

  const raw_ptr<Profile> profile_;
  const raw_ptr<PrefService> local_state_override_;
  const std::optional<RestartBaseline> restart_baseline_override_;

  bool active_ = false;
  base::OnceCallback<void(ResetPreferencesResult)> callback_;
  base::CallbackListSubscription template_url_service_subscription_;

  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<HeliumPreferencesResetter> weak_ptr_factory_{this};
};

}  // namespace settings

#endif  // CHROME_BROWSER_UI_WEBUI_SETTINGS_HELIUM_PREFERENCES_RESETTER_H_
