// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/webui/settings/helium_preferences_resetter.h"

#include <string>
#include <string_view>
#include <utility>

#include "base/auto_reset.h"
#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "brave/components/containers/core/browser/pref_names.h"
#include "build/build_config.h"
#include "chrome/browser/accessibility/tree_fixing/pref_names.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/crash_upload_list/helium_crash_reporting.h"
#include "chrome/browser/custom_handlers/protocol_handler_registry_factory.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/file_system_access/chrome_file_system_access_permission_context.h"
#include "chrome/browser/file_system_access/file_system_access_permission_context_factory.h"
#include "chrome/browser/gpu/gpu_mode_manager.h"
#include "chrome/browser/new_tab_page/prefs/ntp_pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search/background/ntp_custom_background_service.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/ui/browser_shortcuts/browser_shortcut_service.h"
#include "chrome/browser/ui/browser_shortcuts/browser_shortcut_service_factory.h"
#include "chrome/browser/ui/safety_hub/safety_hub_prefs.h"
#include "chrome/browser/ui/toolbar/pinned_toolbar/pinned_toolbar_actions_model.h"
#include "chrome/browser/ui/webui/new_tab_page/new_tab_page_ui.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/common/buildflags.h"
#include "chrome/common/pref_names.h"
#include "components/autofill/core/common/autofill_prefs.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/browsing_data/core/pref_names.h"
#include "components/content_settings/core/browser/content_settings_info.h"
#include "components/content_settings/core/browser/content_settings_registry.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/browser/website_settings_info.h"
#include "components/content_settings/core/browser/website_settings_registry.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/custom_handlers/pref_names.h"
#include "components/custom_handlers/protocol_handler_registry.h"
#include "components/embedder_support/pref_names.h"
#include "components/helium_services/pref_names.h"
#include "components/language/core/browser/language_prefs.h"
#include "components/language/core/browser/pref_names.h"
#include "components/live_caption/pref_names.h"
#include "components/omnibox/browser/omnibox_prefs.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/payments/core/payment_prefs.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "components/privacy_sandbox/privacy_sandbox_prefs.h"
#include "components/saved_tab_groups/public/pref_names.h"
#include "components/search_engines/template_url_prepopulate_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/spellcheck/browser/pref_names.h"
#include "components/translate/core/browser/translate_pref_names.h"
#include "components/translate/core/browser/translate_prefs.h"
#include "components/universal_optout/prefs.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/storage_partition.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/win/isolated_browser/isolated_browser_support.h"
#include "ui/base/l10n/l10n_util.h"
#endif

