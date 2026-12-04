// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/win/winsparkle_glue.h"

#include <windows.h>

#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/base_paths.h"
#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/version.h"
#include "base/version_info/version_info.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/webui/help/version_updater.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/install_static/install_util.h"
#include "chrome/installer/util/helper.h"
#include "chrome/installer/util/util_constants.h"
#include "components/helium_services/helium_services_helpers.h"
#include "components/helium_services/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/web_contents.h"
#include "third_party/winsparkle/include/winsparkle.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

namespace helium {

namespace {

std::atomic<bool> g_nearly_updated{false};

void DisableUpdatesForUnsupportedInstallation();

bool IsSupportedInstallation() {
  base::FilePath exe;
  base::FilePath module_dir;
  return base::PathService::Get(base::FILE_EXE, &exe) &&
         base::PathService::Get(base::DIR_MODULE, &module_dir) &&
         installer::CanUpdateInstallation(
             exe, module_dir,
             base::Version(version_info::GetHeliumVersionNumber()),
             install_static::IsSystemInstall());
}

std::wstring& PendingSystemPayload() {
  static base::NoDestructor<std::wstring> path;
  return *path;
}
std::wstring& PendingSystemSignature() {
  static base::NoDestructor<std::wstring> sig;
  return *sig;
}

bool HasPendingUpdateSwap() {
  base::FilePath dir;
  if (!base::PathService::Get(base::DIR_EXE, &dir)) {
    return false;
  }
  const base::FilePath new_exe = dir.Append(installer::kChromeNewExe);
  return ::GetFileAttributesW(new_exe.value().c_str()) !=
         INVALID_FILE_ATTRIBUTES;
}

base::FilePath SystemUpdateMarkerPath() {
  base::FilePath dir;
  if (!base::PathService::Get(chrome::DIR_USER_DATA, &dir)) {
    return base::FilePath();
  }
  return dir.Append(FILE_PATH_LITERAL("PendingSystemUpdate"));
}

std::string SessionToken() {
  return base::NumberToString(base::Process::Current()
                                  .CreationTime()
                                  .ToDeltaSinceWindowsEpoch()
                                  .InMicroseconds());
}

void MarkSystemUpdatePending() {
  const base::FilePath path = SystemUpdateMarkerPath();
  if (!path.empty()) {
    base::WriteFile(path, SessionToken());
  }
}

void ClearStaleSystemUpdateMarker() {
  const base::FilePath path = SystemUpdateMarkerPath();
  std::string token;
  if (!path.empty() && base::ReadFileToString(path, &token) &&
      token != SessionToken()) {
    base::DeleteFile(path);
  }
}

bool RunPerUserInstallerWait(const std::wstring& installer_path) {
  base::CommandLine command_line{base::FilePath(installer_path)};
  command_line.AppendSwitch("do-not-launch-chrome");
  base::Process process =
      base::LaunchProcess(command_line, base::LaunchOptions());
  if (!process.IsValid()) {
    LOG(ERROR) << "WinSparkle: failed to launch per-user update installer";
    return false;
  }

  int exit_code = -1;
  if (!process.WaitForExit(&exit_code) || exit_code != 0) {
    LOG(ERROR) << "WinSparkle: per-user installer failed, exit code "
               << exit_code;
    return false;
  }
  return true;
}

// Maps WinSparkle's status callbacks onto VersionUpdater::Status.
class WinSparkleStatusBroadcaster {
 public:
  using StatusCallbackList = base::RepeatingCallbackList<
      void(VersionUpdater::Status, int progress, const std::u16string&)>;

  static WinSparkleStatusBroadcaster& GetInstance() {
    static base::NoDestructor<WinSparkleStatusBroadcaster> instance;
    return *instance;
  }

  base::CallbackListSubscription Subscribe(
      StatusCallbackList::CallbackType callback) {
    return callbacks_.Add(std::move(callback));
  }

  void Notify(VersionUpdater::Status status,
              int progress,
              const std::u16string& message) {
    DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
    callbacks_.Notify(status, progress, message);
  }

