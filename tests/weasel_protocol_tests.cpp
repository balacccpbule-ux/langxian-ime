#define NOMINMAX
#include "../vendor/weasel/include/EnhancementProtocol.h"
#include <iostream>
#include <limits>

static int failures = 0;
static void check(bool ok, const char* name) {
  std::cout << name << "=" << ok << '\n';
  if (!ok) ++failures;
}
int main() {
  check(weasel::EnhancementDisposition(true, false, false, false, false) ==
        weasel::ENHANCEMENT_CONTEXT_UNKNOWN, "missing_scope_defaults_to_unknown");
  check(weasel::EnhancementDisposition(true, false, false, true, false) ==
        weasel::ENHANCEMENT_CONTEXT_ALLOWED, "only_known_ordinary_scope_is_allowed");
  check(weasel::EnhancementDisposition(true, false, true, true, false) ==
        weasel::ENHANCEMENT_CONTEXT_BLOCKED, "disabled_context_blocks_enhancements");
  check(weasel::EnhancementDisposition(true, true, false, true, false) ==
        weasel::ENHANCEMENT_CONTEXT_BLOCKED, "secure_activation_blocks_enhancements");
  check(weasel::EnhancementDisposition(true, false, false, true, true) ==
        weasel::ENHANCEMENT_CONTEXT_BLOCKED, "private_or_password_scope_blocks_enhancements");
  DWORD epoch = 99;
  check(weasel::ParseEnhancementEpoch(L"enhancement.epoch=42\n.\n", 24, epoch) && epoch == 42,
        "valid_context_epoch");
  const wchar_t* invalid[] = {L"", L"enhancement.epoch=-1\n.\n",
      L"enhancement.epoch=4294967296\n.\n", L"enhancement.epoch=4x\n.\n",
      L"enhancement.epoch=4\n", L"enhancement.epoch=4\nenhancement.epoch=5\n.\n"};
  for (const auto* value : invalid)
    check(!weasel::ParseEnhancementEpoch(value, wcslen(value), epoch),
          "malformed_context_is_rejected");
  std::wstring archive;
  auto response = L"action=ctx\nctx.cand=archive fixture\nenhancement.epoch=42\n.\n";
  check(weasel::ParseEnhancementCandidates(response, wcslen(response), 42, archive) &&
        archive == L"archive fixture", "candidate_poll_accepts_matching_epoch");
  check(!weasel::ParseEnhancementCandidates(response, wcslen(response), 43, archive),
        "stale_candidate_poll_is_rejected");
  const wchar_t* unsafe[] = {L"action=ctx,commit\ncommit=secret\nctx.cand=x\nenhancement.epoch=42\n.\n",
      L"action=ctx\nctx.preedit=changed\nctx.cand=x\nenhancement.epoch=42\n.\n",
      L"action=ctx\nctx.cand=x\nenhancement.epoch=42\n",
      L"action=ctx\nctx.cand=x\nctx.cand=y\nenhancement.epoch=42\n.\n",
      L"action=noop\n.\n"};
  for (auto* value : unsafe)
    check(!weasel::ParseEnhancementCandidates(value, wcslen(value), 42, archive),
          "poll_cannot_smuggle_commit_or_replace_preedit");
  check(weasel::CandidateTextsAppendOnly({L"甲", L"乙"}, {L"甲", L"乙", L"丙"}),
        "late_candidates_append_to_existing_slots");
  check(!weasel::CandidateTextsAppendOnly({L"甲", L"乙"}, {L"乙", L"甲", L"丙"}),
        "late_candidates_cannot_reorder_existing_slots");
  check(!weasel::CandidateTextsAppendOnly({L"甲", L"乙"}, {L"甲"}),
        "late_candidates_cannot_remove_existing_slots");
  std::cout << "failures=" << failures << '\n';
  return failures ? 1 : 0;
}