namespace settings {

namespace {

// Process-lifetime set of restart-requiring local_state preference names whose
// reset left their current value differing from the running session's startup
// value.
base::flat_set<std::string>& PendingRestartPrefs() {
  static base::NoDestructor<base::flat_set<std::string>> prefs;
  return *prefs;
}

bool& UpdatingSharedPrefsFlag() {
  static bool updating = false;
  return updating;
}

base::RepeatingClosureList& PendingRestartStateCallbacks() {
  static base::NoDestructor<base::RepeatingClosureList> callbacks;
  return *callbacks;
}

void ClearUserPrefIfModifiable(PrefService* prefs, std::string_view name) {
  if (!prefs) {
    return;
  }
  const PrefService::Preference* pref = prefs->FindPreference(name);
  if (!pref || pref->IsManaged() || pref->IsManagedByCustodian()) {
    return;
  }
  prefs->ClearPref(name);
}

HeliumPreferencesResetter::RestartBaseline GetLiveRestartBaseline(
    PrefService* local_state) {
  HeliumPreferencesResetter::RestartBaseline baseline;
  baseline.ui_density = GetHeliumUiDensity();

  if (g_browser_process && g_browser_process->gpu_mode_manager()) {
    baseline.hardware_acceleration_enabled =
        g_browser_process->gpu_mode_manager()->initial_gpu_mode_pref();
  } else if (local_state &&
             local_state->FindPreference(
                 prefs::kHardwareAccelerationModeEnabled)) {
    baseline.hardware_acceleration_enabled =
        local_state->GetBoolean(prefs::kHardwareAccelerationModeEnabled);
  }

#if BUILDFLAG(IS_WIN)
  baseline.process_isolation_enabled = chrome::IsRunningIsolated();
  if (g_browser_process) {
    baseline.application_locale = g_browser_process->GetApplicationLocale();
  }
  baseline.default_application_locale =
      l10n_util::GetApplicationLocale(std::string(), /*set_icu_locale=*/false);
#endif

  return baseline;
}

bool IsPrefDifferingFromStartup(
    std::string_view pref_name,
    PrefService* local_state,
    const HeliumPreferencesResetter::RestartBaseline& baseline,
    bool use_live_l10n) {
  if (!local_state) {
    return false;
  }

  if (pref_name == prefs::kHeliumUiDensity) {
    if (!local_state->FindPreference(prefs::kHeliumUiDensity)) {
      return false;
    }
    const HeliumUiDensity current_density =
        local_state->GetInteger(prefs::kHeliumUiDensity) ==
                std::to_underlying(HeliumUiDensity::kSpacious)
            ? HeliumUiDensity::kSpacious
            : HeliumUiDensity::kDefault;
    return current_density != baseline.ui_density;
  }

  if (pref_name == prefs::kHardwareAccelerationModeEnabled) {
    if (!local_state->FindPreference(prefs::kHardwareAccelerationModeEnabled)) {
      return false;
    }
    return local_state->GetBoolean(prefs::kHardwareAccelerationModeEnabled) !=
           baseline.hardware_acceleration_enabled;
  }

#if BUILDFLAG(IS_WIN)
  if (pref_name == prefs::kProcessIsolationEnabled) {
    if (!local_state->FindPreference(prefs::kProcessIsolationEnabled)) {
      return false;
    }
    return local_state->GetBoolean(prefs::kProcessIsolationEnabled) !=
           baseline.process_isolation_enabled;
  }

  if (pref_name == language::prefs::kApplicationLocale) {
    if (!local_state->FindPreference(language::prefs::kApplicationLocale) ||
        baseline.application_locale.empty()) {
      return false;
    }
    const std::string pref_locale =
        local_state->GetString(language::prefs::kApplicationLocale);
    std::string effective_locale;
    if (pref_locale.empty()) {
      effective_locale = baseline.default_application_locale;
    } else if (use_live_l10n) {
      effective_locale = l10n_util::GetApplicationLocale(
          pref_locale, /*set_icu_locale=*/false);
    } else {
      effective_locale = pref_locale;
    }
    return effective_locale != baseline.application_locale;
  }
#else
  (void)use_live_l10n;
#endif

  return false;
}

void PrunePendingRestartPrefs(
    PrefService* local_state,
    const HeliumPreferencesResetter::RestartBaseline& baseline,
    bool use_live_l10n) {
  auto& pending = PendingRestartPrefs();
  for (auto it = pending.begin(); it != pending.end();) {
    if (!IsPrefDifferingFromStartup(*it, local_state, baseline,
                                    use_live_l10n)) {
      it = pending.erase(it);
    } else {
      ++it;
    }
  }
}

bool UpdatePendingRestartPrefsAfterSharedReset(
    PrefService* local_state,
    const HeliumPreferencesResetter::RestartBaseline& baseline,
    bool use_live_l10n) {
  auto& pending = PendingRestartPrefs();
  const auto previous = pending;
  for (const char* pref_name :
       HeliumPreferencesResetter::GetRestartRequiringLocalStatePrefs()) {
    if (IsPrefDifferingFromStartup(pref_name, local_state, baseline,
                                   use_live_l10n)) {
      pending.insert(pref_name);
    } else {
      pending.erase(pref_name);
    }
  }
  return pending != previous;
}

}  // namespace

HeliumPreferencesResetter::HeliumPreferencesResetter(Profile* profile)
    : HeliumPreferencesResetter(profile, nullptr, std::nullopt) {}

HeliumPreferencesResetter::HeliumPreferencesResetter(
    Profile* profile,
    PrefService* local_state,
    std::optional<RestartBaseline> restart_baseline)
    : profile_(profile),
      local_state_override_(local_state),
      restart_baseline_override_(std::move(restart_baseline)) {
  CHECK(profile_);
}

HeliumPreferencesResetter::~HeliumPreferencesResetter() = default;

bool HeliumPreferencesResetter::IsActive() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return active_;
}

