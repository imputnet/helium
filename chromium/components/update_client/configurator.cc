// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/update_client/configurator.h"

namespace update_client {

std::optional<CupKey> Configurator::GetCupKey(const GURL& url) const {
  return std::nullopt;
}

}  // namespace update_client
