// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/translate/core/browser/translation_provider.h"

#include <algorithm>
#include <functional>
#include <string_view>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "components/translate/core/common/translate_features.h"

namespace translate {

namespace {

std::vector<std::unique_ptr<TranslationProvider>>& GetProviders() {
  static base::NoDestructor<std::vector<std::unique_ptr<TranslationProvider>>>
      providers;
  return *providers;
}

// Spreads the flat |translations| back over the runs in |shape|.
void OnTextsTranslated(
    std::vector<std::vector<bool>> shape,
    TranslationSession::TranslateCallback callback,
    const std::optional<std::vector<std::u16string>>& translations,
    const std::string& source_lang,
    TranslateErrors error) {
  if (!translations) {
    std::move(callback).Run(std::nullopt, source_lang, error);
    return;
  }

  TranslationResult result;
  result.reserve(shape.size());
  auto translation = translations->begin();
  for (const std::vector<bool>& runs : shape) {
    std::vector<std::u16string>& segment = result.emplace_back().emplace();
    segment.reserve(runs.size());
    for (bool translate : runs) {
      if (!translate) {
        segment.emplace_back();
        continue;
      }

      if (translation == translations->end()) {
        std::move(callback).Run(std::nullopt, source_lang,
                                TranslateErrors::TRANSLATION_ERROR);
        return;
      }

      segment.push_back(*translation++);
    }
  }

  if (translation != translations->end()) {
    std::move(callback).Run(std::nullopt, source_lang,
                            TranslateErrors::TRANSLATION_ERROR);
    return;
  }

  std::move(callback).Run(result, source_lang, error);
}

// Puts each run of |segment| in a tag of its own, so the translation can be
// split by run again. Runs that aren't translated go in var tags, which are
// inline and kept as they are, so the sentence isn't broken up around them.
std::u16string ToHtml(const TranslationSegment& segment) {
  std::u16string html;
  for (size_t i = 0; i < segment.runs.size(); ++i) {
    const TranslationRun& run = segment.runs[i];
    std::u16string text = base::EscapeForHTML(run.text);
    // Bergamot only decodes named entities, and would translate this one as
    // text.
    base::ReplaceSubstringsAfterOffset(&text, 0, u"&#39;", u"&apos;");
    const std::u16string_view tag = run.translate ? u"span" : u"var";
    base::StrAppend(
        &html, {u"<", tag, u" data-run=\"", base::NumberToString16(i), u"\">",
                text, u"</", tag, u">"});
  }

  return html;
}

// Splits a translation of ToHtml() into the translations of its |count| runs.
// Text outside the tags goes with the run before it. Returns nullopt if a run
// went missing or the runs were reordered, since the page keeps them in place.
std::optional<std::vector<std::u16string>> FromHtml(std::u16string_view html,
                                                    size_t count) {
  static constexpr std::u16string_view kRunAttribute = u"data-run=\"";
  std::vector<std::u16string> runs(count);
  std::vector<bool> seen(count);
  size_t last = 0;
  size_t pos = 0;
  while (pos < html.size()) {
    const size_t open = html.find(u'<', pos);
    runs[last].append(html.substr(pos, open - pos));
    if (open == std::u16string_view::npos) {
      break;
    }

    const size_t close = html.find(u'>', open);
    if (close == std::u16string_view::npos) {
      return std::nullopt;
    }

    const std::u16string_view tag = html.substr(open + 1, close - open - 1);
    pos = close + 1;
    const size_t attribute = tag.find(kRunAttribute);
    if (tag.starts_with(u'/') || attribute == std::u16string_view::npos) {
      continue;
    }

    const std::u16string_view number =
        tag.substr(attribute + kRunAttribute.size());
    size_t index;
    if (!base::StringToSizeT(number.substr(0, number.find(u'"')), &index) ||
        index >= count || index < last) {
      return std::nullopt;
    }

    last = index;
    seen[index] = true;
  }

  if (!std::ranges::all_of(seen, std::identity())) {
    return std::nullopt;
  }

  for (std::u16string& run : runs) {
    run = base::UnescapeForHTML(run);
  }

  return runs;
}

// Puts |translations| of the segments at |indices| into |result|.
void MergeTranslations(TranslationResult result,
                       std::vector<size_t> indices,
                       TranslationSession::TranslateCallback callback,
                       const std::optional<TranslationResult>& translations,
                       const std::string& source_lang,
                       TranslateErrors error) {
  if (!translations) {
    std::move(callback).Run(std::nullopt, source_lang, error);
    return;
  }

  for (size_t i = 0; i < indices.size(); ++i) {
    result[indices[i]] = (*translations)[i];
  }

  std::move(callback).Run(std::move(result), source_lang, error);
}

}  // namespace

TranslationSegment::TranslationSegment() = default;
TranslationSegment::TranslationSegment(const TranslationSegment&) = default;
TranslationSegment& TranslationSegment::operator=(const TranslationSegment&) =
    default;
TranslationSegment::TranslationSegment(TranslationSegment&&) = default;
TranslationSegment& TranslationSegment::operator=(TranslationSegment&&) =
    default;
TranslationSegment::~TranslationSegment() = default;

TranslationRequest::TranslationRequest() = default;
TranslationRequest::TranslationRequest(const TranslationRequest&) = default;
TranslationRequest& TranslationRequest::operator=(const TranslationRequest&) =
    default;
TranslationRequest::TranslationRequest(TranslationRequest&&) = default;
TranslationRequest& TranslationRequest::operator=(TranslationRequest&&) =
    default;
TranslationRequest::~TranslationRequest() = default;

void PlainTextTranslationSession::Translate(const TranslationRequest& request,
                                            TranslateCallback callback) {
  std::vector<std::u16string> texts;
  std::vector<std::vector<bool>> shape;
  shape.reserve(request.segments.size());
  for (const TranslationSegment& segment : request.segments) {
    std::vector<bool>& runs = shape.emplace_back();
    for (const TranslationRun& run : segment.runs) {
      runs.push_back(run.translate);
      if (run.translate) {
        texts.push_back(run.text);
      }
    }
  }

  TranslateTexts(request.source_lang, request.target_lang, std::move(texts),
                 base::BindOnce(&OnTextsTranslated, std::move(shape),
                                std::move(callback)));
}

HtmlTranslationSession::HtmlTranslationSession() = default;

HtmlTranslationSession::~HtmlTranslationSession() = default;

void HtmlTranslationSession::Translate(const TranslationRequest& request,
                                       TranslateCallback callback) {
  std::vector<size_t> whole;
  std::vector<std::u16string> html;
  for (size_t i = 0; i < request.segments.size(); ++i) {
    if (request.segments[i].runs.size() > 1) {
      whole.push_back(i);
      html.push_back(ToHtml(request.segments[i]));
    }
  }

  if (html.empty()) {
    PlainTextTranslationSession::Translate(request, std::move(callback));
    return;
  }

  TranslateHtml(request.source_lang, request.target_lang, std::move(html),
                base::BindOnce(&HtmlTranslationSession::OnHtmlTranslated,
                               weak_ptr_factory_.GetWeakPtr(), request,
                               std::move(whole), std::move(callback)));
}

void HtmlTranslationSession::OnHtmlTranslated(
    TranslationRequest request,
    std::vector<size_t> whole,
    TranslateCallback callback,
    const std::optional<std::vector<std::u16string>>& translations,
    const std::string& source_lang,
    TranslateErrors error) {
  if (!translations || translations->size() != whole.size()) {
    std::move(callback).Run(
        std::nullopt, source_lang,
        translations ? TranslateErrors::TRANSLATION_ERROR : error);
    return;
  }

  TranslationResult result(request.segments.size());
  TranslationRequest rest;
  rest.source_lang = request.source_lang;
  rest.target_lang = request.target_lang;
  std::vector<size_t> rest_indices;
  auto translation = translations->begin();
  for (size_t i = 0; i < request.segments.size(); ++i) {
    if (std::ranges::binary_search(whole, i)) {
      result[i] = FromHtml(*translation++, request.segments[i].runs.size());
    }

    if (!result[i]) {
      rest_indices.push_back(i);
      rest.segments.push_back(std::move(request.segments[i]));
    }
  }

  if (rest.segments.empty()) {
    std::move(callback).Run(std::move(result), source_lang, error);
    return;
  }

  PlainTextTranslationSession::Translate(
      rest, base::BindOnce(&MergeTranslations, std::move(result),
                           std::move(rest_indices), std::move(callback)));
}

TranslationProvider::PairState TranslationProvider::GetPairState(
    const std::string& source_lang,
    const std::string& target_lang) const {
  return PairState::kReady;
}

void TranslationProvider::PrepareTranslation(const std::string& source_lang,
                                             const std::string& target_lang,
                                             const PrefService& prefs,
                                             ConfirmSetupCallback confirm_setup,
                                             PrepareCallback callback) {
  std::move(callback).Run(PrepareResult::kReady);
}

TranslationBatchLimits TranslationProvider::GetBatchLimits() const {
  return {};
}

void TranslationProvider::GetDownloadedModels(
    base::OnceCallback<void(std::vector<DownloadedModel>)> callback) {
  std::move(callback).Run({});
}

void TranslationProvider::RemoveDownloadedModel(const std::string& source_lang,
                                                const std::string& target_lang,
                                                base::OnceClosure callback) {
  std::move(callback).Run();
}

void RegisterTranslationProvider(
    std::unique_ptr<TranslationProvider> provider) {
  GetProviders().push_back(std::move(provider));
}

bool HasTranslationProvider() {
  return base::FeatureList::IsEnabled(kHeliumTranslate) &&
         !GetProviders().empty();
}

TranslationProvider* GetTranslationProvider() {
  if (!HasTranslationProvider()) {
    return nullptr;
  }

  const auto& providers = GetProviders();
  const auto it = std::ranges::find_if(
      providers, [](const auto& provider) { return provider->IsAvailable(); });
  return it == providers.end() ? nullptr : it->get();
}

}  // namespace translate
