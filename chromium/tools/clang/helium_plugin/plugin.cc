// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "llvm/Passes/OptimizationLevel.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Plugins/PassPlugin.h"
#include "comptime_feature_toggle.h"

using namespace llvm;
using namespace helium;

extern "C" LLVM_ATTRIBUTE_WEAK LLVM_ALWAYS_EXPORT PassPluginLibraryInfo llvmGetPassPluginInfo() {
	return {LLVM_PLUGIN_API_VERSION, "Helium Compiler Plugin", "1337", [](PassBuilder& PB) {
		PB.registerFullLinkTimeOptimizationEarlyEPCallback([](ModulePassManager& MPM, OptimizationLevel) {
			MPM.addPass(ComptimeFeatureToggle());
		});
	}};
}
