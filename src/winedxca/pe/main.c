#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif
int winedxca_pe_attach(HINSTANCE instance);
void winedxca_pe_detach(int processTerminating);
#ifdef __cplusplus
}
#endif

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(instance);
    return winedxca_pe_attach(instance) ? TRUE : FALSE;
  }
  if (reason == DLL_PROCESS_DETACH) {
    winedxca_pe_detach(reserved != NULL ? 1 : 0);
    return TRUE;
  }
  return TRUE;
}
