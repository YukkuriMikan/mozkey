// Copyright 2026 Mozkey contributors.
#include "rewriter/external_dictionary_rewriter.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "absl/base/no_destructor.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/strings/strip.h"
#include "base/embedded_file.h"
#include "base/strings/japanese.h"
#include "converter/attribute.h"
#include "converter/candidate.h"
#include "converter/segments.h"
#include "dictionary/external_dictionary_manager.h"
#include "protocol/commands.pb.h"
#include "request/conversion_request.h"

namespace mozc {
namespace {

#include "rewriter/katakana_english.inc"

// Rows are sorted by their UTF-8 katakana headword. The views refer to the
// embedded file throughout the lifetime of the process.
absl::string_view LookupEnglishSpellings(absl::string_view key) {
  // Every accepted hiragana or katakana headword begins with UTF-8 byte E3.
  if (key.empty() || static_cast<unsigned char>(key.front()) != 0xe3) return {};
  static const absl::NoDestructor<std::vector<absl::string_view>> rows(
      absl::StrSplit(LoadEmbeddedFile(kKatakanaEnglish), '\n',
                     absl::SkipEmpty()));
  const std::string katakana = japanese::HiraganaToKatakana(key);
  const auto it = std::lower_bound(rows->begin(), rows->end(), katakana);
  if (it == rows->end()) return {};
  absl::string_view line = *it;
  if (!absl::ConsumePrefix(&line, katakana) ||
      !absl::ConsumePrefix(&line, "\t")) {
    return {};
  }
  return line;
}

}  // namespace

int ExternalDictionaryRewriter::capability(
    const ConversionRequest& request) const {
  if (request.request_type() != ConversionRequest::CONVERSION ||
      request.context().is_private_input() ||
      request.context().input_field_type() == commands::Context::PASSWORD ||
      request.options().used_in_predictor_realtime_conversion) {
    return RewriterInterface::NOT_AVAILABLE;
  }
  return RewriterInterface::CONVERSION;
}

bool ExternalDictionaryRewriter::Rewrite(
    const ConversionRequest& request, Segments* segments) const {
  if (capability(request) == RewriterInterface::NOT_AVAILABLE ||
      segments == nullptr || segments->conversion_segments_size() == 0) {
    return false;
  }

  // A multi-segment candidate consumes whole existing segments without
  // rewriting any native boundary. Match the entire *typed* conversion reading
  // against an exact key or an opted-in longer key, never a sub-segment.
  constexpr size_t kMaxExternalSegmentSpan = 16;
  const size_t span = segments->conversion_segments_size();
  if (span > kMaxExternalSegmentSpan) return false;

  const absl::string_view spellings = LookupEnglishSpellings(request.key());
  const auto snapshot = manager_ && !request.incognito_mode()
                            ? manager_->GetSnapshot()
                            : nullptr;
  if (spellings.empty() && (!snapshot || snapshot->entries.empty())) {
    return false;
  }

  std::string full_key;
  std::string native_top_value;
  full_key.reserve(request.key().size());
  for (const Segment& part : segments->conversion_segments()) {
    if (part.key().empty() || part.candidates_size() == 0 ||
        part.candidate(0).effective_converted_segment_count() != 1 ||
        (part.candidate(0).attributes &
         converter::Attribute::COMMAND_CANDIDATE)) {
      return false;
    }
    full_key.append(part.key());
    native_top_value.append(part.candidate(0).value);
  }
  if (full_key.empty() || full_key != request.key()) return false;

  Segment* segment = segments->mutable_conversion_segment(0);
  size_t insertion_index = 1;
  bool changed = false;
  const auto insert = [&](absl::string_view value, absl::string_view description,
                          bool promote_existing) {
    // The concatenation of existing top candidates is already selectable.
    // Avoid a duplicate full-reading surface across multiple segments.
    if (value == native_top_value) return;
    for (size_t i = 0; i < segment->candidates_size(); ++i) {
      const converter::Candidate& existing = segment->candidate(i);
      if (existing.value == value &&
          (span == 1 ||
           (existing.key == full_key &&
            existing.effective_converted_segment_count() == span))) {
        if (promote_existing && i >= insertion_index) {
          if (i > insertion_index) {
            segment->move_candidate(i, insertion_index);
            changed = true;
          }
          ++insertion_index;
        }
        return;
      }
    }

    converter::Candidate* candidate =
        segment->insert_candidate(static_cast<int>(insertion_index));
    if (candidate == nullptr) return;
    ++insertion_index;
    const converter::Candidate& base = segment->candidate(0);
    candidate->key = full_key;
    candidate->content_key = full_key;
    candidate->value = value;
    candidate->content_value = value;
    // Selecting this candidate consumes exactly the original native segments.
    // EngineConverter already honors this span for display, focus and commit;
    // no ResizeSegments request or pre-selection Viterbi rerun is necessary.
    candidate->converted_segment_count = static_cast<uint32_t>(span);
    // These fields are presentation metadata copied from the existing
    // conversion, not a new Viterbi/POS analysis of the external word.
    candidate->lid = base.lid;
    candidate->rid = base.rid;
    candidate->cost = base.cost;
    candidate->wcost = base.wcost;
    candidate->structure_cost = base.structure_cost;
    candidate->description = description;
    candidate->attributes |= converter::Attribute::NO_LEARNING |
                             converter::Attribute::NO_VARIANTS_EXPANSION |
                             converter::Attribute::NO_MODIFICATION;
    candidate->ranking_constraints |= converter::RankingConstraint::NO_TOP;
    changed = true;
  };
  if (snapshot && !snapshot->entries.empty()) {
    const auto found = snapshot->entries.find(full_key);
    if (found != snapshot->entries.end()) {
      for (const auto& value : found->second) insert(value, "外部辞書", false);
    }
    for (const auto& value : snapshot->LookupPrefix(full_key)) {
      insert(value, "外部辞書（前方一致）", false);
    }
  }
  if (!spellings.empty()) {
    // Retain the leading native alternatives and any configured overlay.
    insertion_index = std::max(insertion_index,
                               std::min<size_t>(3, segment->candidates_size()));
    for (auto value : absl::StrSplit(spellings, '\t')) {
      insert(value, "英語表記", true);
    }
  }
  return changed;
}

}  // namespace mozc
