// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/containers/containers_open_menu.h"

#include <algorithm>
#include <utility>

#include "base/memory/ptr_util.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/common/features.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "content/public/browser/storage_partition_config.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"

namespace containers {

bool CanOpenInContainer(const GURL& url) {
  return url.is_valid() && !url.SchemeIsBlob() && !url.SchemeIsFileSystem();
}

void OpenInContainer(BrowserWindowInterface* browser,
                     const std::vector<GURL>& urls,
                     const std::string& container_id,
                     std::optional<url::Origin> link_initiator_origin,
                     const content::Referrer& referrer) {
  Profile* profile = browser->GetProfile();
  const bool is_link = link_initiator_origin.has_value();

  for (const GURL& url : urls) {
    // Checked again here, since a menu's page can change while it's open.
    if (!CanOpenInContainer(url)) {
      continue;
    }

    NavigateParams params(
        browser, url,
        is_link ? ui::PAGE_TRANSITION_LINK : ui::PAGE_TRANSITION_TYPED);
    params.disposition = WindowOpenDisposition::kNewForegroundTab;
    params.initiator_origin = link_initiator_origin;
    params.referrer = referrer;
    params.started_from_context_menu = is_link;

    // The default partition is explicit, so that new tabs don't open in the
    // container picked for them in settings instead.
    params.storage_partition_config =
        container_id.empty()
            ? content::StoragePartitionConfig::CreateDefault(profile)
            : content::StoragePartitionConfig::Create(
                  profile, kContainersStoragePartitionDomain, container_id,
                  profile->IsOffTheRecord());

    Navigate(&params);
  }
}

ContainersOpenMenu::Params::Params() = default;
ContainersOpenMenu::Params::Params(Params&&) = default;
ContainersOpenMenu::Params& ContainersOpenMenu::Params::operator=(Params&&) =
    default;
ContainersOpenMenu::Params::~Params() = default;

// static
std::unique_ptr<ContainersOpenMenu> ContainersOpenMenu::MaybeCreate(
    BrowserWindowInterface* browser,
    Params params,
    const std::vector<content::WebContents*>& current_contents) {
  std::erase_if(params.urls,
                [](const GURL& url) { return !CanOpenInContainer(url); });

  if (!base::FeatureList::IsEnabled(features::kContainers) || !browser ||
      params.urls.empty()) {
    return nullptr;
  }

  auto* service =
      ContainersServiceFactory::GetForProfile(browser->GetProfile());
  if (!service || !service->ShouldShowContainerControls()) {
    return nullptr;
  }

  auto menu =
      base::WrapUnique(new ContainersOpenMenu(browser, std::move(params)));
  for (content::WebContents* contents : current_contents) {
    if (std::string id = GetContainerIdForWebContents(contents); !id.empty()) {
      menu->current_container_ids_.insert(std::move(id));
    } else {
      menu->has_current_contents_outside_containers_ = true;
    }
  }

  menu->model_ = std::make_unique<ContainersMenuModel>(*menu, *service);

  return menu;
}

ContainersOpenMenu::ContainersOpenMenu(BrowserWindowInterface* browser,
                                       Params params)
    : browser_(browser), params_(std::move(params)) {}

ContainersOpenMenu::~ContainersOpenMenu() = default;

void ContainersOpenMenu::OnContainerSelected(
    const mojom::ContainerPtr& container) {
  // A container removed while the menu was open, e.g. through sync, is only
  // opened for tabs that are already in it.
  auto* service =
      ContainersServiceFactory::GetForProfile(browser_->GetProfile());

  if (!current_container_ids_.contains(container->id) &&
      std::ranges::none_of(service->GetContainers(), [&](const auto& c) {
        return c->id == container->id;
      })) {
    return;
  }

  OpenInContainer(browser_, params_.urls, container->id,
                  params_.link_initiator_origin, GetReferrer(container->id));
}

void ContainersOpenMenu::OnNoContainerSelected() {
  OpenInContainer(browser_, params_.urls, std::string(),
                  params_.link_initiator_origin, GetReferrer(std::string()));
}

void ContainersOpenMenu::OnNewTemporaryContainerSelected() {
  auto* service =
      ContainersServiceFactory::GetForProfile(browser_->GetProfile());
  CHECK(service);

  // The URLs share one new temporary container.
  OpenInContainer(browser_, params_.urls,
                  service->CreateAndPersistTemporaryContainer()->id,
                  params_.link_initiator_origin);
}

content::Referrer ContainersOpenMenu::GetReferrer(
    const std::string& container_id) const {
  const bool all_outside_containers =
      has_current_contents_outside_containers_ &&
      current_container_ids_.empty();
  const bool all_in_container = !has_current_contents_outside_containers_ &&
                                current_container_ids_.size() == 1 &&
                                current_container_ids_.contains(container_id);
  const bool same_container =
      container_id.empty() ? all_outside_containers : all_in_container;

  return same_container ? params_.referrer : content::Referrer();
}

base::flat_set<std::string> ContainersOpenMenu::GetCurrentContainerIds() {
  return current_container_ids_;
}

bool ContainersOpenMenu::IsNoContainerChecked() {
  return has_current_contents_outside_containers_;
}

BrowserWindowInterface* ContainersOpenMenu::GetBrowserToOpenSettings() {
  return browser_;
}

float ContainersOpenMenu::GetScaleFactor() {
  return params_.scale_factor;
}

}  // namespace containers
