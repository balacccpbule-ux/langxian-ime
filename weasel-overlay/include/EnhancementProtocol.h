#pragma once
#include <windows.h>
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace weasel {
enum EnhancementContextFlags : DWORD {
  ENHANCEMENT_CONTEXT_UNKNOWN = 0,
  ENHANCEMENT_CONTEXT_ALLOWED = 1,
  ENHANCEMENT_CONTEXT_BLOCKED = 2,
};

inline DWORD EnhancementDisposition(bool focused, bool secure, bool disabled,
                                    bool scopesKnown, bool sensitive) {
  if (!focused || secure || disabled || sensitive)
    return ENHANCEMENT_CONTEXT_BLOCKED;
  return scopesKnown ? ENHANCEMENT_CONTEXT_ALLOWED : ENHANCEMENT_CONTEXT_UNKNOWN;
}

namespace enhancement_detail {
inline std::wstring_view BoundedText(const wchar_t* buffer, size_t length) {
  if (!buffer) return {};
  const auto* end = std::wmemchr(buffer, L'\0', length);
  return {buffer, end ? static_cast<size_t>(end - buffer) : length};
}
inline bool Decimal(std::wstring_view value, DWORD& output) {
  if (value.empty()) return false;
  DWORD result = 0;
  for (auto c : value) {
    if (c < L'0' || c > L'9') return false;
    DWORD digit = static_cast<DWORD>(c - L'0');
    if (result > (MAXDWORD - digit) / 10) return false;
    result = result * 10 + digit;
  }
  output = result;
  return true;
}
inline std::wstring_view Line(std::wstring_view& text) {
  auto end = text.find(L'\n');
  auto line = text.substr(0, end);
  text = end == text.npos ? std::wstring_view{} : text.substr(end + 1);
  if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
  return line;
}
}  // namespace enhancement_detail

// Metadata and polls intentionally accept no text/preedit/commit side channel.
inline bool ParseEnhancementEpoch(const wchar_t* buffer, size_t length,
                                  DWORD& epoch) {
  auto text = enhancement_detail::BoundedText(buffer, length);
  auto line = enhancement_detail::Line(text);
  constexpr std::wstring_view key = L"enhancement.epoch=";
  DWORD parsed = 0;
  if (line.substr(0, key.size()) != key ||
      !enhancement_detail::Decimal(line.substr(key.size()), parsed)) return false;
  if (enhancement_detail::Line(text) != L"." || !text.empty()) return false;
  epoch = parsed;
  return true;
}

inline bool ParseEnhancementCandidates(const wchar_t* buffer, size_t length,
                                       DWORD expectedEpoch, std::wstring& archive) {
  auto text = enhancement_detail::BoundedText(buffer, length);
  if (enhancement_detail::Line(text) != L"action=ctx") return false;
  bool haveCandidates = false, haveEpoch = false, complete = false;
  DWORD epoch = 0;
  std::wstring candidateArchive;
  while (!text.empty()) {
    auto line = enhancement_detail::Line(text);
    if (line == L".") { complete = text.empty(); break; }
    constexpr std::wstring_view candidateKey = L"ctx.cand=";
    constexpr std::wstring_view epochKey = L"enhancement.epoch=";
    if (line.substr(0, candidateKey.size()) == candidateKey && !haveCandidates) {
      candidateArchive.assign(line.substr(candidateKey.size()));
      haveCandidates = !candidateArchive.empty();
      if (!haveCandidates) return false;
    } else if (line.substr(0, epochKey.size()) == epochKey && !haveEpoch) {
      if (!enhancement_detail::Decimal(line.substr(epochKey.size()), epoch)) return false;
      haveEpoch = true;
    } else return false;
  }
  if (!complete || !haveCandidates || !haveEpoch || epoch != expectedEpoch) return false;
  archive = std::move(candidateArchive);
  return true;
}

inline bool CandidateTextsAppendOnly(const std::vector<std::wstring>& original,
                                     const std::vector<std::wstring>& updated) {
  return updated.size() >= original.size() &&
         std::equal(original.begin(), original.end(), updated.begin());
}
}  // namespace weasel
