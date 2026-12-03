// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_ENGINE_CUSTOM_SYNC_BACKEND_H_
#define COMPONENTS_SYNC_ENGINE_CUSTOM_SYNC_BACKEND_H_

#include <memory>

namespace syncer {

class CancelationSignal;
class ServerConnectionManager;

// Sync-engine factory for an embedder-provided backend.
class CustomSyncBackend {
 public:
  CustomSyncBackend() = default;
  CustomSyncBackend(const CustomSyncBackend&) = delete;
  CustomSyncBackend& operator=(const CustomSyncBackend&) = delete;
  virtual ~CustomSyncBackend() = default;

  virtual std::unique_ptr<ServerConnectionManager> CreateConnectionManager(
      CancelationSignal* cancelation_signal) = 0;
};

}  // namespace syncer

#endif  // COMPONENTS_SYNC_ENGINE_CUSTOM_SYNC_BACKEND_H_