void HeliumPreferencesResetter::ResetPreferences(
    const ResetPreferencesOptions& options,
    base::OnceCallback<void(ResetPreferencesResult)> callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!active_);

  active_ = true;
  callback_ = std::move(callback);

  ResetProfilePreferences(options);
  ResetDefaultContentSettings();
  if (options.reset_site_permissions) {
    ResetSitePermissionsAndExceptions();
  }
  if (options.include_shared_settings) {
    ResetSharedLocalStatePreferences(options);
  }
  ResetDefaultSearchEngine();
}

// static
std::vector<const char*>
HeliumPreferencesResetter::GetRestartRequiringLocalStatePrefs() {
  return {
      prefs::kHeliumUiDensity,
      prefs::kHardwareAccelerationModeEnabled,
#if BUILDFLAG(IS_WIN)
      prefs::kProcessIsolationEnabled,
      language::prefs::kApplicationLocale,
#endif
  };
}

// static
bool HeliumPreferencesResetter::NeedsRestart(PrefService* local_state,
                                             const RestartBaseline* baseline) {
  const bool use_live_l10n = baseline == nullptr;
  const RestartBaseline effective_baseline =
      baseline ? *baseline : GetLiveRestartBaseline(local_state);
  PrunePendingRestartPrefs(local_state, effective_baseline, use_live_l10n);
  return !PendingRestartPrefs().empty();
}

// static
bool HeliumPreferencesResetter::IsUpdatingSharedPrefs() {
  return UpdatingSharedPrefsFlag();
}

// static
base::CallbackListSubscription
HeliumPreferencesResetter::RegisterPendingRestartStateCallback(
    base::RepeatingClosure callback) {
  return PendingRestartStateCallbacks().Add(std::move(callback));
}

// static
void HeliumPreferencesResetter::ResetPendingRestartStateForTesting() {
  PendingRestartPrefs().clear();
}

