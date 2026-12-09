// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/media/helium_widevine_permission.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/component_updater/helium_widevine_install.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/media/helium_widevine.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/page_info/chrome_page_info_delegate.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/component_updater/component_updater_service.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/helium_services/helium_services_helpers.h"
#include "components/permissions/permission_prompt_decision.h"
#include "components/permissions/permission_request_data.h"
#include "components/permissions/permission_request_manager.h"
#include "components/prefs/pref_service.h"
#include "components/strings/grit/components_strings.h"
#include "components/update_client/crx_update_item.h"
#include "components/update_client/update_client.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"

namespace helium {

using component_updater::ComponentUpdateService;
using component_updater::HasWidevineConsent;
using l10n_util::GetStringUTF16;
using permissions::RequestType;

WidevineRequest::WidevineRequest(content::RenderFrameHost& frame,
                                 RequestType type,
                                 Stage stage,
                                 AcceptedCallback accepted,
                                 ClosedCallback closed)
    : PermissionRequest(std::make_unique<permissions::PermissionRequestData>(
                            type,
                            frame.HasTransientUserActivation(),
                            frame.GetLastCommittedOrigin().GetURL()),
                        // Safe because the base class owns the callback.
                        base::BindRepeating(&WidevineRequest::Decided,
                                            base::Unretained(this)),
                        base::DoNothing(),
                        /*uses_automatic_embargo=*/false),
      stage_(stage),
      accepted_(std::move(accepted)),
      closed_(std::move(closed)) {}

WidevineRequest::~WidevineRequest() {
  if (closed_) {
    std::move(closed_).Run(stage_, PermissionDecision::kNone, false);
  }
}

void WidevineRequest::SetStage(Stage stage) {
  stage_ = stage;
  progress_ = -1;
  if (observer_) {
    observer_.Run();
  }
}

void WidevineRequest::SetProgress(double progress) {
  progress_ = progress;
  if (observer_) {
    observer_.Run();
  }
}

std::u16string WidevineRequest::GetMessageTextFragment() const {
  return GetStringUTF16(request_type() == RequestType::kWidevineInstall
                            ? IDS_HELIUM_DRM_INSTALL_FRAGMENT
                            : IDS_HELIUM_DRM_PLAYBACK_FRAGMENT);
}

std::optional<std::u16string> WidevineRequest::GetAllowAlwaysText() const {
  switch (stage_) {
    case Stage::kFailed:
      return GetStringUTF16(IDS_SETTINGS_RETRY);
    case Stage::kUpdatesDisabled:
      return GetStringUTF16(IDS_HELIUM_DRM_OPEN_SETTINGS);
    case Stage::kRelaunch:
      return GetStringUTF16(IDS_RELAUNCH_BUTTON);
    case Stage::kAsk:
    case Stage::kInstalling:
    case Stage::kDone:
      return GetStringUTF16(IDS_PERMISSION_ALLOW);
  }
}

std::optional<std::u16string> WidevineRequest::GetBlockText() const {
  if (stage_ != Stage::kAsk) {
    return GetStringUTF16(IDS_CANCEL);
  }

  return GetStringUTF16(IDS_PERMISSION_DENY);
}

void WidevineRequest::Decided(
    const permissions::PermissionPromptDecision& decision,
    const permissions::PermissionRequestData&) {
  if (decision.is_final && closed_) {
    std::move(closed_).Run(stage_, decision.overall_decision,
                           block_by_default_);
  }
}

namespace {

using Stage = WidevineRequest::Stage;

// Prompts belong to the initiating document. The component updater owns
// installation independently of any particular tab. The document is never
// told the outcome: it sees Widevine only once allowed, after a reload.
class WidevineDocument final
    : public content::DocumentUserData<WidevineDocument>,
      public ComponentUpdateService::Observer {
 public:
  ~WidevineDocument() override = default;

  void Request(bool available) {
    if (installing_) {
      return;
    }

    // A removed CDM stays registered until the browser restarts, as does a
    // sideloaded one that the Linux hint file loaded at startup.
    if (available && HasWidevineConsent() &&
        !component_updater::IsWidevineRemoved()) {
      RequestPermission(Component::kAvailable);
      return;
    }

    component_updater::CheckWidevineInstalled(base::BindOnce(
        &WidevineDocument::OnInstallChecked, weak_factory_.GetWeakPtr()));
  }

 private:
  // An installed component may still need activation or a relaunch.
  enum class Component { kMissing, kInstalled, kAvailable };

  friend class content::DocumentUserData<WidevineDocument>;
  explicit WidevineDocument(content::RenderFrameHost* frame)
      : DocumentUserData(frame) {}
  DOCUMENT_USER_DATA_KEY_DECL();

  void OnInstallChecked(bool installed) {
    RequestPermission(installed ? Component::kInstalled : Component::kMissing);
  }

  void RequestPermission(Component component) {
    component_ = component;

    const ContentSetting site_setting =
        GetWidevineSiteSetting(render_frame_host());
    if (site_setting == CONTENT_SETTING_BLOCK) {
      return;
    }

    // Private and guest windows may use Widevine once it is set up, but never
    // install or activate it, or record consent.
    if (profile()->IsOffTheRecord() &&
        (component != Component::kAvailable || !HasWidevineConsent())) {
      return;
    }

    // An allowed site with an available CDM already sees Widevine. One that
    // is still being set up is offered a reload once it is.
    if (HasWidevineConsent() && site_setting == CONTENT_SETTING_ALLOW &&
        component != Component::kMissing) {
      if (component == Component::kInstalled) {
        Install();
      }
      return;
    }

    // A dismissed prompt is not shown again until the page reloads.
    if (request_ || prompt_dismissed_) {
      return;
    }

    ShowRequest(component == Component::kMissing
                    ? RequestType::kWidevineInstall
                    : RequestType::kWidevinePlayback,
                Stage::kAsk);
  }

  void ShowRequest(RequestType type, Stage stage) {
    auto* manager =
        permissions::PermissionRequestManager::FromWebContents(web_contents());
    if (!manager) {
      return;
    }

    auto request = std::make_unique<WidevineRequest>(
        render_frame_host(), type, stage,
        base::BindRepeating(&WidevineDocument::OnAccepted,
                            weak_factory_.GetWeakPtr()),
        base::BindOnce(&WidevineDocument::OnClosed,
                       weak_factory_.GetWeakPtr()));
    request_ = request->GetWeakPtr();
    manager->AddRequest(&render_frame_host(), std::move(request));
  }

  content::WebContents* web_contents() {
    return content::WebContents::FromRenderFrameHost(&render_frame_host());
  }

  Profile* profile() {
    return Profile::FromBrowserContext(render_frame_host().GetBrowserContext());
  }

  void SetStage(Stage stage) {
    if (request_) {
      request_->SetStage(stage);
    }
  }

  // Consent to install Widevine is recorded separately, and only by the
  // install prompt.
  void SetSiteSetting(ContentSetting setting) {
    auto& frame = render_frame_host();
    HostContentSettingsMapFactory::GetForProfile(profile())
        ->SetContentSettingDefaultScope(
            frame.GetLastCommittedOrigin().GetURL(),
            frame.GetMainFrame()->GetLastCommittedOrigin().GetURL(),
            ContentSettingsType::HELIUM_DRM, setting);
  }

  void BlockByDefault() {
    HostContentSettingsMapFactory::GetForProfile(profile())
        ->SetDefaultContentSetting(ContentSettingsType::HELIUM_DRM,
                                   CONTENT_SETTING_BLOCK);
  }

  void OnAccepted(bool* keep_open) {
    if (!request_) {
      return;
    }

    switch (request_->stage()) {
      case Stage::kAsk:
        // An available component is granted when the prompt closes.
        if (component_ == Component::kAvailable ||
            GetWidevineSiteSetting(render_frame_host()) ==
                CONTENT_SETTING_BLOCK) {
          return;
        }

        if (request_->request_type() == RequestType::kWidevineInstall) {
          if (profile()->IsOffTheRecord()) {
            return;
          }
          component_updater::GrantWidevineConsent();
        } else if (!HasWidevineConsent()) {
          // Consent was withdrawn while the playback prompt was open.
          return;
        }

        SetSiteSetting(CONTENT_SETTING_ALLOW);
        if (request_->block_by_default()) {
          BlockByDefault();
        }
        [[fallthrough]];

      case Stage::kFailed:
        *keep_open = true;
        Install();
        return;

      // The click also closes the prompt, so act once it is gone.
      case Stage::kUpdatesDisabled:
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&WidevineDocument::OpenServicesSettings,
                                      weak_factory_.GetWeakPtr()));
        return;

      case Stage::kRelaunch:
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&chrome::AttemptRestart));
        return;

