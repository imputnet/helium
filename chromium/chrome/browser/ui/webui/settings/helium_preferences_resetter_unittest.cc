// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/webui/settings/helium_preferences_resetter.h"

#include <utility>

#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/values.h"
#include "brave/components/containers/core/browser/pref_names.h"
#include "build/build_config.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/crash_upload_list/helium_crash_reporting.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/translate/chrome_translate_client.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/zoom/chrome_zoom_level_prefs.h"
#include "chrome/common/pref_names.h"
#include "chrome/test/base/testing_profile.h"
#include "components/bookmarks/common/bookmark_pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/helium_services/pref_names.h"
#include "components/language/core/browser/pref_names.h"
#include "components/omnibox/browser/omnibox_prefs.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "components/translate/core/browser/translate_pref_names.h"
#include "components/translate/core/browser/translate_prefs.h"
#include "content/public/test/browser_task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace settings {

namespace {

class HeliumPreferencesResetterTest : public testing::Test {
 public:
  HeliumPreferencesResetterTest() = default;
  ~HeliumPreferencesResetterTest() override = default;

  void SetUp() override {
    HeliumPreferencesResetter::ResetPendingRestartStateForTesting();

    auto* registry = local_state_.registry();
    registry->RegisterIntegerPref(
        prefs::kHeliumUiDensity, std::to_underlying(HeliumUiDensity::kDefault));
    registry->RegisterBooleanPref(prefs::kHardwareAccelerationModeEnabled,
                                  true);
    registry->RegisterBooleanPref(prefs::kHoverCardImagesEnabled, true);
    registry->RegisterStringPref(prefs::kDnsOverHttpsMode, "automatic");
    registry->RegisterBooleanPref(prefs::kHeliumProtectedContentEnabled, true);
    registry->RegisterBooleanPref(prefs::kHeliumWidevineConsent, false);
    registry->RegisterIntegerPref(
        prefs::kHeliumCrashReportingMode,
        static_cast<int>(helium::CrashReportingMode::kAsk));
    registry->RegisterIntegerPref(
        performance_manager::user_tuning::prefs::kMemorySaverModeState,
        static_cast<int>(
            performance_manager::user_tuning::prefs::MemorySaverModeState::
                kEnabled));
#if BUILDFLAG(IS_WIN)
    registry->RegisterBooleanPref(prefs::kProcessIsolationEnabled, false);
    registry->RegisterStringPref(language::prefs::kApplicationLocale, "");
#endif
  }

  void TearDown() override {
    HeliumPreferencesResetter::ResetPendingRestartStateForTesting();
  }

  ResetPreferencesResult RunReset(
      const ResetPreferencesOptions& options,
      const HeliumPreferencesResetter::RestartBaseline& baseline) {
    HeliumPreferencesResetter resetter(&profile_, &local_state_, baseline);
    ResetPreferencesResult result;
    base::RunLoop run_loop;
    resetter.ResetPreferences(
        options, base::BindLambdaForTesting([&](ResetPreferencesResult r) {
          result = r;
          run_loop.Quit();
        }));
    run_loop.Run();
    return result;
  }

