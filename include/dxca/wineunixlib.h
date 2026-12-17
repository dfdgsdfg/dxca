#pragma once

#include <stdint.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#else
#include <stddef.h>

#ifndef WINAPI
#define WINAPI
#endif

typedef uint32_t DWORD;
typedef wchar_t WCHAR;
typedef uint64_t UINT64;
typedef int32_t LONG;
typedef LONG NTSTATUS;

typedef struct _DXCA_UNICODE_STRING {
  uint16_t Length;
  uint16_t MaximumLength;
  WCHAR* Buffer;
} DXCA_UNICODE_STRING;

#ifndef DECLSPEC_EXPORT
#define DECLSPEC_EXPORT __attribute__((visibility("default")))
#endif
#endif

typedef UINT64 unixlib_handle_t;
typedef UINT64 unixlib_module_t;

#define DXCA_STATUS_SUCCESS ((NTSTATUS)0)
#define DXCA_STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000Du)
#define DXCA_STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBu)
#define DXCA_STATUS_DLL_NOT_FOUND ((NTSTATUS)0xC0000135u)
#define DXCA_STATUS_ENTRYPOINT_NOT_FOUND ((NTSTATUS)0xC0000139u)

#ifdef WINE_UNIX_LIB

typedef NTSTATUS (*unixlib_entry_t)(void* args);

#ifdef __cplusplus
extern "C" {
#endif
extern DECLSPEC_EXPORT const unixlib_entry_t __wine_unix_call_funcs[];
extern DECLSPEC_EXPORT const unixlib_entry_t __wine_unix_call_wow64_funcs[];
#ifdef __cplusplus
}
#endif

#endif
