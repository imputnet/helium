// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_MEDIA_HELIUM_WIDEVINE_PERMISSION_H_
#define CHROME_BROWSER_MEDIA_HELIUM_WIDEVINE_PERMISSION_H_

#include <optional>
#include <string>
#include <utility>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "components/permissions/permission_decision.h"
#include "components/permissions/permission_prompt_decision.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_data.h"
#include "components/permissions/request_type.h"

namespace content {
class RenderFrameHost;
}

namespace helium {

// The Widevine permission prompt. It stays open while Widevine is installed
// and then reports the result.
class WidevineRequest final : public permissions::PermissionRequest {
 public:
  enum class Stage {
    kAsk,
    kInstalling,
    kFailed,
    // Component updates are turned off, so Widevine can't be downloaded.
    kUpdatesDisabled,
    kRelaunch,
    // The prompt closes itself.
    kDone,
  };

  // Sets `keep_open` if the prompt has more to show after being accepted.
  using AcceptedCallback = base::RepeatingCallback<void(bool* keep_open)>;
  using ClosedCallback = base::OnceCallback<
      void(Stage stage, PermissionDecision decision, bool block_by_default)>;

  WidevineRequest(content::RenderFrameHost& frame,
                  permissions::RequestType type,
                  Stage stage,
                  AcceptedCallback accepted,
                  ClosedCallback closed);
  ~WidevineRequest() override;

  Stage stage() const { return stage_; }
  // The download progress from 0 to 1, or negative if it is unknown.
  double progress() const { return progress_; }
  bool block_by_default() const { return block_by_default_; }
  void set_block_by_default(bool block) { block_by_default_ = block; }

  // Sets a callback that runs after each stage or progress change. Called by
  // the prompt view.
  void SetObserver(base::RepeatingClosure observer) {
    observer_ = std::move(observer);
  }

  // Returns true if the prompt should stay open.
  bool OnAccepted() {
    bool keep_open = false;
    accepted_.Run(&keep_open);
    return keep_open;
  }

  void SetStage(Stage stage);
  void SetProgress(double progress);

  base::WeakPtr<WidevineRequest> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // permissions::PermissionRequest:
  std::u16string GetMessageTextFragment() const override;
  std::optional<std::u16string> GetAllowAlwaysText() const override;
  std::optional<std::u16string> GetBlockText() const override;

 private:
  void Decided(const permissions::PermissionPromptDecision& decision,
               const permissions::PermissionRequestData& data);

  Stage stage_;
  double progress_ = -1;
  bool block_by_default_ = false;
  AcceptedCallback accepted_;
  ClosedCallback closed_;
  base::RepeatingClosure observer_;
  base::WeakPtrFactory<WidevineRequest> weak_factory_{this};
};

// Called when the document in `frame` asks for Widevine. May prompt the user
// to allow it or to install it. `cdm_available` is whether a Widevine CDM is
// registered.
void RequestWidevinePermission(content::RenderFrameHost& frame,
                               bool cdm_available);

}  // namespace helium

#endif  // CHROME_BROWSER_MEDIA_HELIUM_WIDEVINE_PERMISSION_H_