 private:
  StatusCallbackList callbacks_;
};

void PostStatus(VersionUpdater::Status status,
                int progress = 0,
                const std::u16string& message = std::u16string()) {
  content::GetUIThreadTaskRunner({})->PostTask(
      FROM_HERE,
      base::BindOnce(
          &WinSparkleStatusBroadcaster::Notify,
          base::Unretained(&WinSparkleStatusBroadcaster::GetInstance()), status,
          progress, message));
}

// WinSparkle C callbacks
void __cdecl OnDidFindUpdate() {
  PostStatus(VersionUpdater::UPDATING);
}

void __cdecl OnDidNotFindUpdate() {
  PostStatus(VersionUpdater::UPDATED);
}

void __cdecl OnUpdateError() {
  char buf[512] = {};
  win_sparkle_get_last_error_message(buf, sizeof(buf));
  const std::string message(buf);
  LOG(ERROR) << "WinSparkle update error: "
             << (message.empty() ? "(no detail)" : message.c_str());
  if (message.empty()) {
    PostStatus(VersionUpdater::FAILED);
  } else {
    PostStatus(VersionUpdater::FAILED, /*progress=*/0,
               base::UTF8ToUTF16(message));
  }
}

void __cdecl OnDownloadProgress(size_t downloaded, size_t total) {
  size_t percent = 0;
  if (total > 0) {
    percent = std::clamp<size_t>(downloaded * 100 / total, 0, 100);
  }
  PostStatus(VersionUpdater::UPDATING, static_cast<int>(percent));
}

void StorePendingSystemUpdate(const std::wstring& payload,
                              const std::wstring& signature) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  PendingSystemPayload() = payload;
  PendingSystemSignature() = signature;
  g_nearly_updated.store(true, std::memory_order_release);
  WinSparkleStatusBroadcaster::GetInstance().Notify(
      VersionUpdater::NEARLY_UPDATED, /*progress=*/0, std::u16string());
}

// Invoked by WinSparkle once the update payload is downloaded and verified.
// Returning 1 tells WinSparkle we handled installation and it must not relaunch
// the app; the new version is applied on the next relaunch.
int __cdecl OnRunInstaller(const wchar_t* file_path) {
  // Registration may have changed since startup or during the download.
  if (!IsSupportedInstallation()) {
    LOG(WARNING) << "WinSparkle: installation no longer supports updates";
    content::GetUIThreadTaskRunner({})->PostTask(
        FROM_HERE, base::BindOnce(&DisableUpdatesForUnsupportedInstallation));
    return WINSPARKLE_RETURN_ERROR;
  }
  if (install_static::IsSystemInstall()) {
    // System installs need elevation. We do not elevate now, instead record
    // the verified payload and apply it only when the user clicks Relaunch.
    char sig[256] = {};
    win_sparkle_get_pending_update_eddsa_signature(sig, sizeof(sig));
    // Drop the marker the update chip polls for.
    MarkSystemUpdatePending();
    content::GetUIThreadTaskRunner({})->PostTask(
        FROM_HERE,
        base::BindOnce(&StorePendingSystemUpdate, std::wstring(file_path),
                       base::UTF8ToWide(std::string(sig))));
    return 1;
  }

  // Per-user: no elevation needed. Stage the update silently now.
  if (!RunPerUserInstallerWait(file_path) || !HasPendingUpdateSwap()) {
    PostStatus(VersionUpdater::FAILED);
    return WINSPARKLE_RETURN_ERROR;
  }

  g_nearly_updated.store(true, std::memory_order_release);
  PostStatus(VersionUpdater::NEARLY_UPDATED);
  return 1;
}

void RegisterWinSparkleCallbacks() {
  win_sparkle_set_did_find_update_callback(&OnDidFindUpdate);
  win_sparkle_set_did_not_find_update_callback(&OnDidNotFindUpdate);
  win_sparkle_set_error_callback(&OnUpdateError);
  win_sparkle_set_download_progress_callback(&OnDownloadProgress);
  win_sparkle_set_user_run_installer_callback(&OnRunInstaller);
}

void ApplyAppcastUrl(PrefService* prefs) {
  const GURL feed = helium::GetBrowserUpdateURL(*prefs);
  if (feed.is_valid()) {
    win_sparkle_set_appcast_url(feed.spec().c_str());
  }
}

class WinSparkleController : public ProfileObserver,
                             public ProfileManagerObserver {
 public:
  static WinSparkleController& GetInstance() {
    static base::NoDestructor<WinSparkleController> instance;
    return *instance;
  }

  void Start(Profile* initial_profile) {
    if (started_) {
      return;
    }
    started_ = true;
    EnsureEligibility(base::DoNothing());
    base::ThreadPool::PostTask(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
        base::BindOnce(&ClearStaleSystemUpdateMarker));
    if (ProfileManager* manager = GetProfileManager()) {
      profile_manager_observation_.Observe(manager);
    }
    AcquireProfile(initial_profile, /*exclude=*/nullptr);
  }

  bool IsSupported() const { return supported_.value_or(false); }

  bool PrepareForManualCheck(Profile* profile) {
    if (!IsSupported() || !IsCandidate(profile) || !ProfileCanUpdate(profile)) {
      return false;
    }
    // A previously disabled profile may have opted in since it was added.
    // Use the requesting profile's consent and appcast before starting a check.
    if (profile_ != profile) {
      Unbind();
      Bind(profile);
    } else {
      ApplyUpdaterState();
    }
    return initialized_;
  }

  void DisableForUnsupportedInstallation() {
    supported_ = false;
    if (initialized_) {
      win_sparkle_set_automatic_check_for_updates(0);
    }
    WinSparkleStatusBroadcaster::GetInstance().Notify(
        VersionUpdater::DISABLED, /*progress=*/0, std::u16string());
  }

  // About can open before the startup check finishes. Wait for that check
  // rather than permanently caching "disabled" in the VersionUpdater instance.
  void EnsureEligibility(base::OnceCallback<void(bool)> callback) {
    if (supported_.has_value()) {
      std::move(callback).Run(*supported_);
      return;
    }
    eligibility_callbacks_.push_back(std::move(callback));
    if (eligibility_callbacks_.size() != 1) {
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&IsSupportedInstallation),
        base::BindOnce(&WinSparkleController::OnEligibilityDetermined,
                       base::Unretained(this)));
  }

