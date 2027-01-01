/* osguard.c -- Windows 10/11 x64 runtime guard (native, UTF-16).
 *
 * Exported symbols:
 *   int bleek_supported_os(void);
 *   int bleek_win_build(void);
 *
 * bleek_supported_os returns 1 only on a 64-bit process running on Windows 10
 * 1607 (build 14393) or newer. Build 14393 is the real floor: the static
 * USER32 imports GetDpiForWindow and SetProcessDpiAwarenessContext require
 * 1607, so an earlier Win10 build fails at loader time before the guard can
 * display its OS message. bleek_win_build exposes the raw build number for
 * version-gated DWM attributes (0 on any API error).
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

#define BLEEK_WIN10_MIN_BUILD 14393

typedef NTSTATUS (NTAPI *bleek_rtl_get_version_fn)(PRTL_OSVERSIONINFOW);

int bleek_win_build(void) {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return 0;
    bleek_rtl_get_version_fn rtl_get_version =
        (bleek_rtl_get_version_fn)(UINT_PTR)GetProcAddress(ntdll, "RtlGetVersion");
    if (!rtl_get_version) return 0;
    RTL_OSVERSIONINFOW vi = {0};
    vi.dwOSVersionInfoSize = sizeof vi;
    if (rtl_get_version(&vi) != 0) return 0;
    if (vi.dwMajorVersion < 10) return 0;
    return (int)vi.dwBuildNumber;
}

int bleek_supported_os(void) {
    if (sizeof(void *) != 8u) return 0;
    SYSTEM_INFO si = {0};
    GetNativeSystemInfo(&si);
    if (si.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_AMD64) return 0;
    return bleek_win_build() >= BLEEK_WIN10_MIN_BUILD;
}