void HeliumPreferencesResetter::ResetProfilePreferences(
    const ResetPreferencesOptions& options) {
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }

  // Theme and browser color scheme. UseDefaultTheme() does not clear
  // kBrowserColorScheme, so reset the color scheme explicitly.
  if (ThemeService* theme_service =
          ThemeServiceFactory::GetForProfile(profile_)) {
    theme_service->UseDefaultTheme();
    theme_service->SetBrowserColorScheme(
        ThemeService::BrowserColorScheme::kSystem);
  }

  // Toolbar pins and button visibility.
  if (PinnedToolbarActionsModel* toolbar_model =
          PinnedToolbarActionsModel::Get(profile_)) {
    toolbar_model->ResetToDefault();
  }
  ClearUserPrefIfModifiable(prefs, prefs::kShowZoomIndicator);

  // Layout, frame, tabs, and side panel.
  static constexpr const char* kLayoutPrefs[] = {
      prefs::kHeliumLayout,
      prefs::kHeliumVerticalRightAligned,
      prefs::kHeliumCenteredLocationBar,
      prefs::kHeliumMinimalLocationBar,
      prefs::kHeliumShowProgressBar,
      prefs::kHeliumRoundedFrame,
      prefs::kHeliumNativeFrameMaterials,
      prefs::kHeliumZenMode,
      prefs::kHeliumZenModeSidebarPinned,
      prefs::kHeliumZenModeTopChromePinned,
      prefs::kVerticalTabsEnabled,
      prefs::kVerticalTabsExpandOnHoverEnabled,
      prefs::kVerticalTabsCollapsedState,
      prefs::kVerticalTabsUncollapsedWidth,
      prefs::kTabSearchPinnedToTabstrip,
      prefs::kTabScrollButtonsPinnedToTabstrip,
      prefs::kOrganizerPanelPinnedToTabstrip,
      prefs::kEverythingMenuPinnedToTabstrip,
      prefs::kSidePanelHorizontalAlignment,
      prefs::kSidePanelAlignmentOverrides,
#if BUILDFLAG(IS_LINUX)
      prefs::kUseCustomChromeFrame,
      prefs::kSystemTheme,
#endif
  };
  for (const char* pref_name : kLayoutPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }

  // Appearance, bookmarks bar, homepage, NTP, and browsing behavior.
  // Explicitly preserves kHeliumPersistentPins and kPinnedTabs.
  static constexpr const char* kAppearanceAndBehaviorPrefs[] = {
      bookmarks::prefs::kShowBookmarkBar,
      bookmarks::prefs::kBookmarkBarVisibilityState,
      bookmarks::prefs::kShowTabGroupsInBookmarkBar,
      tab_groups::prefs::kAutoPinNewTabGroups,
      prefs::kHomePage,
      prefs::kHomePageIsNewTabPage,
      prefs::kShowHomeButton,
      prefs::kNewTabNextToActive,
      prefs::kTabCyclingMRU,
      prefs::kShiftRightClickContextMenu,
      prefs::kCopyPageUrlShortcut,
      prefs::kVerticalCollapseShortcut,
      prefs::kSplitViewDragAndDropEnabled,
      prefs::kWebkitTabsToLinks,
#if BUILDFLAG(IS_MAC)
      prefs::kShowFullscreenToolbar,
#endif
      ntp_prefs::kNtpShortcutsVisible,
  };
  for (const char* pref_name : kAppearanceAndBehaviorPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }
  NtpCustomBackgroundService::ResetProfilePrefs(profile_);
  NewTabPageUI::ResetProfilePrefs(prefs);

  // Fonts and default page zoom (per-host zoom levels are preserved unless
  // site permissions and exceptions are also reset).
  static constexpr const char* kFontPrefs[] = {
      prefs::kWebKitStandardFontFamily,
      prefs::kWebKitFixedFontFamily,
      prefs::kWebKitSerifFontFamily,
      prefs::kWebKitSansSerifFontFamily,
      prefs::kWebKitCursiveFontFamily,
      prefs::kWebKitFantasyFontFamily,
      prefs::kWebKitMathFontFamily,
      prefs::kWebKitDefaultFontSize,
      prefs::kWebKitDefaultFixedFontSize,
      prefs::kWebKitMinimumFontSize,
      prefs::kWebKitMinimumLogicalFontSize,
      prefs::kDefaultCharset,
  };
  for (const char* pref_name : kFontPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }
  if (ChromeZoomLevelPrefs* zoom_prefs = profile_->GetZoomLevelPrefs()) {
    zoom_prefs->SetDefaultZoomLevelPref(0.0);
  }

  // Accessibility and captions.
  static constexpr const char* kAccessibilityPrefs[] = {
      prefs::kCaretBrowsingEnabled,
      prefs::kShowCaretBrowsingDialog,
      prefs::kAccessibilityFocusHighlightEnabled,
      prefs::kAccessibilityImageLabelsEnabled,
      prefs::kAccessibilityAXTreeFixingEnabled,
      prefs::kAccessibilityMainNodeAnnotationsEnabled,
      prefs::kToastAlertLevel,
      prefs::kRequestedPageColors,
      prefs::kApplyPageColorsOnlyOnIncreasedContrast,
      prefs::kLiveCaptionEnabled,
      prefs::kLiveCaptionLanguageCode,
      prefs::kLiveCaptionMaskOffensiveWords,
      prefs::kLiveTranslateEnabled,
      prefs::kLiveTranslateTargetLanguageCode,
      prefs::kAccessibilityCaptionsTextSize,
      prefs::kAccessibilityCaptionsTextFont,
      prefs::kAccessibilityCaptionsTextColor,
      prefs::kAccessibilityCaptionsTextOpacity,
      prefs::kAccessibilityCaptionsBackgroundColor,
      prefs::kAccessibilityCaptionsTextShadow,
      prefs::kAccessibilityCaptionsBackgroundOpacity,
  };
  for (const char* pref_name : kAccessibilityPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }

  // Privacy, security, network, autofill/password toggles (never deleting
  // stored passwords/autofill data), and clear-browsing-data UI toggles.
  static constexpr const char* kPrivacyAndSecurityPrefs[] = {
      prefs::kHttpsOnlyModeEnabled,
      prefs::kHttpsFirstBalancedMode,
      prefs::kHttpsFirstModeIncognito,
      prefs::kHttpsOnlyModeAutoEnabled,
      prefs::kHttpsFirstModeBundleToastQueued,
      prefs::kHeliumGlobalPrivacyControl,
      prefs::kEnableDoNotTrack,
      universal_optout::prefs::kUniversalOptOutEnabled,
      prefs::kNetworkPredictionOptions,
      embedder_support::kAlternateErrorPagesEnabled,
      prefs::kEnableHyperlinkAuditing,
      prefs::kEnableReferrers,
      prefs::kWebRTCIPHandlingPolicy,
      prefs::kHeliumNoiseEnabled,
      prefs::kCookieControlsMode,
      prefs::kPluginsAlwaysOpenPdfExternally,
      prefs::kEnableQuietNotificationPermissionUi,
      prefs::kEnableQuietGeolocationPermissionUi,
      prefs::kEnableNotificationCPSS,
      prefs::kEnableGeolocationCPSS,
      prefs::kJavascriptOptimizerBlockedForUnfamiliarSites,
      safety_hub_prefs::kUnusedSitePermissionsRevocationEnabled,
      browsing_data::prefs::kDeleteTimePeriod,
      browsing_data::prefs::kDeleteBrowsingHistory,
      browsing_data::prefs::kDeleteDownloadHistory,
      browsing_data::prefs::kDeleteCache,
      browsing_data::prefs::kDeleteCookies,
      browsing_data::prefs::kDeletePasswords,
      browsing_data::prefs::kDeleteFormData,
      browsing_data::prefs::kDeleteHostedAppsData,
      browsing_data::prefs::kDeleteSiteSettings,
      browsing_data::prefs::kDeleteBrowsingHistoryOnExit,
      browsing_data::prefs::kDeleteDownloadHistoryOnExit,
      browsing_data::prefs::kDeleteCacheOnExit,
      browsing_data::prefs::kDeleteCookiesOnExit,
      browsing_data::prefs::kDeleteHostedAppsDataOnExit,
      browsing_data::prefs::kDeleteSiteSettingsOnExit,
      prefs::kPrivacySandboxM1TopicsEnabled,
      prefs::kPrivacySandboxM1FledgeEnabled,
      prefs::kPrivacySandboxM1AdMeasurementEnabled,
      prefs::kPrivacySandboxRelatedWebsiteSetsEnabled,
      autofill::prefs::kAutofillProfileEnabled,
      autofill::prefs::kAutofillCreditCardEnabled,
      payments::kCanMakePaymentEnabled,
      password_manager::prefs::kCredentialsEnableService,
      password_manager::prefs::kCredentialsEnableAutosignin,
  };
  for (const char* pref_name : kPrivacyAndSecurityPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }

  // Protocol handler global toggle (preserves registered per-site handlers
  // unless site permissions and exceptions are also reset).
  const PrefService::Preference* custom_handlers_pref =
      prefs->FindPreference(custom_handlers::prefs::kCustomHandlersEnabled);
  if (custom_handlers_pref && !custom_handlers_pref->IsManaged() &&
      !custom_handlers_pref->IsManagedByCustodian()) {
    if (custom_handlers::ProtocolHandlerRegistry* registry =
            ProtocolHandlerRegistryFactory::GetForBrowserContext(profile_)) {
      registry->Enable();
    }
    prefs->ClearPref(custom_handlers::prefs::kCustomHandlersEnabled);
  }

  // Search/omnibox preferences and startup pages.
  static constexpr const char* kSearchAndStartupPrefs[] = {
      prefs::kSearchSuggestEnabled,
      omnibox::kAutocompleteHistoryEnabled,
      omnibox::kAutocompleteBookmarkEnabled,
      omnibox::kKeywordSpaceTriggeringEnabled,
      prefs::kRestoreOnStartup,
      prefs::kURLsToRestoreOnStartup,
  };
  for (const char* pref_name : kSearchAndStartupPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }

  // Downloads preferences and auto-open file types.
  static constexpr const char* kDownloadPrefs[] = {
      prefs::kDownloadDefaultDirectory,
      prefs::kSaveFileDefaultDirectory,
      prefs::kPromptForDownload,
      prefs::kDownloadBubblePartialViewEnabled,
  };
  for (const char* pref_name : kDownloadPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }
  if (content::DownloadManager* download_manager =
          profile_->GetDownloadManager()) {
    if (DownloadPrefs* download_prefs =
            DownloadPrefs::FromDownloadManager(download_manager)) {
      download_prefs->ResetAutoOpenByUser();
    }
  }

  // Languages, spellcheck toggles (preserving custom dictionary words), and
  // translate preferences (preserving never-translate sites unless site
  // permissions and exceptions are also reset).
  language::ResetLanguagePrefs(prefs);
  static constexpr const char* kLanguageAndSpellcheckPrefs[] = {
      spellcheck::prefs::kSpellCheckEnable,
      spellcheck::prefs::kSpellCheckDictionaries,
      spellcheck::prefs::kSpellCheckUseSpellingService,
      translate::prefs::kOfferTranslateEnabled,
      translate::prefs::kPrefTranslateRecentTarget,
      translate::prefs::kPrefTranslateRecentTargets,
  };
  for (const char* pref_name : kLanguageAndSpellcheckPrefs) {
    ClearUserPrefIfModifiable(prefs, pref_name);
  }
  if (auto translate_prefs =
          ChromeTranslateClient::CreateTranslatePrefs(prefs)) {
    translate_prefs->ResetBlockedLanguagesToDefault();
    translate_prefs->ClearAlwaysTranslateLanguagePairs();
  }

  // Profile-scoped performance preference (preserves tab-discarding site
  // exceptions unless site permissions and exceptions are also reset).
  ClearUserPrefIfModifiable(prefs, prefs::kCpuPerformanceTierOverride);

  // Custom keyboard shortcuts.
  if (browser_shortcuts::BrowserShortcutService* shortcut_service =
          browser_shortcuts::BrowserShortcutServiceFactory::GetForProfile(
              profile_)) {
    shortcut_service->ResetAccelerators();
  }

  // Containers feature toggles (explicitly preserves kContainersList and
  // kLocallyUsedContainers so container cookies/storage remain intact).
  ClearUserPrefIfModifiable(prefs, containers::prefs::kContainersEnabled);
  ClearUserPrefIfModifiable(prefs, containers::prefs::kNewTabTarget);

  // Helium services non-enabling preferences. Explicitly preserves
  // kHeliumDidOnboarding, kHeliumServicesConsented, kHeliumSchemaVersion,
  // kHeliumPushServer, and gcm.autopush.
  ClearUserPrefIfModifiable(prefs, prefs::kHeliumServicesOrigin);
  ClearUserPrefIfModifiable(prefs, prefs::kHeliumDisableSchemaAlerts);

  if (options.restore_disabled_helium_services) {
    static constexpr const char* kHeliumServiceTogglePrefs[] = {
        prefs::kHeliumServicesEnabled,
        prefs::kHeliumExtProxyEnabled,
        prefs::kHeliumBangsEnabled,
        prefs::kHeliumSpellcheckEnabled,
        prefs::kHeliumUpdateFetchingEnabled,
        prefs::kHeliumUBlockAssetsEnabled,
        prefs::kHeliumConnectivityCheckEnabled,
        prefs::kHeliumWebPushEnabled,
    };
    for (const char* pref_name : kHeliumServiceTogglePrefs) {
      ClearUserPrefIfModifiable(prefs, pref_name);
    }
  }
}

