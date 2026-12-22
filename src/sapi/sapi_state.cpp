// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 0: SAPI shared voice pool, object counter, and string conversion helpers.
#include "protocol/com_lifecycle.hpp"
#include "sapi_state.hpp"

namespace dxca::sapi::com {

SapiVoicePool& globalSapiVoicePool() {
  static SapiVoicePool pool;
  return pool;
}

void releaseSapiVoiceSlot(uint32_t slotIdx, bool owned) noexcept {
  if (!owned || slotIdx >= kSapiVoiceCount) {
    return;
  }
  auto& pool = globalSapiVoicePool();
  dxca::protocol::ScopedHierarchicalLock lock(pool.mu, dxca::protocol::LockLevel::Xapo);
  pool.inUse[slotIdx] = false;
}

std::atomic<LONG> gActiveObjects{0};

std::string wideToUtf8(const wchar_t* ws) {
  if (!ws) {
    return {};
  }
  const size_t len = std::wcslen(ws);
  std::u16string u16(len, u'\0');
  for (size_t i = 0u; i < len; ++i) {
    u16[i] = static_cast<char16_t>(ws[i]);
  }
  return utf16ToUtf8(u16);
}

std::wstring utf8ToWide(std::string_view utf8) {
  const std::u16string u16 = utf8ToUtf16(utf8);
  std::wstring out(u16.size(), L'\0');
  for (size_t i = 0u; i < u16.size(); ++i) {
    out[i] = static_cast<wchar_t>(u16[i]);
  }
  return out;
}

wchar_t* dupCoTaskW(const std::wstring& s) {
  const size_t bytes = (s.size() + 1u) * sizeof(wchar_t);
  auto* mem = static_cast<wchar_t*>(CoTaskMemAlloc(bytes));
  if (mem) {
    std::memcpy(mem, s.c_str(), bytes);
  }
  return mem;
}

std::wstring toLowerW(std::wstring s) {
  for (wchar_t& c : s) {
    c = static_cast<wchar_t>(towlower(c));
  }
  return s;
}

std::wstring languageHexFromBcp47(std::string_view lang) {
  const std::string low = detail::toLowerAscii(lang);
  if (low.rfind("ko", 0u) == 0u) {
    return L"412";
  }
  if (low.rfind("ja", 0u) == 0u) {
    return L"411";
  }
  if (low.rfind("zh-cn", 0u) == 0u || low.rfind("zh_hans", 0u) == 0u) {
    return L"804";
  }
  if (low.rfind("zh", 0u) == 0u) {
    return L"404";
  }
  if (low.rfind("fr", 0u) == 0u) {
    return L"40C";
  }
  if (low.rfind("de", 0u) == 0u) {
    return L"407";
  }
  if (low.rfind("es", 0u) == 0u) {
    return L"40A";
  }
  return L"409";
}

}  // namespace dxca::sapi::com
