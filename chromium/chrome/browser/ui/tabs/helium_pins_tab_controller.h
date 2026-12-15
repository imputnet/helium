// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_HELIUM_PINS_TAB_CONTROLLER_H_
#define CHROME_BROWSER_UI_TABS_HELIUM_PINS_TAB_CONTROLLER_H_

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ref.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "url/gurl.h"

class Profile;

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace helium_pins {

// Persistent pin state of a tab: its pin list entry and pinned URL. Kept on the
// tab so it survives discards, and mirrored into session extra data.
class HeliumPinsTabController : public content::WebContentsObserver {
 public:
  explicit HeliumPinsTabController(tabs::TabInterface& tab);
  HeliumPinsTabController(const HeliumPinsTabController&) = delete;
  HeliumPinsTabController& operator=(const HeliumPinsTabController&) = delete;
  ~HeliumPinsTabController() override;

  DECLARE_USER_DATA(HeliumPinsTabController);

  static HeliumPinsTabController* From(tabs::TabInterface* tab);

  // Holds the pin state from a restored tab's extra_data until the tab's
  // controller is created.
  static void StashRestoredState(
      content::WebContents* contents,
      const std::map<std::string, std::string>& extra_data);

  // Returns the storage partition of the container of the pin that a restored
  // tab with extra_data belongs to, if any.
  static std::optional<content::StoragePartitionConfig>
  GetRestoredStoragePartitionConfig(
      Profile* profile,
      const std::map<std::string, std::string>& extra_data);

  // Returns the session extra data for the tab holding contents, or an empty
  // map if it isn't a persistent pin.
  static std::map<std::string, std::string> GetSessionExtraData(
      content::WebContents* contents);

  tabs::TabInterface& tab() { return *tab_; }

  // Returns whether the tab is pinned and in the profile's pin list.
  bool IsLinkedPin() const;

  const std::string& pin_id() const { return pin_id_; }
  const GURL& pinned_url() const { return pinned_url_; }

  // Links the tab to the pin list entry id with the pinned URL url.
  void SetPin(const std::string& id, const GURL& url);

  // Replaces the pinned URL.
  void SetPinnedUrl(const GURL& url);

  // Unlinks the tab from the pin list.
  void ClearPin();

  // Whether the tab loads its pinned URL instead of its last page when it's
  // activated while hibernated.
  bool return_on_activation() const { return return_on_activation_; }
  void SetReturnOnActivation(bool return_on_activation);

  // Navigates the tab to its pinned URL, unless it's already there, and
  // clears return_on_activation().
  void ReturnToPinnedUrl();

  // Makes the pinned URL follow the first page the tab commits, for pins taken
  // before it committed one, e.g. while it was redirecting.
  void FollowFirstCommit();

 private:
  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override;

  void OnDidActivate(tabs::TabInterface* tab);
  void OnDidInsert(tabs::TabInterface* tab);
  void OnPinnedStateChanged(tabs::TabInterface* tab, bool pinned);

  // Returns the pin state as session extra data. The pin id is empty for tabs
  // without a pin, which clears previously persisted data.
  std::map<std::string, std::string> GetExtraData() const;

  // Writes the pin state to the session of the window holding the tab.
  void PersistSessionData();

  const raw_ref<tabs::TabInterface> tab_;

  std::string pin_id_;
  GURL pinned_url_;
  bool return_on_activation_ = false;

  std::vector<base::CallbackListSubscription> tab_subscriptions_;
  ui::ScopedUnownedUserData<HeliumPinsTabController> scoped_unowned_user_data_;
};

}  // namespace helium_pins

#endif  // CHROME_BROWSER_UI_TABS_HELIUM_PINS_TAB_CONTROLLER_H_
