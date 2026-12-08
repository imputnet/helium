// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/sync/private_sync/private_sync_transport.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/memory/ref_counted.h"
#include "base/synchronization/lock.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/bind_post_task.h"
#include "base/threading/thread_restrictions.h"
#include "components/sync/engine/cancelation_signal.h"

namespace syncer {

class [[maybe_unused,
        nodiscard]] SyncVaultTransportScopedAllowBaseSyncPrimitives
    : public base::ScopedAllowBaseSyncPrimitives {};

}  // namespace syncer

namespace browser_sync {

namespace {

using Host = PrivateSyncProviderHost;
using Error = Host::Error;

Host::Response Aborted() {
  return base::unexpected(Host::Failure{Error::kAborted});
}

// Receives a response on the UI thread, or the cancelation of the waiting
// sequence, whichever happens first.
class Waiter : public base::RefCountedThreadSafe<Waiter>,
               public syncer::CancelationSignal::Observer {
 public:
  void Complete(Host::Response response) {
    base::AutoLock lock(lock_);
    if (!response_) {
      response_ = std::move(response);
      done_.Signal();
    }
  }

  void Wait() { done_.Wait(); }
  bool IsDone() const { return done_.IsSignaled(); }

  Host::Response TakeResponse() {
    base::AutoLock lock(lock_);
    return std::move(*response_);
  }

  // syncer::CancelationSignal::Observer:
  void OnCancelationSignalReceived() override { Complete(Aborted()); }

 private:
  friend class base::RefCountedThreadSafe<Waiter>;
  ~Waiter() override = default;

  base::Lock lock_;
  base::WaitableEvent done_;
  std::optional<Host::Response> response_ GUARDED_BY(lock_);
};

}  // namespace

syncer::SyncVaultTransportError ToSyncVaultTransportError(Error error) {
  switch (error) {
    case Error::kAuthRequired:
      return syncer::SyncVaultTransportError::kAuthenticationRequired;
    case Error::kConflict:
      return syncer::SyncVaultTransportError::kConflict;
    case Error::kNetworkError:
      return syncer::SyncVaultTransportError::kNetworkError;
    case Error::kQuotaExceeded:
      return syncer::SyncVaultTransportError::kQuotaExceeded;
    case Error::kAccessDenied:
      return syncer::SyncVaultTransportError::kAccessDenied;
    case Error::kInvalidData:
      return syncer::SyncVaultTransportError::kInvalidData;
    case Error::kUnsupported:
      return syncer::SyncVaultTransportError::kUnsupported;
    case Error::kAborted:
      return syncer::SyncVaultTransportError::kAborted;
    case Error::kNotFound:
    case Error::kTemporaryError:
      return syncer::SyncVaultTransportError::kTemporaryError;
  }
}

PrivateSyncTransport::PrivateSyncTransport(Host* host,
                                           std::string provider_id,
                                           std::string vault_uuid)
    : host_(host->GetWeakPtr()),
      provider_id_(std::move(provider_id)),
      vault_uuid_(std::move(vault_uuid)),
      ui_task_runner_(base::SequencedTaskRunner::GetCurrentDefault()) {}

PrivateSyncTransport::~PrivateSyncTransport() = default;

void PrivateSyncTransport::SetCancelationSignal(
    syncer::CancelationSignal* signal) {
  cancelation_signal_ = signal;
}

PrivateSyncTransport::ReadResult PrivateSyncTransport::ReadObject(
    const std::string& object_id,
    size_t maximum_bytes) {
  Host::Response response = Run(base::BindOnce(
      [](std::string provider_id, std::string vault_uuid, std::string object_id,
         size_t maximum_bytes, Host& host, Host::ResponseCallback callback) {
        host.ReadObject(provider_id, vault_uuid, object_id, maximum_bytes,
                        std::move(callback));
      },
      provider_id_, vault_uuid_, object_id, maximum_bytes));
  if (!response.has_value()) {
    if (response.error().error == Error::kNotFound) {
      return std::nullopt;
    }
    return base::unexpected(ToSyncVaultTransportError(response.error().error));
  }
  return syncer::OpaqueSyncVaultObject{std::move(response->data),
                                       std::move(response->revision)};
}

PrivateSyncTransport::WriteResult PrivateSyncTransport::WriteObject(
    const std::string& object_id,
    std::optional<std::string> expected_revision,
    std::vector<uint8_t> data,
    std::optional<uint32_t> retention_epoch) {
  Host::Response response = Run(base::BindOnce(
      [](std::string provider_id, std::string vault_uuid, std::string object_id,
         std::vector<uint8_t> data,
         std::optional<std::string> expected_revision,
         std::optional<uint32_t> retention_epoch, Host& host,
         Host::ResponseCallback callback) {
        host.WriteObject(provider_id, vault_uuid, object_id, std::move(data),
                         std::move(expected_revision), retention_epoch,
                         std::move(callback));
      },
      provider_id_, vault_uuid_, object_id, std::move(data),
      std::move(expected_revision), retention_epoch));
  if (!response.has_value()) {
    return base::unexpected(ToSyncVaultTransportError(response.error().error));
  }
  return std::move(response->revision);
}

void PrivateSyncTransport::CollectEpochsBefore(uint32_t minimum_retained_epoch,
                                               CollectCallback callback) {
  // Collection does not block: the reply returns to this sequence.
  auto reply = base::BindPostTaskToCurrentDefault(base::BindOnce(
      [](CollectCallback callback, Host::Response response) {
        if (!response.has_value()) {
          std::move(callback).Run(base::unexpected(
              ToSyncVaultTransportError(response.error().error)));
          return;
        }
        std::move(callback).Run(base::ok());
      },
      std::move(callback)));
  ui_task_runner_->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<Host> host, std::string provider_id,
                        std::string vault_uuid, uint32_t epoch,
                        Host::ResponseCallback reply) {
                       if (!host) {
                         std::move(reply).Run(Aborted());
                         return;
                       }
                       host->CollectEpochs(provider_id, vault_uuid, epoch,
                                           std::move(reply));
                     },
                     host_, provider_id_, vault_uuid_, minimum_retained_epoch,
                     std::move(reply)));
}

Host::Response PrivateSyncTransport::Run(Request request) {
  CHECK(!ui_task_runner_->RunsTasksInCurrentSequence());
  auto waiter = base::MakeRefCounted<Waiter>();
  const bool registered = cancelation_signal_ &&
                          cancelation_signal_->TryRegisterHandler(waiter.get());
  if (cancelation_signal_ && !registered) {
    return Aborted();
  }
  const bool posted = ui_task_runner_->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<Host> host, Request request,
                        scoped_refptr<Waiter> waiter) {
                       // Sync may have stopped while this was queued.
                       if (!host || waiter->IsDone()) {
                         waiter->Complete(Aborted());
                         return;
                       }
                       std::move(request).Run(
                           *host, base::BindOnce(&Waiter::Complete, waiter));
                     },
                     host_, std::move(request), waiter));
  if (!posted) {
    waiter->Complete(Aborted());
  }
  {
    // The service fails requests that take too long, and the engine signals
    // cancelation when it shuts down.
    syncer::SyncVaultTransportScopedAllowBaseSyncPrimitives allow_wait;
    waiter->Wait();
  }
  if (registered) {
    cancelation_signal_->UnregisterHandler(waiter.get());
  }
  return waiter->TakeResponse();
}

}  // namespace browser_sync
