// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cwchar>

namespace dxca::pe {

inline void appendWideStr(wchar_t* dst, size_t cap, size_t& pos, const wchar_t* src) noexcept {
  if (!dst || cap == 0u || !src) return;
  while (*src != L'\0' && pos + 1u < cap) {
    dst[pos++] = *src++;
  }
  dst[pos] = L'\0';
}

inline void appendHexDigitsW(wchar_t* dst, size_t cap, size_t& pos, uint32_t val,
                             int digits) noexcept {
  static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
  for (int i = digits - 1; i >= 0; --i) {
    if (pos + 1u >= cap) break;
    dst[pos++] = kHex[(val >> (i * 4)) & 0xFu];
  }
  if (cap > 0u) dst[pos] = L'\0';
}

inline void formatGuidW(const GUID& g, wchar_t* dst, size_t cap) noexcept {
  if (!dst || cap == 0u) return;
  size_t pos = 0u;
  appendWideStr(dst, cap, pos, L"{");
  appendHexDigitsW(dst, cap, pos, static_cast<uint32_t>(g.Data1), 8);
  appendWideStr(dst, cap, pos, L"-");
  appendHexDigitsW(dst, cap, pos, g.Data2, 4);
  appendWideStr(dst, cap, pos, L"-");
  appendHexDigitsW(dst, cap, pos, g.Data3, 4);
  appendWideStr(dst, cap, pos, L"-");
  appendHexDigitsW(dst, cap, pos, g.Data4[0], 2);
  appendHexDigitsW(dst, cap, pos, g.Data4[1], 2);
  appendWideStr(dst, cap, pos, L"-");
  for (int i = 2; i < 8; ++i) {
    appendHexDigitsW(dst, cap, pos, g.Data4[i], 2);
  }
  appendWideStr(dst, cap, pos, L"}");
}

inline void makeClsidSubkeyW(const GUID& g, const wchar_t* suffix, wchar_t* dst,
                             size_t cap) noexcept {
  if (!dst || cap == 0u) return;
  size_t pos = 0u;
  appendWideStr(dst, cap, pos, L"CLSID\\");
  wchar_t guidStr[64]{};
  formatGuidW(g, guidStr, 64u);
  appendWideStr(dst, cap, pos, guidStr);
  if (suffix && suffix[0] != L'\0') {
    appendWideStr(dst, cap, pos, suffix);
  }
}

inline bool writeRegSzW(HKEY root, const wchar_t* subkey, const wchar_t* name, const wchar_t* val) {
  HKEY hKey = nullptr;
  if (RegCreateKeyExW(root, subkey, 0u, nullptr, 0u, KEY_SET_VALUE, nullptr, &hKey, nullptr) !=
      ERROR_SUCCESS) {
    return false;
  }
  const DWORD bytes = static_cast<DWORD>((std::wcslen(val) + 1u) * sizeof(wchar_t));
  const LSTATUS st =
      RegSetValueExW(hKey, name, 0u, REG_SZ, reinterpret_cast<const BYTE*>(val), bytes);
  RegCloseKey(hKey);
  return st == ERROR_SUCCESS;
}

}  // namespace dxca::pe
