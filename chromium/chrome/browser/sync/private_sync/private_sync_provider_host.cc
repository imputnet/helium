// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/sync/private_sync/private_sync_provider_host.h"

namespace browser_sync {

PrivateSyncProviderHost::Result::Result() = default;
PrivateSyncProviderHost::Result::Result(Result&&) = default;
PrivateSyncProviderHost::Result& PrivateSyncProviderHost::Result::operator=(
    Result&&) = default;
PrivateSyncProviderHost::Result::~Result() = default;

}  // namespace browser_sync
