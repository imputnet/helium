// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/helium_noise/gpu_model.h"

#include <stdint.h>

#include <optional>
#include <string>
#include <string_view>

#include "base/containers/adapters.h"
#include "base/feature_list.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "build/build_config.h"
#include "third_party/blink/public/common/features.h"
#include "third_party/blink/public/common/helium_noise/gpu_id.h"
#include "third_party/blink/public/common/helium_noise/noise_token.h"
#include "third_party/blink/renderer/core/execution_context/execution_context.h"
#include "third_party/blink/renderer/core/helium_noise/gpu_models.h"
#include "third_party/blink/renderer/core/helium_noise/noise_level.h"

namespace blink {

namespace {

constexpr uint32_t kAppleVendorId = 0x106B;

bool GeneralizesGpuModel(ExecutionContext* context) {
  return base::FeatureList::IsEnabled(features::kHeliumNoiseGpuModel) &&
         context &&
         context->GetHeliumNoiseTokens().contains(
             HeliumNoiseFeature::kHardware);
}

bool GeneralizesModelsOf(uint32_t vendor_id) {
#if BUILDFLAG(IS_MAC)
  return vendor_id == kAppleVendorId;
#else
  return vendor_id != kAppleVendorId;
#endif
}

const helium_gpu::Model* CommonModel(uint32_t vendor_id, uint32_t device_id) {
  for (const helium_gpu::Mask& mask : helium_gpu::kMasks) {
    if (mask.vendor_id != vendor_id) {
      continue;
    }
    const auto model = helium_gpu::kModels.find(
        helium_gpu::Devices{vendor_id, mask.mask, device_id & mask.mask});
    if (model != helium_gpu::kModels.end()) {
      return model->second;
    }
  }
  return nullptr;
}

const helium_gpu::Model* SystemModel() {
  const HeliumGpuId gpu = GetHeliumGpuId();
  return GeneralizesModelsOf(gpu.vendor_id)
             ? CommonModel(gpu.vendor_id, gpu.device_id)
             : nullptr;
}

bool NamesVendor(std::string_view vendor, uint32_t vendor_id) {
  for (const auto& [name, id] : helium_gpu::kDirect3DVendorIds) {
    if (id == vendor_id && vendor.starts_with(name)) {
      return true;
    }
  }
  return false;
}

// ANGLE (Apple, ANGLE Metal Renderer: Apple M5 Pro, Unspecified Version)
std::string GeneralizeMetalModel(const std::string& renderer) {
  constexpr std::string_view kPrefix = "ANGLE (Apple, ANGLE Metal Renderer: ";
  constexpr std::string_view kSuffix = ", Unspecified Version)";

  std::optional<std::string_view> name = base::RemovePrefix(renderer, kPrefix);
  if (name) {
    name = base::RemoveSuffix(*name, kSuffix);
  }
  const helium_gpu::Model* model = CommonModel(kAppleVendorId, 0);
  if (!model || !name || !name->starts_with("Apple ")) {
    return renderer;
  }
  return base::StrCat({kPrefix, model->name, kSuffix});
}

// ANGLE (NVIDIA, NVIDIA GeForce RTX 5060 (0x00002D05) Direct3D11 vs_5_0
// ps_5_0, D3D11)
std::string GeneralizeDirect3DModel(const std::string& renderer) {
  constexpr std::string_view kPrefix = "ANGLE (";
  constexpr std::string_view kIdPrefix = " (0x";
  constexpr std::string_view kSuffix = ") Direct3D11 vs_5_0 ps_5_0, D3D11)";
  constexpr size_t kIdLength = 8;
  constexpr size_t kTailLength = kIdPrefix.size() + kIdLength + kSuffix.size();

  const size_t vendor_end = renderer.find(", ");
  if (!renderer.starts_with(kPrefix) || !renderer.ends_with(kSuffix) ||
      vendor_end == std::string::npos ||
      renderer.size() < vendor_end + kTailLength) {
    return renderer;
  }

  const size_t model_end = renderer.size() - kTailLength;
  const size_t id_start = model_end + kIdPrefix.size();
  uint32_t device_id = 0;
  if (renderer.compare(model_end, kIdPrefix.size(), kIdPrefix) != 0 ||
      !base::HexStringToUInt(renderer.substr(id_start, kIdLength),
                             &device_id)) {
    return renderer;
  }

  const auto vendor_id =
      helium_gpu::kDirect3DVendorIds.find(std::string_view(renderer).substr(
          kPrefix.size(), vendor_end - kPrefix.size()));
  const helium_gpu::Model* model =
      vendor_id != helium_gpu::kDirect3DVendorIds.end()
          ? CommonModel(vendor_id->second, device_id)
          : nullptr;
  if (!model) {
    return renderer;
  }
  return base::StrCat({renderer.substr(0, vendor_end + 2), model->name,
                       base::StringPrintf(" (0x%08X", model->device_id),
                       kSuffix});
}

// Returns what an OpenGL driver that calls the system's GPU `description`
// calls `model`, or nothing if that is not known.
std::string OpenGLName(const helium_gpu::Model& model,
                       std::string_view description) {
  if (!model.opengl_name.empty()) {
    return std::string(model.opengl_name);
  }

  // NVIDIA's driver puts the bus and the CPU's features after the name, as in
  // "NVIDIA GeForce RTX 3060/PCIe/SSE2".
  constexpr std::string_view kNvidia = "NVIDIA ";
  const size_t name_end = description.find('/');
  if (name_end == std::string_view::npos || !description.starts_with(kNvidia) ||
      !model.name.starts_with(kNvidia)) {
    return std::string();
  }
  return base::StrCat({model.name, description.substr(name_end)});
}

// OpenGL drivers do not name the device id, so this goes by the system's GPU.
std::string GeneralizeOpenGLModel(const std::string& renderer) {
  constexpr std::string_view kPrefix = "ANGLE (";
  constexpr std::string_view kVersion = ", OpenGL ";
  const size_t vendor_end = renderer.find(", ");
  const size_t version_start = renderer.rfind(kVersion);
  const helium_gpu::Model* model = SystemModel();
  if (!model || !renderer.starts_with(kPrefix) ||
      version_start == std::string::npos || vendor_end >= version_start ||
      !NamesVendor(std::string_view(renderer).substr(
                       kPrefix.size(), vendor_end - kPrefix.size()),
                   GetHeliumGpuId().vendor_id)) {
    return renderer;
  }

  const size_t description_start = vendor_end + 2;
  const std::string name =
      OpenGLName(*model, std::string_view(renderer).substr(
                             description_start,
                             version_start - description_start));
  if (name.empty()) {
    return renderer;
  }
  return base::StrCat({renderer.substr(0, description_start), name,
                       renderer.substr(version_start)});
}

}  // namespace

String HeliumGeneralizeGpuModel(ExecutionContext* context,
                                const String& renderer) {
  if (!GeneralizesGpuModel(context)) {
    return renderer;
  }
  return String(GeneralizeOpenGLModel(
      GeneralizeDirect3DModel(GeneralizeMetalModel(renderer.Latin1()))));
}

std::vector<unsigned> HeliumGpuModelCoreCounts(ExecutionContext* context,
                                               unsigned core_count) {
  constexpr size_t kMaxCounts = 3;
  constexpr unsigned kStrictCount = 8;

  if (HeliumNoiseStrict(context)) {
    return {kStrictCount};
  }

  const helium_gpu::Model* model =
      GeneralizesGpuModel(context) ? SystemModel() : nullptr;
#if BUILDFLAG(IS_LINUX)
  if (model && model->opengl_name.empty()) {
    return {};
  }
#endif
  if (!model || model->core_counts.empty()) {
    return {};
  }

  std::vector<unsigned> counts;
  for (const int count : base::Reversed(model->core_counts)) {
    if (static_cast<unsigned>(count) <= core_count &&
        counts.size() < kMaxCounts) {
      counts.push_back(count);
    }
  }
  if (counts.empty()) {
    counts.push_back(model->core_counts.front());
  }
  return counts;
}

}  // namespace blink
