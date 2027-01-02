#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SrRestorePtApi.h>
#include <wchar.h>

#include "../generated/identity.h"

int bleep_restore_point(const wchar_t *description) {
    RESTOREPOINTINFOW rp = {0};
    STATEMGRSTATUS st = {0};
    rp.dwEventType = BEGIN_SYSTEM_CHANGE;
    rp.dwRestorePtType = APPLICATION_UNINSTALL;
    wcsncpy_s(rp.szDescription, MAX_DESC_W, description && *description ? description : BLEEP_DISPLAY_W L" removal", MAX_DESC_W - 1);
    if (!SRSetRestorePointW(&rp, &st)) return st.nStatus ? -(int)st.nStatus : -1;
    rp.dwEventType = END_SYSTEM_CHANGE;
    rp.llSequenceNumber = st.llSequenceNumber;
    if (!SRSetRestorePointW(&rp, &st)) return st.nStatus ? -(int)st.nStatus : -2;
    return 1;
}
