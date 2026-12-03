// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SYNC_SERVICE_SYNC_BACKEND_TYPE_H_
#define COMPONENTS_SYNC_SERVICE_SYNC_BACKEND_TYPE_H_

namespace syncer {

// Identifies the backend selected for a SyncService instance.
enum class SyncBackendType {
  // No backend is configured. Sync remains inactive while preserving local
  // metadata so a backend can be connected later.
  kDisabled,
  kLocal,
  kCustom,
};

}  // namespace syncer

#endif  // COMPONENTS_SYNC_SERVICE_SYNC_BACKEND_TYPE_H_
