// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_SEARCH_ENGINES_TEMPLATE_URL_BANG_MANAGER_H_
#define COMPONENTS_SEARCH_ENGINES_TEMPLATE_URL_BANG_MANAGER_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url_bang.h"
#include "net/base/backoff_entry.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace Bangs {

class Catalogue : public base::RefCountedThreadSafe<Catalogue> {
 public:
  explicit Catalogue(std::vector<Bang> entries);
  const std::vector<Bang> entries;

 private:
  friend class base::RefCountedThreadSafe<Catalogue>;
  ~Catalogue();
};

// Loads shared catalogue data using one profile's settings and retry policy.
// TemplateURLService owns the installed entries.
class BangManager {
 public:
  using Result = scoped_refptr<const Catalogue>;
  using Callback = base::RepeatingCallback<void(const Result&)>;

  BangManager(
      PrefService& prefs,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  ~BangManager();
  BangManager(const BangManager&) = delete;
  BangManager& operator=(const BangManager&) = delete;

  // Reports the catalogue or nullptr on failure. Retries failed network loads.
  void LoadBangs(Callback callback);

 private:
  void StartFetch();
  void OnBangsLoaded(const Result& result);

  const raw_ref<PrefService> prefs_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  Callback callback_;
  net::BackoffEntry backoff_;
  base::OneShotTimer retry_timer_;
  base::WeakPtrFactory<BangManager> weak_ptr_factory_{this};
};

}  // namespace Bangs

#endif  // COMPONENTS_SEARCH_ENGINES_TEMPLATE_URL_BANG_MANAGER_H_