      case Stage::kInstalling:
      case Stage::kDone:
        return;
    }
  }

  void OpenServicesSettings() {
    chrome::ShowSettingsSubPageForProfile(profile(),
                                          chrome::kHeliumServicesSubPage);
  }

  void OnClosed(Stage stage,
                PermissionDecision decision,
                bool block_by_default) {
    // An install keeps running after the prompt closes. Its result is not
    // shown in a new prompt if the user closed this one.
    if (stage == Stage::kInstalling) {
      prompt_dismissed_ = true;
      return;
    }

    if (stage == Stage::kDone) {
      return;
    }

    if (stage != Stage::kAsk || (decision != PermissionDecision::kAllow &&
                                 decision != PermissionDecision::kDeny)) {
      prompt_dismissed_ = true;
      return;
    }

    // The settings page may have blocked DRM while the prompt was open.
    if (GetWidevineSiteSetting(render_frame_host()) == CONTENT_SETTING_BLOCK) {
      return;
    }

    if (block_by_default) {
      BlockByDefault();
    }

    if (decision == PermissionDecision::kAllow) {
      // Widevine may have been removed while the prompt was open. Allowing a
      // site must not bring back the consent to install it.
      if (!HasWidevineConsent() || component_updater::IsWidevineRemoved()) {
        return;
      }

      SetSiteSetting(CONTENT_SETTING_ALLOW);
      ChromePageInfoDelegate::ShowReloadInfoBar(web_contents());
      return;
    }

    SetSiteSetting(CONTENT_SETTING_BLOCK);
  }

  void Install() {
    // Nothing downloads while this profile has component updates turned off.
    // Another tab may have installed Widevine since this prompt was shown.
    if (!installing_ && component_ == Component::kMissing &&
        !component_updater::IsWidevineReady() &&
        !ShouldAccessComponentUpdateService(*profile()->GetPrefs())) {
      ShowResult(Stage::kUpdatesDisabled);
      return;
    }

    SetStage(Stage::kInstalling);
    if (installing_) {
      return;
    }

    installing_ = true;
    auto* updater = g_browser_process->component_updater();
    observation_.Observe(updater);

    // Finish asynchronously, as this may run while the prompt handles a click.
    component_updater::EnsureWidevineInstalled(
        updater,
        base::BindPostTaskToCurrentDefault(base::BindOnce(
            &WidevineDocument::OnInstalled, weak_factory_.GetWeakPtr())));
  }

  void OnEvent(const update_client::CrxUpdateItem& item) override {
    if (!request_ || item.id != component_updater::kWidevineComponentId) {
      return;
    }

    double progress = -1;
    if (item.state == update_client::ComponentState::kDownloading &&
        item.downloaded_bytes >= 0 && item.total_bytes > 0) {
      const double fraction =
          static_cast<double>(item.downloaded_bytes) / item.total_bytes;
      progress = std::clamp(fraction, 0.0, 1.0);
    }

    request_->SetProgress(progress);
  }

  void OnInstalled(bool success) {
    installing_ = false;
    observation_.Reset();

    if (!IsWidevineAllowed(render_frame_host())) {
      SetStage(Stage::kDone);
      return;
    }

    if (!success) {
      ShowResult(ShouldAccessComponentUpdateService(*profile()->GetPrefs())
                     ? Stage::kFailed
                     : Stage::kUpdatesDisabled);
      return;
    }

#if BUILDFLAG(IS_LINUX)
    ShowResult(Stage::kRelaunch);
#else
    // The browser still has a removed CDM registered in place of this one.
    if (component_updater::IsWidevineRelaunchNeeded()) {
      ShowResult(Stage::kRelaunch);
      return;
    }

    ChromePageInfoDelegate::ShowReloadInfoBar(web_contents());
    SetStage(Stage::kDone);
#endif
  }

  // Reuses the open prompt, or shows a new one unless the user dismissed it.
  void ShowResult(Stage stage) {
    if (request_) {
      request_->SetStage(stage);
    } else if (!prompt_dismissed_) {
      ShowRequest(RequestType::kWidevineInstall, stage);
    }
  }

  Component component_ = Component::kMissing;
  bool installing_ = false;
  bool prompt_dismissed_ = false;
  base::WeakPtr<WidevineRequest> request_;
  base::ScopedObservation<ComponentUpdateService,
                          ComponentUpdateService::Observer>
      observation_{this};
  base::WeakPtrFactory<WidevineDocument> weak_factory_{this};
};

DOCUMENT_USER_DATA_KEY_IMPL(WidevineDocument);

}  // namespace

void RequestWidevinePermission(content::RenderFrameHost& frame,
                               bool cdm_available) {
  WidevineDocument::GetOrCreateForCurrentDocument(&frame)->Request(
      cdm_available);
}

}  // namespace helium
