// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Chromium's sentencepiece doesn't include the trainer, which marian only
// uses to create new vocabularies.

#pragma once

#include <string_view>

#include "src/sentencepiece_processor.h"

namespace sentencepiece {

class SentencePieceTrainer {
 public:
  static absl::Status Train(std::string_view) {
    return absl::UnimplementedError("training is not supported");
  }
};

}  // namespace sentencepiece