  // ProfileManagerObserver:
  void OnProfileAdded(Profile* new_profile) override {
    if (!profile_) {
      AcquireProfile(new_profile, /*exclude=*/nullptr);
    } else if (!ProfileCanUpdate(profile_) && ProfileCanUpdate(new_profile) &&
               IsCandidate(new_profile)) {
      // The active profile isn't asking for updates but this new
      // one is; let it take over.
      Unbind();
      Bind(new_profile);
    }
  }

  void OnProfileManagerDestroying() override {
    profile_manager_observation_.Reset();
  }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    DCHECK_EQ(profile, profile_);
    Unbind();
    AcquireProfile(/*preferred=*/nullptr, /*exclude=*/profile);
  }

 private:
  friend class base::NoDestructor<WinSparkleController>;
  WinSparkleController() = default;
  ~WinSparkleController() override = default;

  void OnEligibilityDetermined(bool supported) {
    supported_ = supported;
    if (!supported) {
      LOG(WARNING) << "WinSparkle: updates disabled for unsupported installation";
    }
    ApplyUpdaterState();
    auto callbacks = std::move(eligibility_callbacks_);
    for (auto& callback : callbacks) {
      std::move(callback).Run(supported);
    }
  }

  static ProfileManager* GetProfileManager() {
    return g_browser_process ? g_browser_process->profile_manager() : nullptr;
  }

  static bool IsCandidate(Profile* profile) {
    return profile && profile->IsRegularProfile();
  }

  static bool ProfileCanUpdate(Profile* profile) {
    return profile && helium::ShouldAccessUpdateService(*profile->GetPrefs());
  }

  // Adopts a profile to drive updates if none is active. No-op if one
  // is already active or none qualifies.
  void AcquireProfile(Profile* preferred, Profile* exclude) {
    if (profile_) {
      return;
    }

    if (preferred != exclude && IsCandidate(preferred)) {
      Bind(preferred);
      return;
    }

    ProfileManager* manager = GetProfileManager();
    if (!manager) {
      return;
    }

    Profile* fallback = nullptr;
    for (Profile* profile : manager->GetLoadedProfiles()) {
      if (profile == exclude || !IsCandidate(profile)) {
        continue;
      }
      if (ProfileCanUpdate(profile)) {
        Bind(profile);
        return;
      }
      if (!fallback) {
        fallback = profile;
      }
    }
    if (fallback) {
      Bind(fallback);
    }
  }

  void Bind(Profile* profile) {
    DCHECK(!profile_);
    profile_ = profile;
    profile_observation_.Observe(profile);
    registrar_.Init(profile->GetPrefs());
    helium::ConfigurePrefChangeRegistrarFor(
        prefs::kHeliumUpdateFetchingEnabled, registrar_,
        base::BindRepeating(&WinSparkleController::ApplyUpdaterState,
                            base::Unretained(this)));
    ApplyUpdaterState();
  }

  void Unbind() {
    registrar_.RemoveAll();
    profile_observation_.Reset();
    profile_ = nullptr;
    if (initialized_) {
      win_sparkle_set_automatic_check_for_updates(0);
    }
  }

  void ApplyUpdaterState() {
    if (!profile_ || !IsSupported()) {
      return;
    }
    PrefService* prefs = profile_->GetPrefs();
    const bool consented = helium::ShouldAccessUpdateService(*prefs);

    if (!initialized_) {
      if (!consented) {
        return;
      }
      initialized_ = true;

      base::FilePath module_dir;
      if (base::PathService::Get(base::DIR_MODULE, &module_dir)) {
        ::LoadLibraryW(
            module_dir.Append(FILE_PATH_LITERAL("WinSparkle.dll"))
                .value()
                .c_str());
      }

      const std::wstring version =
          base::UTF8ToWide(std::string(version_info::GetHeliumVersionNumber()));
      win_sparkle_set_app_details(L"Helium", L"Helium", version.c_str());
      win_sparkle_set_eddsa_public_key(BUILDFLAG(WINSPARKLE_ED_KEY));
      RegisterWinSparkleCallbacks();
      win_sparkle_set_update_check_interval(
          BUILDFLAG(WINSPARKLE_CHECK_INTERVAL));
      win_sparkle_set_automatic_check_for_updates(
          BUILDFLAG(WINSPARKLE_AUTOMATIC_CHECKS));

      ApplyAppcastUrl(prefs);
      win_sparkle_init();
      return;
    }

    // Already running: reflect the current consent live (no re-init).
    ApplyAppcastUrl(prefs);
    win_sparkle_set_automatic_check_for_updates(
        consented ? BUILDFLAG(WINSPARKLE_AUTOMATIC_CHECKS) : 0);
  }

  raw_ptr<Profile> profile_ = nullptr;
  bool initialized_ = false;
  bool started_ = false;
  std::optional<bool> supported_;
  std::vector<base::OnceCallback<void(bool)>> eligibility_callbacks_;
  PrefChangeRegistrar registrar_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      profile_manager_observation_{this};
};

