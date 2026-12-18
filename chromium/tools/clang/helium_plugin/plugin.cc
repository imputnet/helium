// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "comptime_feature_toggle.h"
#include "llvm/Passes/OptimizationLevel.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Plugins/PassPlugin.h"
#include "llvm/Pass.h"

using namespace llvm;
using namespace helium;

extern "C" LLVM_ATTRIBUTE_WEAK LLVM_ALWAYS_EXPORT PassPluginLibraryInfo llvmGetPassPluginInfo() {
	return {LLVM_PLUGIN_API_VERSION, "Helium Compiler Plugin", "1337", [](PassBuilder& PB) {
        PB.registerPipelineEarlySimplificationEPCallback([](ModulePassManager& MPM, OptimizationLevel, ThinOrFullLTOPhase phase) {
            // For ThinLTO builds, this pass is the only one worth considering because it runs BEFORE EliminateAvailableExternallyPass.
            // EliminateAvailableExternallyPass erases the `kFeature` constants, whereas before they're available within the IR for inspection.
            if (phase == ThinOrFullLTOPhase::ThinLTOPostLink || phase == ThinOrFullLTOPhase::FullLTOPostLink)
			    MPM.addPass(ComptimeFeatureToggle());
		});
	}};
}
