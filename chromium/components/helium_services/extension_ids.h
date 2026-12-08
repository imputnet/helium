// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_HELIUM_SERVICES_EXTENSION_IDS_H_
#define COMPONENTS_HELIUM_SERVICES_EXTENSION_IDS_H_

namespace helium {

inline constexpr char kUBlockOriginWebstoreId[] =
    "cjpalhdlnbpafiamejdnhcphjbkeiagm";

// The id of imputnet/uBlock's releases, which are also its component updates.
inline constexpr char kUBlockOriginComponentId[] =
    "blockkimnmffmmiiiikgeeoohkcccoob";

inline constexpr char kUblockOriginComponentIdHashed[] =
    // SHA1(kUBlockOriginComponentId)
    "02C0B2F3F914D3DA6E279A525613DEAD8002438C";

// The id that uBlock Origin had before it came with component updates.
// Profiles from back then keep its data under this id until they migrate.
inline constexpr char kUBlockOriginLegacyComponentId[] =
    "blockjmkbacgjkknlgpkjjiijinjdanf";

}  // namespace helium

#endif  /* COMPONENTS_HELIUM_SERVICES_EXTENSION_IDS_H_ */
