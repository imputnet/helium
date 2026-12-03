// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_HELIUM_SERVICES_SCHEMA_H_
#define COMPONENTS_HELIUM_SERVICES_SCHEMA_H_

#include "base/component_export.h"
#include "base/containers/fixed_flat_map.h"
#include "components/prefs/pref_service.h"

namespace helium {

inline constexpr int kHeliumCurrentSchemaVersion = 1;

using ServicesChangelog = const base::
    fixed_flat_map<int, std::string_view, kHeliumCurrentSchemaVersion>;

#define EX COMPONENT_EXPORT(HELIUM)

EX bool HasAcceptedSchema(const PrefService& prefs, int version);
EX void AcceptCurrentSchema(PrefService& prefs);
EX bool ShouldShowSchemaNotification(const PrefService& prefs);
EX ServicesChangelog& GetChangelog();

#undef EX

}  // namespace helium

#endif  // COMPONENTS_HELIUM_SERVICES_SCHEMA_H_
