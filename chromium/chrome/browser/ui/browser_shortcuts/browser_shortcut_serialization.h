// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERIALIZATION_H_
#define CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERIALIZATION_H_

#include <optional>
#include <string>

#include "ui/base/accelerators/accelerator.h"

namespace browser_shortcuts {

std::optional<ui::Accelerator> AcceleratorFromString(
    const std::string& serialized);

std::string AcceleratorToString(const ui::Accelerator& accelerator);

std::u16string AcceleratorToDisplayString(const ui::Accelerator& accelerator);

std::optional<std::string> NormalizeAcceleratorString(
    const std::string& serialized);

bool IsValidAcceleratorString(const std::string& serialized);

}  // namespace browser_shortcuts

#endif  // CHROME_BROWSER_UI_BROWSER_SHORTCUTS_BROWSER_SHORTCUT_SERIALIZATION_H_