void HeliumPreferencesResetter::ResetDefaultContentSettings() {
  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile_);
  if (!map) {
    return;
  }

  // Resets only browser-wide wildcard defaults, preserving individual site
  // permissions and push notification subscriptions.
  for (const content_settings::ContentSettingsInfo* info :
       *content_settings::ContentSettingsRegistry::GetInstance()) {
    map->SetDefaultContentSetting(info->website_settings_info()->type(),
                                  CONTENT_SETTING_DEFAULT);
  }
}

void HeliumPreferencesResetter::ResetSitePermissionsAndExceptions() {
  PrefService* prefs = profile_->GetPrefs();

  if (HostContentSettingsMap* map =
          HostContentSettingsMapFactory::GetForProfile(profile_)) {
    // Clearing NOTIFICATIONS also triggers PushMessagingServiceImpl to
    // unsubscribe push notification registrations.
    for (const content_settings::WebsiteSettingsInfo* info :
         *content_settings::WebsiteSettingsRegistry::GetInstance()) {
      map->ClearSettingsForOneType(info->type());
    }
  }

  if (ChromeFileSystemAccessPermissionContext* permission_context =
          FileSystemAccessPermissionContextFactory::GetForProfile(profile_)) {
    permission_context->RevokeAllActiveGrants();
  }

  profile_->ForEachLoadedStoragePartition(
      [](content::StoragePartition* partition) {
        partition->ClearBluetoothAllowedDevicesMap();
        if (content::HostZoomMap* host_zoom_map =
                partition->GetHostZoomMap()) {
          host_zoom_map->ClearZoomLevels(base::Time(), base::Time::Max());
        }
      });
  ClearUserPrefIfModifiable(prefs, prefs::kPartitionPerHostZoomLevels);

  if (custom_handlers::ProtocolHandlerRegistry* registry =
          ProtocolHandlerRegistryFactory::GetForBrowserContext(profile_)) {
    registry->ClearUserDefinedHandlers(base::Time(), base::Time::Max(),
                                       /*save=*/true);
  }

  ClearUserPrefIfModifiable(
      prefs,
      performance_manager::user_tuning::prefs::kTabDiscardingExceptions);
  ClearUserPrefIfModifiable(prefs,
                            performance_manager::user_tuning::prefs::
                                kTabDiscardingExceptionsWithTime);

  if (prefs) {
    if (auto translate_prefs =
            ChromeTranslateClient::CreateTranslatePrefs(prefs)) {
      translate_prefs->ClearNeverPromptSiteList();
    }
  }
}

