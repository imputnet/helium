// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_UTILITY_IMPORTER_ARC_SIDEBAR_IMPORTER_H_
#define CHROME_UTILITY_IMPORTER_ARC_SIDEBAR_IMPORTER_H_

#include <string>
#include <vector>

#include "chrome/utility/importer/chrome_importer.h"

namespace user_data_importer {
struct ImportedBookmarkEntry;
}  // namespace user_data_importer

class ArcSidebarImporter : public ChromeImporter {
 public:
  ArcSidebarImporter();
  ArcSidebarImporter(const ArcSidebarImporter&) = delete;
  ArcSidebarImporter& operator=(const ArcSidebarImporter&) = delete;

 protected:
  ~ArcSidebarImporter() override;

  void ImportBookmarks() override;

 private:
  base::FilePath GetStorableSidebarPath() const;
  void ImportBookmarksImpl();
  std::optional<base::DictValue> LoadSidebarData(base::FilePath path) const;
};

#endif  // CHROME_UTILITY_IMPORTER_ARC_SIDEBAR_IMPORTER_H_
