// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.
// -----------------------------------------------------------------------
// Copyright 2025 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/browser/helium_noise/noise_token_data.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/feature_list.h"
#include "base/numerics/byte_conversions.h"
#include "base/rand_util.h"
#include "base/unguessable_token.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/content_browser_client.h"
#include "content/public/common/content_client.h"
#include "crypto/hash.h"
#include "net/base/schemeful_site.h"
#include "third_party/blink/public/common/features.h"
#include "third_party/blink/public/common/storage_key/storage_key.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {

namespace {
const void* const kBrowserContextNoiseTokenKeys =
    &kBrowserContextNoiseTokenKeys;

// FNV constants
// https://datatracker.ietf.org/doc/html/draft-eastlake-fnv#name-fnv-constants
constexpr uint64_t kFnvPrime = 0x00000100000001b3;
constexpr uint64_t kFnvOffset = 0xcbf29ce484222325;

// Derives a token by combining a browser context token with a site-specific
// string. This makes tokens unique per-site, but consistent within
// the same BrowserContext.
blink::HeliumNoiseToken DeriveTokenFromSite(blink::HeliumNoiseToken token,
                                            std::string_view site) {
  uint64_t token_hash = kFnvOffset;
  crypto::hash::Hasher hasher(crypto::hash::kSha256);

  hasher.Update(base::U64ToLittleEndian(token.Value()));
  hasher.Update(base::as_byte_span(site));

  std::array<uint8_t, crypto::hash::kSha256Size> digest;
  hasher.Finish(digest);

  token_hash ^= base::U64FromLittleEndian(base::span(digest).first<8>());
  token_hash *= kFnvPrime;

  return blink::HeliumNoiseToken(token_hash);
}

// The level set by the embedder, or the strict one where its flag forces it.
blink::HeliumNoiseLevel LevelFor(BrowserContext* context, const GURL& url) {
  if (!base::FeatureList::IsEnabled(blink::features::kHeliumNoise)) {
    return blink::HeliumNoiseLevel::kOff;
  }

  const blink::HeliumNoiseLevel level =
      GetContentClient()->browser()->HeliumNoiseLevel(context, url);
  if (level != blink::HeliumNoiseLevel::kOff &&
      base::FeatureList::IsEnabled(blink::features::kHeliumNoiseStrict)) {
    return blink::HeliumNoiseLevel::kStrict;
  }
  return level;
}
}  // namespace

HeliumNoiseTokenData::HeliumNoiseTokenData() = default;

HeliumNoiseTokenData::~HeliumNoiseTokenData() = default;

// static
HeliumNoiseTokenData* HeliumNoiseTokenData::GetBrowserTokens(
    BrowserContext* context) {
  HeliumNoiseTokenData* data = static_cast<HeliumNoiseTokenData*>(
      context->GetUserData(&kBrowserContextNoiseTokenKeys));

  if (data != nullptr) {
    return data;
  }

  auto new_data = std::make_unique<HeliumNoiseTokenData>();
  data = new_data.get();
  context->SetUserData(&kBrowserContextNoiseTokenKeys, std::move(new_data));

  return data;
}

const blink::HeliumNoiseTokenMap& HeliumNoiseTokenData::GetSessionTokens(
    const StoragePartitionConfig& storage_partition_config) {
  auto [it, inserted] =
      session_tokens_.try_emplace(storage_partition_config);

  if (inserted) {
    it->second[blink::HeliumNoiseFeature::kCanvas] =
        blink::HeliumNoiseToken(base::RandUint64());
    it->second[blink::HeliumNoiseFeature::kAudio] =
        blink::HeliumNoiseToken(base::RandUint64());
    it->second[blink::HeliumNoiseFeature::kHardware] =
        blink::HeliumNoiseToken(base::RandUint64());
    it->second[blink::HeliumNoiseFeature::kStrict] =
        blink::HeliumNoiseToken(base::RandUint64());
  }

  return it->second;
}

// static
blink::HeliumNoiseTokenMap HeliumNoiseTokenData::GetTokens(
    BrowserContext* context,
    const StoragePartitionConfig& storage_partition_config,
    const net::SchemefulSite& top_level_site,
    blink::HeliumNoiseLevel level) {
  if (level == blink::HeliumNoiseLevel::kOff) {
    return blink::HeliumNoiseTokenMap();
  }

  HeliumNoiseTokenData* data = GetBrowserTokens(context);

  std::string site = !top_level_site.opaque()
                         ? top_level_site.Serialize()
                         : base::UnguessableToken::Create().ToString();

  blink::HeliumNoiseTokenMap result;
  for (const auto& [feature, session_token] :
       data->GetSessionTokens(storage_partition_config)) {
    if (feature == blink::HeliumNoiseFeature::kStrict &&
        level != blink::HeliumNoiseLevel::kStrict) {
      continue;
    }
    result.insert({feature, DeriveTokenFromSite(session_token, site)});
  }

  return result;
}

// static
blink::HeliumNoiseTokenMap HeliumNoiseTokenData::GetTokensForMainFrame(
    BrowserContext* context,
    const StoragePartitionConfig& storage_partition_config,
    const url::Origin& origin) {
  // An origin without a precursor results in an opaque origin, which falls
  // back to a random token in GetTokens().
  const url::Origin site_origin =
      url::Origin::Create(origin.GetTupleOrPrecursorTupleIfOpaque().GetURL());
  return GetTokens(context, storage_partition_config,
                   net::SchemefulSite(site_origin),
                   LevelFor(context, site_origin.GetURL()));
}

// static
blink::HeliumNoiseTokenMap HeliumNoiseTokenData::GetTokensForWorker(
    BrowserContext* context,
    const StoragePartitionConfig& storage_partition_config,
    const blink::StorageKey& storage_key) {
  // Use the StorageKey that third-party storage partitioning would produce, so
  // that third-party workers stay keyed by the embedding site even when
  // partitioning is disabled.
  const blink::StorageKey partitioned_key =
      storage_key.CopyWithForceEnabledThirdPartyStoragePartitioning();

  // Noising settings are keyed by the top-level origin, which StorageKey
  // doesn't store. A first-party StorageKey only guarantees that the worker's
  // origin is same-site with the top-level frame, but that origin is usually
  // the top-level origin itself, so use it as the closest match. Otherwise,
  // fall back to the top-level site.
  const GURL top_level_url = partitioned_key.IsFirstPartyContext()
                                 ? partitioned_key.origin().GetURL()
                                 : partitioned_key.top_level_site().GetURL();
  return GetTokens(context, storage_partition_config,
                   partitioned_key.top_level_site(),
                   LevelFor(context, top_level_url));
}

// static
void HeliumNoiseTokenData::RegenerateTokens(
    BrowserContext* context,
    const std::optional<StoragePartitionConfig>& storage_partition_config) {
  // Tokens are created again the next time they're needed.
  HeliumNoiseTokenData* data = GetBrowserTokens(context);

  if (storage_partition_config) {
    data->session_tokens_.erase(*storage_partition_config);
  } else {
    data->session_tokens_.clear();
  }
}

}  // namespace content
