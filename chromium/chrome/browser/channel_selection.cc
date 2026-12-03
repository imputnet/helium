// Copyright 2025 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include <string>

#include "base/command_line.h"
#include "chrome/browser/channel_selection.h"

namespace helium {

std::string GetSelectedChannel() {
  auto* command_line = base::CommandLine::ForCurrentProcess();

  if (command_line->HasSwitch(kChannelCommandLine)) {
    std::string override_channel =
        command_line->GetSwitchValueASCII(kChannelCommandLine);

    if ((override_channel == kChannelStable) ||
        (override_channel == kChannelBeta)) {
      return override_channel;
    }
  }

  return kChannelStable;
}

}  // namespace helium
