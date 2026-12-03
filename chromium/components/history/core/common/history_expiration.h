// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_HISTORY_CORE_COMMON_HISTORY_EXPIRATION_H_
#define COMPONENTS_HISTORY_CORE_COMMON_HISTORY_EXPIRATION_H_

#include "base/time/time.h"

namespace history {

// Visits older than this are no longer retained locally or by private Sync
// backends.
inline constexpr base::TimeDelta kHistoryExpirationThreshold = base::Days(90);

}  // namespace history

#endif  // COMPONENTS_HISTORY_CORE_COMMON_HISTORY_EXPIRATION_H_
