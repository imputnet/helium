// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BERGAMOT_HELIUM_BERGAMOT_ENGINE_H_
#define THIRD_PARTY_BERGAMOT_HELIUM_BERGAMOT_ENGINE_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace marian::bergamot {
class BlockingService;
class TranslationModel;
}

namespace bergamot {

// A model for translating in one direction.
using Model = marian::bergamot::TranslationModel;

// Wraps bergamot-translator behind an interface that doesn't throw, so that
// only this file has to be built with exceptions. Errors are reported as
// nullptr or nullopt.
class Engine {
 public:
  Engine();
  ~Engine();

  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Loads an int8 quantized model with its lexical shortlist and vocabulary.
  // |target_vocab| is empty when both languages share |source_vocab|.
  static std::shared_ptr<Model> LoadModel(std::string_view model,
                                          std::string_view shortlist,
                                          std::string_view source_vocab,
                                          std::string_view target_vocab);

  // Translates each of |texts| with |model|, or with |model| and then
  // |pivot_model| if the latter is set. With |html|, |texts| are HTML, and
  // inline tags are carried over to the words they surround.
  std::optional<std::vector<std::string>> Translate(
      const std::shared_ptr<Model>& model,
      const std::shared_ptr<Model>& pivot_model,
      std::vector<std::string> texts,
      bool html);

 private:
  std::unique_ptr<marian::bergamot::BlockingService> service_;
};

}  // namespace bergamot

#endif  // THIRD_PARTY_BERGAMOT_HELIUM_BERGAMOT_ENGINE_H_