 protected:
  content::BrowserTaskEnvironment task_environment_;
  TestingProfile profile_;
  TestingPrefServiceSimple local_state_;
};

TEST_F(HeliumPreferencesResetterTest,
       ResetsProfilePrefsAndPreservesProtectedData) {
  auto* prefs = profile_.GetTestingPrefService();

  // Set customized per-profile preferences.
  if (ThemeService* theme_service =
          ThemeServiceFactory::GetForProfile(&profile_)) {
    theme_service->SetBrowserColorScheme(
        ThemeService::BrowserColorScheme::kDark);
  }
  prefs->SetBoolean(bookmarks::prefs::kShowBookmarkBar, true);
  prefs->SetInteger(prefs::kHeliumLayout, 2);
  prefs->SetBoolean(prefs::kCaretBrowsingEnabled, true);
  prefs->SetBoolean(prefs::kHttpsOnlyModeEnabled, true);
  prefs->SetBoolean(omnibox::kAutocompleteHistoryEnabled, false);
  prefs->SetBoolean(translate::prefs::kOfferTranslateEnabled, false);
  prefs->SetString(prefs::kHeliumServicesOrigin, "https://custom.example");
  prefs->SetBoolean(prefs::kHeliumDisableSchemaAlerts, true);
  prefs->SetBoolean(containers::prefs::kContainersEnabled, true);
  prefs->SetBoolean(prefs::kHeliumServicesEnabled, false);
  prefs->SetBoolean(prefs::kHeliumBangsEnabled, false);

  // Set protected settings that must NEVER be cleared.
  prefs->SetBoolean(prefs::kHeliumPersistentPins, true);
  prefs->SetString(prefs::kHeliumPushServer, "https://push.example");
  prefs->SetBoolean(prefs::kHeliumDidOnboarding, true);
  prefs->SetBoolean(prefs::kHeliumServicesConsented, true);
  prefs->SetInteger(prefs::kHeliumSchemaVersion, 7);
  base::ListValue custom_containers;
  custom_containers.Append(base::DictValue().Set("id", "work"));
  prefs->SetList(containers::prefs::kContainersList,
                 std::move(custom_containers));
  base::ListValue pinned_tabs;
  pinned_tabs.Append(base::DictValue().Set("url", "https://example.com"));
  prefs->SetList(prefs::kPinnedTabs, std::move(pinned_tabs));

  // Set managed pref to confirm enterprise policies are respected.
  prefs->SetManagedPref(prefs::kEnableDoNotTrack, base::Value(true));

  // Set shared local_state pref (should stay untouched when option is false).
  local_state_.SetBoolean(prefs::kHoverCardImagesEnabled, false);

  // Set a default content setting and a per-site content setting.
  HostContentSettingsMap* content_settings =
      HostContentSettingsMapFactory::GetForProfile(&profile_);
  content_settings->SetDefaultContentSetting(
      ContentSettingsType::NOTIFICATIONS, CONTENT_SETTING_BLOCK);
  const GURL site("https://notifications.example");
  content_settings->SetContentSettingDefaultScope(
      site, GURL(), ContentSettingsType::NOTIFICATIONS, CONTENT_SETTING_ALLOW);

  // Set default zoom level.
  if (auto* zoom_prefs = profile_.GetZoomLevelPrefs()) {
    zoom_prefs->SetDefaultZoomLevelPref(1.5);
  }

  HeliumPreferencesResetter::RestartBaseline baseline;
  ResetPreferencesOptions options;
  ResetPreferencesResult result = RunReset(options, baseline);
  EXPECT_FALSE(result.needs_restart);

  // Per-profile preferences were reset.
  if (ThemeService* theme_service =
          ThemeServiceFactory::GetForProfile(&profile_)) {
    EXPECT_EQ(ThemeService::BrowserColorScheme::kSystem,
              theme_service->GetBrowserColorScheme());
  }
  EXPECT_FALSE(prefs->HasPrefPath(bookmarks::prefs::kShowBookmarkBar));
  EXPECT_FALSE(prefs->HasPrefPath(prefs::kHeliumLayout));
  EXPECT_FALSE(prefs->HasPrefPath(prefs::kCaretBrowsingEnabled));
  EXPECT_FALSE(prefs->HasPrefPath(prefs::kHttpsOnlyModeEnabled));
  EXPECT_FALSE(prefs->HasPrefPath(omnibox::kAutocompleteHistoryEnabled));
  EXPECT_FALSE(prefs->HasPrefPath(translate::prefs::kOfferTranslateEnabled));
  EXPECT_FALSE(prefs->HasPrefPath(prefs::kHeliumServicesOrigin));
  EXPECT_FALSE(prefs->HasPrefPath(prefs::kHeliumDisableSchemaAlerts));
  EXPECT_FALSE(prefs->HasPrefPath(containers::prefs::kContainersEnabled));
  if (auto* zoom_prefs = profile_.GetZoomLevelPrefs()) {
    EXPECT_DOUBLE_EQ(0.0, zoom_prefs->GetDefaultZoomLevelPref());
  }

  // Browser-wide default content setting was reset, while per-site rule was
  // preserved because reset_site_permissions was false.
  EXPECT_EQ(CONTENT_SETTING_ASK,
            content_settings->GetDefaultContentSetting(
                ContentSettingsType::NOTIFICATIONS));
  EXPECT_EQ(CONTENT_SETTING_ALLOW,
            content_settings->GetContentSetting(
                site, site, ContentSettingsType::NOTIFICATIONS));

  // Disabled Helium services were preserved because
  // restore_disabled_helium_services was false.
  EXPECT_FALSE(prefs->GetBoolean(prefs::kHeliumServicesEnabled));
  EXPECT_FALSE(prefs->GetBoolean(prefs::kHeliumBangsEnabled));

  // Shared local_state settings were preserved because include_shared_settings
  // was false.
  EXPECT_FALSE(local_state_.GetBoolean(prefs::kHoverCardImagesEnabled));

  // Managed preference was not cleared.
  EXPECT_TRUE(prefs->GetBoolean(prefs::kEnableDoNotTrack));

  // Always-preserved settings and user data remain intact.
  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumPersistentPins));
  EXPECT_EQ("https://push.example", prefs->GetString(prefs::kHeliumPushServer));
  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumDidOnboarding));
  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumServicesConsented));
  EXPECT_EQ(7, prefs->GetInteger(prefs::kHeliumSchemaVersion));
  EXPECT_EQ(1u, prefs->GetList(containers::prefs::kContainersList).size());
  EXPECT_EQ(1u, prefs->GetList(prefs::kPinnedTabs).size());
}

