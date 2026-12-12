<!--
  Copyright 2026 The Helium Authors
  You can use, redistribute, and/or modify this source code under
  the terms of the GPL-3.0 license that can be found in the LICENSE file.
-->

# Helium LLVM Plugin
LLVM IR pass performing transformations at compile time to systematically strip away code from the final binary without patchwork.

Currently has a single pass running during FullLTO to statically resolve features that are permanently enabled or disabled by Helium to let LLVM perform dead code elimination on code we don't use.

> [!WARNING]
> LLVM plugins are only officially supported on MacOS and Linux. Windows support is unofficial and unstable; Chromium's Clang binaries don't ship with it.
