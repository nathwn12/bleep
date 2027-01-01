/* osguard.c -- Windows 10/11 x64 runtime guard (native, UTF-16).
 *
 * Exported symbol:
 *   int bleek_supported_os(void);
 *
 * Returns 1 only on a 64-bit process running on Windows 10 or 11 (build >= 10240).
 * Uses RtlGetVersion via GetProcAddress so the result does not depend on a
 * process compatibility manifest (VerifyVersionInfoW reports Vista/Win7 builds
 * for unmanifested binaries on modern Windows). Fail-closed on any API error.
 */
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <winternl.h>

typedef NTSTATUS (NTAPI *bleek_rtl_get_version_fn)(PRTL_OSVERSIONINFOW);

int bleek_supported_os(void) {
    if (sizeof(void *) != 8u) return 0;
    SYSTEM_INFO si = {0};
    GetNativeSystemInfo(&si);
    if (si.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_AMD64) return 0;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return 0;
    bleek_rtl_get_version_fn rtl_get_version =
        (bleek_rtl_get_version_fn)(UINT_PTR)GetProcAddress(ntdll, "RtlGetVersion");
    if (!rtl_get_version) return 0;
    RTL_OSVERSIONINFOW vi = {0};
    vi.dwOSVersionInfoSize = sizeof vi;
    if (rtl_get_version(&vi) != 0) return 0;
    if (vi.dwMajorVersion > 10) return 1;
    return vi.dwMajorVersion == 10 && vi.dwBuildNumber >= 10240;
}