TEST_F(HeliumPreferencesResetterTest,
       RestoresDisabledHeliumServicesOnlyWhenSelected) {
  auto* prefs = profile_.GetTestingPrefService();
  prefs->SetBoolean(prefs::kHeliumServicesConsented, true);
  prefs->SetBoolean(prefs::kHeliumServicesEnabled, false);
  prefs->SetBoolean(prefs::kHeliumExtProxyEnabled, false);
  prefs->SetBoolean(prefs::kHeliumWebPushEnabled, false);
  prefs->SetString(prefs::kHeliumPushServer, "https://custom-push.example");

  HeliumPreferencesResetter::RestartBaseline baseline;
  ResetPreferencesOptions options;
  options.restore_disabled_helium_services = true;
  RunReset(options, baseline);

  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumServicesEnabled));
  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumExtProxyEnabled));
  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumWebPushEnabled));
  // Consent and custom push server remain preserved.
  EXPECT_TRUE(prefs->GetBoolean(prefs::kHeliumServicesConsented));
  EXPECT_EQ("https://custom-push.example",
            prefs->GetString(prefs::kHeliumPushServer));
}

TEST_F(HeliumPreferencesResetterTest,
       ResetsSitePermissionsAndExceptionsWhenSelected) {
  auto* prefs = profile_.GetTestingPrefService();
  HostContentSettingsMap* content_settings =
      HostContentSettingsMapFactory::GetForProfile(&profile_);
  const GURL site("https://site.example");
  content_settings->SetContentSettingDefaultScope(
      site, GURL(), ContentSettingsType::NOTIFICATIONS, CONTENT_SETTING_ALLOW);

  base::DictValue discard_exceptions;
  discard_exceptions.Set("site.example", 12345);
  prefs->SetDict(
      performance_manager::user_tuning::prefs::kTabDiscardingExceptionsWithTime,
      std::move(discard_exceptions));

  auto translate_prefs = ChromeTranslateClient::CreateTranslatePrefs(prefs);
  translate_prefs->AddSiteToNeverPromptList("site.example");
  ASSERT_TRUE(translate_prefs->IsSiteOnNeverPromptList("site.example"));

  HeliumPreferencesResetter::RestartBaseline baseline;
  ResetPreferencesOptions options;
  options.reset_site_permissions = true;
  RunReset(options, baseline);

  EXPECT_EQ(CONTENT_SETTING_ASK,
            content_settings->GetContentSetting(
                site, site, ContentSettingsType::NOTIFICATIONS));
  EXPECT_FALSE(prefs->HasPrefPath(performance_manager::user_tuning::prefs::
                                      kTabDiscardingExceptionsWithTime));
  EXPECT_FALSE(translate_prefs->IsSiteOnNeverPromptList("site.example"));
}

TEST_F(HeliumPreferencesResetterTest,
       ResetsSharedSettingsAndRespectsDisabledCrashReporting) {
  local_state_.SetBoolean(prefs::kHoverCardImagesEnabled, false);
  local_state_.SetString(prefs::kDnsOverHttpsMode, "off");
  local_state_.SetBoolean(prefs::kHeliumProtectedContentEnabled, false);
  local_state_.SetBoolean(prefs::kHeliumWidevineConsent, true);
  local_state_.SetInteger(
      prefs::kHeliumCrashReportingMode,
      static_cast<int>(helium::CrashReportingMode::kDisabled));

  HeliumPreferencesResetter::RestartBaseline baseline;
  ResetPreferencesOptions options;
  options.include_shared_settings = true;
  options.restore_disabled_helium_services = false;
  RunReset(options, baseline);

  EXPECT_TRUE(local_state_.GetBoolean(prefs::kHoverCardImagesEnabled));
  EXPECT_EQ("automatic", local_state_.GetString(prefs::kDnsOverHttpsMode));
  EXPECT_TRUE(local_state_.GetBoolean(prefs::kHeliumProtectedContentEnabled));
  // Widevine consent stays preserved.
  EXPECT_TRUE(local_state_.GetBoolean(prefs::kHeliumWidevineConsent));
  // Disabled crash reporting stays disabled unless disabled Helium services
  // are also restored.
  EXPECT_EQ(static_cast<int>(helium::CrashReportingMode::kDisabled),
            local_state_.GetInteger(prefs::kHeliumCrashReportingMode));

  // Downgrades kAutomatic -> kAsk even without restore_disabled_helium_services.
  local_state_.SetInteger(
      prefs::kHeliumCrashReportingMode,
      static_cast<int>(helium::CrashReportingMode::kAutomatic));
  RunReset(options, baseline);
  EXPECT_EQ(static_cast<int>(helium::CrashReportingMode::kAsk),
            local_state_.GetInteger(prefs::kHeliumCrashReportingMode));

  // Restores kDisabled -> kAsk when both shared settings and disabled services
  // are selected.
  local_state_.SetInteger(
      prefs::kHeliumCrashReportingMode,
      static_cast<int>(helium::CrashReportingMode::kDisabled));
  options.restore_disabled_helium_services = true;
  RunReset(options, baseline);
  EXPECT_EQ(static_cast<int>(helium::CrashReportingMode::kAsk),
            local_state_.GetInteger(prefs::kHeliumCrashReportingMode));
}