void HeliumPreferencesResetter::ResetSharedLocalStatePreferences(
    const ResetPreferencesOptions& options) {
  PrefService* local_state = GetLocalState();
  if (!local_state) {
    return;
  }

  bool pending_restart_state_changed = false;
  {
    // Suppress intermediate local_state preference observer notifications while
    // shared prefs are cleared and before PendingRestartPrefs() is updated.
    base::AutoReset<bool> updating(&UpdatingSharedPrefsFlag(), true);

    static constexpr const char* kSharedLocalStatePrefs[] = {
        prefs::kHeliumUiDensity,
        prefs::kHardwareAccelerationModeEnabled,
        prefs::kHoverCardImagesEnabled,
        prefs::kHoverCardMemoryUsageEnabled,
#if defined(USE_AURA)
        prefs::kOverscrollHistoryNavigationEnabled,
#endif
#if BUILDFLAG(IS_MAC)
        prefs::kConfirmToQuitEnabled,
#endif
        prefs::kGlassFrameEnabled,
#if BUILDFLAG(ENABLE_BACKGROUND_MODE)
        prefs::kBackgroundModeEnabled,
#endif
#if BUILDFLAG(IS_WIN)
        prefs::kForegroundLaunchOnLogin,
        prefs::kProcessIsolationEnabled,
        language::prefs::kApplicationLocale,
#endif
        prefs::kDnsOverHttpsMode,
        prefs::kDnsOverHttpsTemplates,
        prefs::kDnsOverHttpsAutomaticModeFallbackToDoh,
        // Preserves kHeliumWidevineConsent so installed Widevine CDM stays
        // usable.
        prefs::kHeliumProtectedContentEnabled,
        performance_manager::user_tuning::prefs::kMemorySaverModeState,
        performance_manager::user_tuning::prefs::kMemorySaverModeAggressiveness,
        performance_manager::user_tuning::prefs::
            kMemorySaverModeTimeBeforeDiscardInMinutes,
        performance_manager::user_tuning::prefs::kBatterySaverModeState,
        performance_manager::user_tuning::prefs::kDiscardRingTreatmentEnabled,
        performance_manager::user_tuning::prefs::
            kPerformanceInterventionNotificationEnabled,
    };
    for (const char* pref_name : kSharedLocalStatePrefs) {
      ClearUserPrefIfModifiable(local_state, pref_name);
    }

    // Crash reporting defaults to kAsk. Always downgrade kAutomatic -> kAsk via
    // helium::SetCrashReportingMode() so Crashpad upload consent is revoked
    // immediately; preserve kDisabled unless the user also opted into restoring
    // disabled Helium services.
    if (local_state->FindPreference(prefs::kHeliumCrashReportingMode)) {
      const int current_mode =
          local_state->GetInteger(prefs::kHeliumCrashReportingMode);
      const bool is_disabled =
          current_mode ==
          static_cast<int>(helium::CrashReportingMode::kDisabled);
      if (!is_disabled || options.restore_disabled_helium_services) {
        if (g_browser_process &&
            local_state == g_browser_process->local_state()) {
          helium::SetCrashReportingMode(helium::CrashReportingMode::kAsk);
        } else {
          ClearUserPrefIfModifiable(local_state,
                                    prefs::kHeliumCrashReportingMode);
        }
      }
    }

    const bool use_live_l10n = !restart_baseline_override_.has_value();
    const RestartBaseline baseline = restart_baseline_override_.has_value()
                                         ? *restart_baseline_override_
                                         : GetLiveRestartBaseline(local_state);
    pending_restart_state_changed = UpdatePendingRestartPrefsAfterSharedReset(
        local_state, baseline, use_live_l10n);
  }

  if (pending_restart_state_changed) {
    PendingRestartStateCallbacks().Notify();
  }
}

