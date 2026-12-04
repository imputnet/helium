// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/helium_pins_navigation_throttle.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/frame_tree_node_id.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace helium_pins {

namespace {

// Returns the controller of the tab navigated by handle if it is a
// persistent pin.
HeliumPinsTabController* GetNavigatedPinController(
    content::NavigationHandle& handle) {
  return GetPersistentPinController(
      tabs::TabInterface::MaybeGetFromContents(handle.GetWebContents()));
}

// Returns whether handle returns to a page that was already in the tab.
bool IsNavigationToExistingEntry(content::NavigationHandle& handle) {
  return handle.IsHistory() ||
         handle.GetReloadType() != content::ReloadType::NONE ||
         handle.GetRestoreType() == content::RestoreType::kRestored;
}

// Returns whether handle should open outside of the pin of controller that it
// navigates.
bool ShouldOpenOutsidePin(content::NavigationHandle& handle,
                          HeliumPinsTabController& controller) {
  // POST requests can't be repeated in another tab.
  if (handle.IsPost() || IsNavigationToExistingEntry(handle)) {
    return false;
  }

  // Without a user gesture, the new tab would be blocked as a popup, so e.g.
  // script redirects stay in the pin.
  if (!handle.HasUserGesture()) {
    return false;
  }

  return IsOutsidePin(&controller.tab(), handle.GetURL());
}

void ReturnTabToPinnedUrl(tabs::TabHandle handle) {
  if (HeliumPinsTabController* controller =
          HeliumPinsTabController::From(handle.Get())) {
    controller->ReturnToPinnedUrl();
  }
}

// Replaces handle with the pinned URL if it reloads the last page of a
// reactivated pin. The return is used up even if that page is the pinned URL,
// so later reloads stay on their page. Returns whether handle is replaced.
bool ReplaceReloadWithReturn(content::NavigationHandle& handle,
                             HeliumPinsTabController& controller) {
  if (!controller.return_on_activation() ||
      !IsNavigationToExistingEntry(handle)) {
    return false;
  }

  controller.SetReturnOnActivation(false);

  // A POST response can only be restored from the cache, so the pinned URL is
  // loaded again even if it's the same page.
  if (!handle.IsPost() &&
      GetPinnableUrlForNavigation(handle) == controller.pinned_url()) {
    return false;
  }

  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&ReturnTabToPinnedUrl, controller.tab().GetHandle()));
  return true;
}

}  // namespace

// static
void HeliumPinsNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry) {
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  if ((handle.IsInPrimaryMainFrame() || handle.IsInPrerenderedMainFrame()) &&
      GetNavigatedPinController(handle)) {
    registry.AddThrottle(
        std::make_unique<HeliumPinsNavigationThrottle>(registry));
  }
}

HeliumPinsNavigationThrottle::HeliumPinsNavigationThrottle(
    content::NavigationThrottleRegistry& registry)
    : content::NavigationThrottle(registry) {}

HeliumPinsNavigationThrottle::~HeliumPinsNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
HeliumPinsNavigationThrottle::WillStartRequest() {
  content::NavigationHandle& handle = *navigation_handle();
  HeliumPinsTabController* const controller = GetNavigatedPinController(handle);
  if (!controller || !controller->pinned_url().is_valid()) {
    return PROCEED;
  }

  // Prerendered pages are shown without running throttles again, so pages that
  // would open outside the pin aren't prerendered in it.
  if (handle.IsInPrerenderedMainFrame()) {
    return IsOutsidePin(&controller->tab(), handle.GetURL()) ? CANCEL : PROCEED;
  }

  if (ReplaceReloadWithReturn(handle, *controller)) {
    return CANCEL_AND_IGNORE;
  }

  if (!ShouldOpenOutsidePin(handle, *controller)) {
    return PROCEED;
  }

  // Keep the request's referrer, initiator and user gesture, and the source
  // view of view-source: URLs.
  content::OpenURLParams params =
      content::OpenURLParams::FromNavigationHandle(&handle);
  params.url = GetPinnableUrlForNavigation(handle);
  params.frame_tree_node_id = content::FrameTreeNodeId();
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  handle.GetWebContents()->OpenURL(std::move(params),
                                   /*navigation_handle_callback=*/{});
  return CANCEL_AND_IGNORE;
}

content::NavigationThrottle::ThrottleCheckResult
HeliumPinsNavigationThrottle::WillCommitWithoutUrlLoader() {
  // Pins can also be reactivated at pages that load without a request, e.g.
  // about:blank.
  content::NavigationHandle& handle = *navigation_handle();
  HeliumPinsTabController* const controller = GetNavigatedPinController(handle);
  if (!controller || !controller->pinned_url().is_valid()) {
    return PROCEED;
  }

  return ReplaceReloadWithReturn(handle, *controller) ? CANCEL_AND_IGNORE
                                                      : PROCEED;
}

const char* HeliumPinsNavigationThrottle::GetNameForLogging() {
  return "HeliumPinsNavigationThrottle";
}

}  // namespace helium_pins
