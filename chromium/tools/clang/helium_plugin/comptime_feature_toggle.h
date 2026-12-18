// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef TOOLS_CLANG_HELIUM_PLUGIN_COMPTIME_FEATURE_TOGGLE_H_
#define TOOLS_CLANG_HELIUM_PLUGIN_COMPTIME_FEATURE_TOGGLE_H_

#include <string>
#include <unordered_set>

#include "llvm/IR/PassManager.h"

namespace helium {

using namespace llvm;

static constexpr char kFeatureListIsEnabledQualifiedName[] = "base::FeatureList::IsEnabled";

static constexpr char kFeatureListGetStateIfOverriddenQualifiedName[] = "base::FeatureList::GetStateIfOverridden";

static constexpr char kFeatureListIsFeatureOverriddenQualifiedName[] = "base::FeatureList::IsFeatureOverridden";

static const std::unordered_set<std::string> kForceEnabledFeatures = {};

static const std::unordered_set<std::string> kForceDisabledFeatures = {};

struct ComptimeFeatureToggle : RequiredPassInfoMixin<ComptimeFeatureToggle> {
	PreservedAnalyses run(Module& module, ModuleAnalysisManager& module_analysis_manager);
};

}

#endif  // TOOLS_CLANG_HELIUM_PLUGIN_COMPTIME_FEATURE_TOGGLE_H_
