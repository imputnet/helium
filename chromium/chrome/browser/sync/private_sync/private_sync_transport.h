// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_SYNC_PRIVATE_SYNC_PRIVATE_SYNC_TRANSPORT_H_
#define CHROME_BROWSER_SYNC_PRIVATE_SYNC_PRIVATE_SYNC_TRANSPORT_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/sync/private_sync/private_sync_provider_host.h"
#include "components/sync/engine/sync_vault/sync_vault_transport.h"

namespace browser_sync {

syncer::SyncVaultTransportError ToSyncVaultTransportError(
    PrivateSyncProviderHost::Error error);

// Stores a vault through a provider. The requests run on the UI thread, and
// block the calling sequence, which must be another one.
class PrivateSyncTransport : public syncer::SyncVaultTransport {
 public:
  // Must be created on the UI thread.
  PrivateSyncTransport(PrivateSyncProviderHost* host,
                       std::string provider_id,
                       std::string vault_uuid);
  PrivateSyncTransport(const PrivateSyncTransport&) = delete;
  PrivateSyncTransport& operator=(const PrivateSyncTransport&) = delete;
  ~PrivateSyncTransport() override;

  // syncer::SyncVaultTransport:
  void SetCancelationSignal(syncer::CancelationSignal* signal) override;
  ReadResult ReadObject(const std::string& object_id,
                        size_t maximum_bytes) override;
  WriteResult WriteObject(const std::string& object_id,
                          std::optional<std::string> expected_revision,
                          std::vector<uint8_t> data,
                          std::optional<uint32_t> retention_epoch) override;
  void CollectEpochsBefore(uint32_t minimum_retained_epoch,
                           CollectCallback callback) override;

 private:
  using Host = PrivateSyncProviderHost;
  using Request =
      base::OnceCallback<void(Host& host, Host::ResponseCallback callback)>;

  Host::Response Run(Request request);

  const base::WeakPtr<Host> host_;
  const std::string provider_id_;
  const std::string vault_uuid_;
  const scoped_refptr<base::SequencedTaskRunner> ui_task_runner_;
  raw_ptr<syncer::CancelationSignal> cancelation_signal_ = nullptr;
};

}  // namespace browser_sync

#endif  // CHROME_BROWSER_SYNC_PRIVATE_SYNC_PRIVATE_SYNC_TRANSPORT_H_