void DisableUpdatesForUnsupportedInstallation() {
  WinSparkleController::GetInstance().DisableForUnsupportedInstallation();
}

class VersionUpdaterWinSparkle : public VersionUpdater {
 public:
  explicit VersionUpdaterWinSparkle(Profile* profile) : profile_(profile) {
    subscription_ = WinSparkleStatusBroadcaster::GetInstance().Subscribe(
        base::BindRepeating(&VersionUpdaterWinSparkle::OnStatus,
                            weak_factory_.GetWeakPtr()));
  }

  VersionUpdaterWinSparkle(const VersionUpdaterWinSparkle&) = delete;
  VersionUpdaterWinSparkle& operator=(const VersionUpdaterWinSparkle&) = delete;

  ~VersionUpdaterWinSparkle() override = default;

  // VersionUpdater:
  void CheckForUpdate(StatusCallback status_callback,
                      PromoteCallback /*promote_callback*/) override {
    status_callback_ = std::move(status_callback);

    if (!profile_ ||
        !helium::ShouldAccessUpdateService(*profile_->GetPrefs())) {
      RunStatus(DISABLED);
      return;
    }

    RunStatus(CHECKING);
    WinSparkleController::GetInstance().EnsureEligibility(base::BindOnce(
        &VersionUpdaterWinSparkle::OnEligibilityDetermined,
        weak_factory_.GetWeakPtr()));
  }

