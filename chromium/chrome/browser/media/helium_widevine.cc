// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/media/helium_widevine.h"

#include "chrome/browser/browser_process.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/render_frame_host.h"
#include "services/network/public/cpp/is_potentially_trustworthy.h"
#include "services/network/public/mojom/permissions_policy/permissions_policy_feature.mojom.h"
#include "third_party/widevine/cdm/buildflags.h"

#if BUILDFLAG(ENABLE_WIDEVINE_CDM_COMPONENT)
#include "chrome/browser/component_updater/helium_widevine_install.h"
#endif

namespace helium {

namespace {

bool IsProtectedContentEnabled() {
  return g_browser_process->local_state()->GetBoolean(
      prefs::kHeliumProtectedContentEnabled);
}

bool HasWidevineConsent() {
#if BUILDFLAG(ENABLE_WIDEVINE_CDM_COMPONENT)
  return component_updater::HasWidevineConsent();
#else
  // Only the Widevine component asks for consent.
  return false;
#endif
}

}  // namespace

ContentSetting GetWidevineSiteSetting(content::RenderFrameHost& frame) {
  const auto& origin = frame.GetLastCommittedOrigin();
  if (!frame.IsActive() || frame.IsNestedWithinFencedFrame() ||
      !frame.GetMainFrame()->IsInPrimaryMainFrame() || origin.opaque() ||
      !frame.IsFeatureEnabled(
          network::mojom::PermissionsPolicyFeature::kEncryptedMedia) ||
      !IsProtectedContentEnabled()) {
    return CONTENT_SETTING_BLOCK;
  }

  for (auto* ancestor = &frame; ancestor;
       ancestor = ancestor->GetParentOrOuterDocument()) {
    if (!network::IsOriginPotentiallyTrustworthy(
            ancestor->GetLastCommittedOrigin())) {
      return CONTENT_SETTING_BLOCK;
    }
  }

  auto* profile = Profile::FromBrowserContext(frame.GetBrowserContext());
  return HostContentSettingsMapFactory::GetForProfile(profile)
      ->GetContentSetting(
          origin.GetURL(),
          frame.GetMainFrame()->GetLastCommittedOrigin().GetURL(),
          ContentSettingsType::HELIUM_DRM);
}

void OnProtectedContentChanged() {
#if BUILDFLAG(ENABLE_WIDEVINE_CDM_COMPONENT)
  auto* updater = g_browser_process->component_updater();
  if (updater && !IsProtectedContentEnabled() && HasWidevineConsent()) {
    component_updater::RemoveWidevine(updater);
  }
#endif
}

bool IsWidevineAllowed(content::RenderFrameHost& frame) {
  return HasWidevineConsent() &&
         GetWidevineSiteSetting(frame) == CONTENT_SETTING_ALLOW;
}

}  // namespace helium