void HeliumPreferencesResetter::ResetDefaultSearchEngine() {
  TemplateURLService* template_url_service =
      TemplateURLServiceFactory::GetForProfile(profile_);
  if (!template_url_service) {
    if (PrefService* prefs = profile_->GetPrefs()) {
      TemplateURLPrepopulateData::ClearPrepopulatedEnginesInPrefs(prefs);
    }
    FinishReset();
    return;
  }

  if (template_url_service->loaded()) {
    if (PrefService* prefs = profile_->GetPrefs()) {
      TemplateURLPrepopulateData::ClearPrepopulatedEnginesInPrefs(prefs);
    }
    // Restore Helium's default prepopulated search engine and starter pack
    // engines without calling RemoveUserAddedTemplateURLs() so custom user
    // search engines remain intact.
    template_url_service->RepairPrepopulatedSearchEngines();
    template_url_service->RepairStarterPackEngines();
    FinishReset();
    return;
  }

  template_url_service_subscription_ =
      template_url_service->RegisterOnLoadedCallback(base::BindOnce(
          &HeliumPreferencesResetter::OnTemplateURLServiceLoaded,
          weak_ptr_factory_.GetWeakPtr()));
  template_url_service->Load();
}

void HeliumPreferencesResetter::OnTemplateURLServiceLoaded() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  template_url_service_subscription_ = {};
  if (!active_) {
    return;
  }
  ResetDefaultSearchEngine();
}

void HeliumPreferencesResetter::FinishReset() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  active_ = false;
  template_url_service_subscription_ = {};

  PrefService* local_state = GetLocalState();
  const RestartBaseline* baseline =
      restart_baseline_override_.has_value()
          ? &(*restart_baseline_override_)
          : nullptr;
  const ResetPreferencesResult result{
      .needs_restart = NeedsRestart(local_state, baseline),
  };

  if (callback_) {
    std::move(callback_).Run(result);
  }
}

PrefService* HeliumPreferencesResetter::GetLocalState() const {
  if (local_state_override_) {
    return local_state_override_;
  }
  return g_browser_process ? g_browser_process->local_state() : nullptr;
}

}  // namespace settings
