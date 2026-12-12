// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_BROWSER_HELIUM_NOISE_NOISE_TOKEN_DATA_H_
#define CONTENT_BROWSER_HELIUM_NOISE_NOISE_TOKEN_DATA_H_

#include <optional>

#include "base/containers/flat_map.h"
#include "base/supports_user_data.h"
#include "content/common/content_export.h"
#include "content/public/browser/storage_partition_config.h"
#include "third_party/blink/public/common/helium_noise/noise_token.h"

namespace blink {
class StorageKey;
}  // namespace blink

namespace net {
class SchemefulSite;
}  // namespace net

namespace url {
class Origin;
}  // namespace url

namespace content {

class BrowserContext;

// A user data class that generates and stores BrowserContext-associated noise
// tokens used for noising fingerprintable data.
class CONTENT_EXPORT HeliumNoiseTokenData
    : public base::SupportsUserData::Data {
 public:
  HeliumNoiseTokenData();
  ~HeliumNoiseTokenData() override;

  // Gets a map of BrowserContext-associated & feature-specific noise tokens
  // derived from `top_level_site`, as far as `level` hands them out. Deriving
  // from the site rather than the origin keeps tokens consistent between pages
  // and workers, which only know the top-level site through their StorageKey.
  // If the site is opaque, a random value will be used instead.
  static blink::HeliumNoiseTokenMap GetTokens(
      BrowserContext* context,
      const StoragePartitionConfig& storage_partition_config,
      const net::SchemefulSite& top_level_site,
      blink::HeliumNoiseLevel level);

  // Gets the noise tokens for a main frame document with `origin`. Opaque
  // origins use the site of their precursor origin, so that sandboxed
  // documents don't get fresh tokens on every load. Returns an empty map if
  // noising is disabled for the origin.
  static blink::HeliumNoiseTokenMap GetTokensForMainFrame(
      BrowserContext* context,
      const StoragePartitionConfig& storage_partition_config,
      const url::Origin& origin);

  // Gets the noise tokens for a service worker with `storage_key`. Service
  // workers can start without any client, so the top-level origin that noising
  // settings are keyed by is approximated from the StorageKey. Returns an empty
  // map if noising is disabled for the worker's top-level context.
  static blink::HeliumNoiseTokenMap GetTokensForWorker(
      BrowserContext* context,
      const StoragePartitionConfig& storage_partition_config,
      const blink::StorageKey& storage_key);

  // Regenerates the noise tokens of the StoragePartition with
  // `storage_partition_config`, or of all of them if it's not set.
  static void RegenerateTokens(
      BrowserContext* context,
      const std::optional<StoragePartitionConfig>& storage_partition_config);

 private:
  // Helper to get or create HeliumNoiseTokenData for a BrowserContext.
  static HeliumNoiseTokenData* GetBrowserTokens(
      BrowserContext* context);

  // Gets or creates the noise tokens of a StoragePartition.
  const blink::HeliumNoiseTokenMap& GetSessionTokens(
      const StoragePartitionConfig& storage_partition_config);

  // Map of noise tokens per feature for each StoragePartition.
  base::flat_map<StoragePartitionConfig, blink::HeliumNoiseTokenMap>
      session_tokens_;
};

}  // namespace content

#endif  // CONTENT_BROWSER_HELIUM_NOISE_NOISE_TOKEN_DATA_H_
