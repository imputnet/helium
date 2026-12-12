// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/helium_noise/helium_noise_settings.h"

#include "base/feature_list.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "third_party/blink/public/common/features.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace helium_noise {

namespace {

Profile* GetProfile(content::BrowserContext* browser_context) {
  if (!browser_context) {
    return nullptr;
  }
  return Profile::FromBrowserContext(browser_context);
}

}  // namespace

HeliumNoiseState GetHeliumNoiseState(
    content::BrowserContext* browser_context,
    const GURL& url) {
  if (!base::FeatureList::IsEnabled(blink::features::kHeliumNoise)) {
    return HeliumNoiseState::kUnavailable;
  }

  Profile* profile = GetProfile(browser_context);
  if (!profile) {
    return HeliumNoiseState::kUnavailable;
  }

  if (!profile->GetPrefs()->GetBoolean(prefs::kHeliumNoiseEnabled)) {
    return HeliumNoiseState::kGloballyDisabled;
  }

  if (!CanSetHeliumNoiseForOrigin(url)) {
    return HeliumNoiseState::kEnabled;
  }

  HostContentSettingsMap* settings_map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  if (!settings_map) {
    return HeliumNoiseState::kEnabled;
  }

  const ContentSetting noise_setting = settings_map->GetContentSetting(
      url, GURL(), ContentSettingsType::HELIUM_NOISE);
  if (noise_setting == CONTENT_SETTING_BLOCK) {
    return HeliumNoiseState::kDisabledForSite;
  }

  return HeliumNoiseState::kEnabled;
}

blink::HeliumNoiseLevel GetHeliumNoiseLevel(
    content::BrowserContext* browser_context,
    const GURL& url) {
  if (GetHeliumNoiseState(browser_context, url) != HeliumNoiseState::kEnabled) {
    return blink::HeliumNoiseLevel::kOff;
  }
  return GetProfile(browser_context)
                 ->GetPrefs()
                 ->GetBoolean(prefs::kHeliumNoiseStrict)
             ? blink::HeliumNoiseLevel::kStrict
             : blink::HeliumNoiseLevel::kStandard;
}

bool CanSetHeliumNoiseForOrigin(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() &&
         !url::Origin::Create(url).opaque();
}

void SetHeliumNoiseEnabledForOrigin(content::BrowserContext* browser_context,
                                    const GURL& url,
                                    bool enabled) {
  Profile* profile = GetProfile(browser_context);
  if (!profile || !CanSetHeliumNoiseForOrigin(url)) {
    return;
  }

  HostContentSettingsMap* settings_map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  if (!settings_map) {
    return;
  }

  if (!enabled) {
    settings_map->SetNarrowestContentSetting(
        url, GURL(), ContentSettingsType::HELIUM_NOISE,
        CONTENT_SETTING_BLOCK);
    return;
  }

  settings_map->SetNarrowestContentSetting(
      url, GURL(), ContentSettingsType::HELIUM_NOISE,
      CONTENT_SETTING_DEFAULT);

  // If a broader exception still applies, override it for this origin only.
  const ContentSetting noise_setting = settings_map->GetContentSetting(
      url, GURL(), ContentSettingsType::HELIUM_NOISE);
  if (noise_setting == CONTENT_SETTING_BLOCK) {
    settings_map->SetNarrowestContentSetting(
        url, GURL(), ContentSettingsType::HELIUM_NOISE,
        CONTENT_SETTING_ALLOW);
  }
}

}  // namespace helium_noise
