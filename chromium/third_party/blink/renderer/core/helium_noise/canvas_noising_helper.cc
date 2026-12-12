// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/canvas_noising_helper.h"

#include <utility>

#include "base/feature_list.h"
#include "cc/paint/paint_op.h"
#include "cc/paint/paint_op_buffer.h"
#include "third_party/blink/public/common/features.h"
#include "third_party/blink/renderer/core/execution_context/execution_context.h"
#include "third_party/blink/renderer/core/helium_noise/noise_level.h"

namespace blink {

// static
uint32_t CanvasNoisingHelper::CoverageNoiseSeed(
    ExecutionContext* execution_context) {
  if (!base::FeatureList::IsEnabled(features::kHeliumNoiseCanvas) ||
      !execution_context ||
      !execution_context->GetHeliumNoiseTokens().contains(
          HeliumNoiseFeature::kCanvas)) {
    return 0;
  }

  const uint64_t token = execution_context->GetHeliumNoiseTokens()
                             .at(HeliumNoiseFeature::kCanvas)
                             .Value();
  const uint32_t seed = static_cast<uint32_t>(token ^ (token >> 32));
  return seed ? seed : 1;
}

// static
cc::PaintRecord CanvasNoisingHelper::WithCoverageNoise(cc::PaintRecord record,
                                                       uint32_t seed) {
  if (!seed) {
    return record;
  }

  cc::PaintOpBuffer buffer;
  buffer.push<cc::DrawRecordOp>(std::move(record), /*local_ctm=*/true, seed);
  return buffer.ReleaseAsRecord();
}

// static
cc::PaintRecord CanvasNoisingHelper::WithCoverageNoise(
    cc::PaintRecord record,
    ExecutionContext* execution_context) {
  return WithCoverageNoise(std::move(record),
                           CoverageNoiseSeed(execution_context));
}

bool CanvasNoisingHelper::DrawsInSoftware(ExecutionContext* execution_context) {
  return base::FeatureList::IsEnabled(features::kHeliumNoiseCanvas) &&
         HeliumNoiseStrict(execution_context);
}

}  // namespace blink