TEST_F(HeliumPreferencesResetterTest, RestartDetectionEdgeCases) {
  // Case 1: Started in kDefault, user changed density to kSpacious without
  // restarting, then resets with shared settings unchecked -> no restart.
  local_state_.SetInteger(prefs::kHeliumUiDensity,
                          std::to_underlying(HeliumUiDensity::kSpacious));
  HeliumPreferencesResetter::RestartBaseline default_baseline;
  default_baseline.ui_density = HeliumUiDensity::kDefault;

  ResetPreferencesOptions profile_only;
  EXPECT_FALSE(RunReset(profile_only, default_baseline).needs_restart);
  EXPECT_FALSE(HeliumPreferencesResetter::NeedsRestart(&local_state_,
                                                       &default_baseline));

  // Case 2: Started in kDefault, pref is kSpacious, user resets WITH shared
  // settings -> restores kDefault (already in use) -> no restart.
  ResetPreferencesOptions with_shared;
  with_shared.include_shared_settings = true;
  EXPECT_FALSE(RunReset(with_shared, default_baseline).needs_restart);
  EXPECT_FALSE(HeliumPreferencesResetter::NeedsRestart(&local_state_,
                                                       &default_baseline));

  // Case 3: Started in kSpacious, user resets WITH shared settings -> pref
  // resets to kDefault (!= kSpacious) -> restart IS needed.
  local_state_.SetInteger(prefs::kHeliumUiDensity,
                          std::to_underlying(HeliumUiDensity::kSpacious));
  HeliumPreferencesResetter::RestartBaseline spacious_baseline;
  spacious_baseline.ui_density = HeliumUiDensity::kSpacious;
  EXPECT_TRUE(RunReset(with_shared, spacious_baseline).needs_restart);
  EXPECT_TRUE(HeliumPreferencesResetter::NeedsRestart(&local_state_,
                                                      &spacious_baseline));

  // Case 4: Subsequent profile-only reset preserves pending restart state.
  EXPECT_TRUE(RunReset(profile_only, spacious_baseline).needs_restart);

  // Case 5: User continues browsing and manually reverts density back to
  // kSpacious (matching startup) -> pending restart clears automatically.
  local_state_.SetInteger(prefs::kHeliumUiDensity,
                          std::to_underlying(HeliumUiDensity::kSpacious));
  EXPECT_FALSE(HeliumPreferencesResetter::NeedsRestart(&local_state_,
                                                       &spacious_baseline));
}

TEST_F(HeliumPreferencesResetterTest,
       NotifiesPendingRestartCallbacksAfterSharedReset) {
  local_state_.SetInteger(prefs::kHeliumUiDensity,
                          std::to_underlying(HeliumUiDensity::kSpacious));
  HeliumPreferencesResetter::RestartBaseline spacious_baseline;
  spacious_baseline.ui_density = HeliumUiDensity::kSpacious;

  int notifications = 0;
  bool observed_needs_restart = false;
  auto subscription =
      HeliumPreferencesResetter::RegisterPendingRestartStateCallback(
          base::BindLambdaForTesting([&]() {
            ++notifications;
            EXPECT_FALSE(HeliumPreferencesResetter::IsUpdatingSharedPrefs());
            observed_needs_restart = HeliumPreferencesResetter::NeedsRestart(
                &local_state_, &spacious_baseline);
          }));

  ResetPreferencesOptions with_shared;
  with_shared.include_shared_settings = true;
  EXPECT_TRUE(RunReset(with_shared, spacious_baseline).needs_restart);
  EXPECT_EQ(1, notifications);
  EXPECT_TRUE(observed_needs_restart);
}

}  // namespace

}  // namespace settings
