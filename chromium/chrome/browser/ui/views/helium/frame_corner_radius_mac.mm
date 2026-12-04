// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/helium/frame_corner_radius.h"

int GetSystemWindowRadius() {
  if (@available(macOS 26, *)) {
    return 17;
  }
  return 12;
}