 private:
  void OnEligibilityDetermined(bool supported) {
    if (!supported ||
        !WinSparkleController::GetInstance().PrepareForManualCheck(profile_)) {
      RunStatus(DISABLED);
      return;
    }

    if (ApplicationIsNearlyUpdated()) {
      RunStatus(NEARLY_UPDATED);
      return;
    }

    win_sparkle_check_update_with_ui_and_install();
  }

  void RunStatus(Status status,
                 int progress = 0,
                 const std::u16string& message = {}) {
    if (status_callback_.is_null()) {
      return;
    }
    status_callback_.Run(status, progress, /*rollback=*/false,
                         /*powerwash=*/false, /*version=*/std::string(),
                         /*update_size=*/0, message);
  }

  void OnStatus(VersionUpdater::Status status,
                int progress,
                const std::u16string& message) {
    if (!WinSparkleEnabled(profile_ ? profile_->GetPrefs() : nullptr)) {
      RunStatus(DISABLED);
      return;
    }
    RunStatus(status, progress, message);
  }

  const raw_ptr<Profile> profile_;
  StatusCallback status_callback_;
  base::CallbackListSubscription subscription_;
  base::WeakPtrFactory<VersionUpdaterWinSparkle> weak_factory_{this};
};

}  // namespace

bool WinSparkleEnabled(PrefService* prefs) {
  return WinSparkleController::GetInstance().IsSupported() && prefs &&
         helium::ShouldAccessUpdateService(*prefs);
}

void InitializeWinSparkle(Profile* profile) {
  WinSparkleController::GetInstance().Start(profile);
}

bool ApplicationIsNearlyUpdated() {
  return g_nearly_updated.load(std::memory_order_acquire) ||
         HasPendingUpdateSwap();
}

bool MaybeElevateSystemUpdateOnRelaunch() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  // Per-user installs apply with no elevation.
  if (!install_static::IsSystemInstall()) {
    return false;
  }

  // No verified system update waiting.
  if (PendingSystemPayload().empty()) {
    return false;
  }

  // The apply helper ships next to chrome.dll in the version dir.
  base::FilePath module_dir;
  if (!base::PathService::Get(base::DIR_MODULE, &module_dir)) {
    return false;
  }
  const base::FilePath helper =
      module_dir.Append(FILE_PATH_LITERAL("helium_update_helper.exe"));

  const std::wstring params = L"--payload=\"" + PendingSystemPayload() +
                              L"\" --signature=\"" + PendingSystemSignature() +
                              L"\" --wait-pid=" +
                              base::NumberToWString(::GetCurrentProcessId());

  SHELLEXECUTEINFOW sei = {sizeof(sei)};
  sei.fMask = SEE_MASK_NOASYNC;
  sei.lpVerb = L"runas";
  sei.lpFile = helper.value().c_str();
  sei.lpParameters = params.c_str();
  sei.nShow = SW_SHOWNORMAL;
  if (!::ShellExecuteExW(&sei)) {
    LOG(WARNING) << "WinSparkle: elevated update apply not started, err="
                 << ::GetLastError();
    return false;
  }
  return true;
}

}  // namespace helium

std::unique_ptr<VersionUpdater> VersionUpdater::Create(
    content::WebContents* web_contents) {
  Profile* profile = web_contents
                         ? Profile::FromBrowserContext(
                               web_contents->GetBrowserContext())
                         : nullptr;
  return std::make_unique<helium::VersionUpdaterWinSparkle>(profile);
}
