// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "comptime_feature_toggle.h"

#include "llvm/IR/Analysis.h"

namespace helium {

PreservedAnalyses ComptimeFeatureToggle::run(Module& module, ModuleAnalysisManager&) {
    // TODO: implement the transform pass.
    return PreservedAnalyses::all();
}

}
