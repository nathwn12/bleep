#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdint.h>
#include <wchar.h>

#include <dwmapi.h>

static POINT context_point;
static POINT context_origin;
// Right-click dedup state: WM_RBUTTONUP and the OS-generated WM_CONTEXTMENU for
// the same physical right-click must open the popup only once. Remember the
// last delivery (window, screen point, tick) and drop a CONTEXTMENU that
// duplicates it within the window below.
static HWND context_hwnd;
static POINT context_screen;
static DWORD context_tick;
#include "../generated/identity.h"
#include "menus.h"
#include "panels.h"

// Cached client geometry: WM_NCHITTEST during a modal move loop is pure arithmetic
// (no ScreenToClient/GetClientRect/GetDpiForWindow/IsZoomed per mouse move).
typedef struct {
    HWND hwnd;
    POINT origin;
    int cw, ch, dpi, zoomed;
} caption_geo;
static caption_geo caption_geos[2];

static caption_geo *caption_geo_for(HWND w, int create) {
    for (int i = 0; i < 2; ++i)
        if (caption_geos[i].hwnd == w) return &caption_geos[i];
    if (!create) return NULL;
    for (int i = 0; i < 2; ++i)
        if (!caption_geos[i].hwnd) { caption_geos[i].hwnd = w; caption_geos[i].dpi = 0; return &caption_geos[i]; }
    return NULL;
}

// Match menus.h scaled(w, n) for a known DPI without a GetDpiForWindow call.
static int caption_scaled(int n, int dpi) { return (n * dpi + 48) / 96; }
// Caption buttons width is passed as 3 * 46 logical px (138). Scale each
// button separately so 125%/175% DPI cannot round the total 1px short of
// the three on-screen buttons and steal a click on the leftmost button.
static int caption_btn_units(int bounds) { return HIWORD(bounds) / 3; }

static void caption_refresh_origin(HWND w) {
    caption_geo *g = caption_geo_for(w, 1);
    if (!g) return;
    POINT o = {0, 0};
    if (ClientToScreen(w, &o)) g->origin = o;
    g->zoomed = IsZoomed(w);
}
static void caption_refresh_size(HWND w) {
    caption_geo *g = caption_geo_for(w, 1);
    if (!g) return;
    RECT cr;
    if (GetClientRect(w, &cr)) {
        g->cw = cr.right - cr.left;
        g->ch = cr.bottom - cr.top;
    }
    g->zoomed = IsZoomed(w);
}
static void caption_refresh_dpi(HWND w) {
    caption_geo *g = caption_geo_for(w, 1);
    if (!g) return;
    g->dpi = GetDpiForWindow(w);
}
static void caption_refresh_geo(HWND w) {
    caption_refresh_origin(w);
    caption_refresh_size(w);
    caption_refresh_dpi(w);
}
static int caption_in_bar(HWND w, POINT pt, DWORD_PTR bounds) {
    caption_geo *g = caption_geo_for(w, 0);
    if (!g || g->dpi <= 0) return 0;
    int height = caption_scaled(LOWORD(bounds), g->dpi);
    return pt.x >= 0 && pt.x < g->cw && pt.y >= 0 && pt.y < height;
}

// Main-window HWND registered by bleep_caption(menus=1) (see ui.blood
// ChromeInit). The current Blood title is derived from theme.blood
// VERSION on the Blood side, so this file must not carry a second copy
// of the version string; identity comes from this registration.
static HWND bleep_main_hwnd;

// Modal move/size loop gate for Blood UI-thread timers (S3 drag suppression).
static int caption_moving;
int bleep_is_moving(void) { return caption_moving; }

static BOOL is_main_window(HWND w) {
    if (bleep_main_hwnd && w == bleep_main_hwnd) return TRUE;
    wchar_t title[64];
    int n = GetWindowTextW(w, title, ARRAYSIZE(title));
    // Legacy pre-Blood title only; the current title is recognized via
    // the bleep_main_hwnd registration above.
    return n > 0 && _wcsicmp(title, BLEEP_DISPLAY_W L" - Installed Programs") == 0;
}

static HWND find_main_window(void) {
    if (bleep_main_hwnd && IsWindow(bleep_main_hwnd)) return bleep_main_hwnd;
    HWND w = NULL;
    while ((w = FindWindowExW(NULL, w, L"BloodUiWindowClass", NULL))) {
        if (GetWindowThreadProcessId(w, NULL) == GetCurrentThreadId() &&
            is_main_window(w))
            return w;
    }
    return NULL;
}

static LRESULT CALLBACK caption_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp,
                                     UINT_PTR id, DWORD_PTR bounds) {
    if (msg == WM_ENTERSIZEMOVE) caption_moving = 1;
    if (msg == WM_EXITSIZEMOVE) caption_moving = 0;
    // Split refresh by message: only the changed component is recomputed.
    if (msg == WM_WINDOWPOSCHANGED) caption_refresh_origin(w);
    if (msg == WM_SIZE) caption_refresh_size(w);
    if (msg == WM_DPICHANGED) {
        caption_refresh_dpi(w);
        caption_refresh_origin(w);
        caption_refresh_size(w);
    }
    if (msg == WM_NCHITTEST) {
        caption_geo *g = caption_geo_for(w, 0);
        if (g && g->dpi > 0) {
            int px = GET_X_LPARAM(lp) - g->origin.x;
            int py = GET_Y_LPARAM(lp) - g->origin.y;
            int height = caption_scaled(LOWORD(bounds), g->dpi);
            int buttons = 3 * caption_scaled(caption_btn_units(bounds), g->dpi);
            int grip = caption_scaled(5, g->dpi);
            int left = px < grip, right = px >= g->cw - grip;
            if (!g->zoomed) {
                if (py < grip) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
                if (py >= g->ch - grip) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
            }
            if (py >= 0 && py < height && px >= 0 && px < g->cw - buttons)
                return HTCAPTION;
        }
    }
    if ((msg == WM_RBUTTONUP || msg == WM_CONTEXTMENU) && ((bounds >> 32) || is_main_window(w))) {
        // Genuine right-clicks arrive as WM_RBUTTONUP (client coords in lp) and,
        // for most windows, an OS-generated WM_CONTEXTMENU right after (screen
        // coords in lp). Deliver the menu once: RBUTTONUP is the primary leg;
        // CONTEXTMENU is the fallback for hosts that emit only CONTEXTMENU
        // (keyboard/other sources) and must be swallowed when it duplicates
        // the RBUTTONUP just handled (same window + point, within 500 ms).
        POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        POINT origin = {0, 0};
        POINT screen = pt;
        // Right-clicks on the custom top bar / caption buttons belong to the
        // native system menu. Posting the synthetic left-click + F10 there
        // triggers a drag loop or a second context menu.
        if (msg == WM_RBUTTONUP && caption_in_bar(w, pt, bounds)) return 0;
        if (msg == WM_RBUTTONUP) {
            ClientToScreen(w,&pt);
            ClientToScreen(w,&origin);
            screen = pt;
        } else {
            // WM_CONTEXTMENU: lp is already screen coords; (-1,-1) via keyboard
            // has no pointer position, so fall back to the client centre.
            screen = pt;
            if (pt.x == -1 && pt.y == -1) {
                RECT cr;
                if (GetClientRect(w,&cr)) {
                    POINT centre = {(cr.left + cr.right) / 2, (cr.top + cr.bottom) / 2};
                    ClientToScreen(w,&centre);
                    screen = centre;
                }
            }
            DWORD now = GetTickCount();
            if (context_hwnd == w && context_screen.x == screen.x &&
                context_screen.y == screen.y && now - context_tick < 500)
                return 0; // duplicate of the RBUTTONUP leg just delivered
            pt = screen;
            ScreenToClient(w,&pt);
            if (caption_in_bar(w, pt, bounds)) return 0;
            ClientToScreen(w,&origin);
        }
        context_point = screen;
        context_origin = origin;
        context_hwnd = w;
        context_screen = screen;
        context_tick = GetTickCount();
        // Give the shell keyboard focus BEFORE posting the synthetic sequence:
        // without focus the shell drops the F10 leg (EV_KEY) and the menu never
        // opens even though the menu contents are present. Order matters: the
        // click runs first so the row is selected, then F10 opens the menu
        // through the single window-wide binding in draw_main (ui_main.blood).
        // A hover-gated per-row F10 binding collided on KeyBind.id across rows
        // and silently dropped or misrouted right-clicks.
        // NOTE: no direct bleep_menu() shortcut here. The Blood Menu{5} handler
        // (ui.blood) is the only place that knows the live selection and builds
        // the state mask (selected / install-location / filters) bleep_menu
        // needs to grey Uninstall/Force Removal/Installation Folder correctly;
        // calling bleep_menu from C would show the popup for a stale selection
        // with a guessed mask. The synthetic F10 leg is therefore the correct
        // bridge ("same thread queue the shell/Blood actually reads").
        SetFocus(w);
        // Click lp is client coords: RBUTTONUP's lp already is; CONTEXTMENU's
        // lp is screen coords, so post the converted client point there.
        LPARAM click_lp = msg == WM_RBUTTONUP ? lp :
            MAKELPARAM((short)pt.x,(short)pt.y);
        PostMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,click_lp);
        PostMessageW(w,WM_LBUTTONUP,0,click_lp);
        PostMessageW(w,WM_KEYDOWN,VK_F10,1);
        PostMessageW(w,WM_KEYUP,VK_F10,0xC0000001);
        return 0;
    }
    if (msg == WM_NCCALCSIZE && wp) {
        if (IsZoomed(w)) {
            MONITORINFO mon = {0};
            mon.cbSize = sizeof(mon);
            if (GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mon))
                ((NCCALCSIZE_PARAMS *)lp)->rgrc[0] = mon.rcWork;
        }
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        caption_moving = 0;
        caption_geo *g = caption_geo_for(w, 0);
        if (g) g->hwnd = NULL;
        if (w == bleep_main_hwnd) bleep_main_hwnd = NULL;
        RemovePropW(w,BLEEP_DISPLAY_W L".Centered");
        RemoveWindowSubclass(w, caption_proc, id);
    }
    LRESULT hit = DefSubclassProc(w, msg, wp, lp);
    if (msg != WM_NCHITTEST || hit != HTCLIENT) return hit;
    // Hot cache: never recompute client geometry on every WM_NCHITTEST during
    // a modal move loop. This path only runs before the first cache fill.
    caption_geo *g = caption_geo_for(w, 0);
    if (g && g->dpi > 0) return hit;
    POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    RECT client;
    if (!ScreenToClient(w, &pt) || !GetClientRect(w, &client)) return hit;
    UINT dpi = GetDpiForWindow(w);
    int height = caption_scaled(LOWORD(bounds), (int)dpi);
    int buttons = 3 * caption_scaled(caption_btn_units(bounds), (int)dpi);
    if (!IsZoomed(w)) {
        int grip = scaled(w,5);
        int left = pt.x < grip, right = pt.x >= client.right - grip;
        if (pt.y < grip) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
        if (pt.y >= client.bottom - grip) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
    }
    if (pt.y < height && pt.x < client.right - buttons)
        return HTCAPTION;
    return hit;
}

uint64_t bleep_window(const wchar_t *title) {
    HWND w = NULL;
    while ((w = FindWindowExW(NULL, w, L"BloodUiWindowClass", title))) {
        if (GetWindowThreadProcessId(w, NULL) == GetCurrentThreadId())
            return (uintptr_t)w;
    }
    return 0;
}

static void center_geometry(RECT work, RECT anchor, RECT *box) {
    LONG width = min(box->right-box->left, work.right-work.left);
    LONG height = min(box->bottom-box->top, work.bottom-work.top);
    LONG x = max(work.left,min(work.right-width, anchor.left+(anchor.right-anchor.left-width)/2));
    LONG y = max(work.top,min(work.bottom-height, anchor.top+(anchor.bottom-anchor.top-height)/2));
    *box = (RECT){x,y,x+width,y+height};
}

static void center_window(HWND w, BOOL main) {
    HWND parent = main ? NULL : find_main_window();
    POINT mouse = {0};
    GetCursorPos(&mouse);
    HMONITOR mon = parent ? MonitorFromWindow(parent,MONITOR_DEFAULTTONEAREST)
                          : MonitorFromPoint(mouse,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {.cbSize=sizeof(info)};
    RECT box;
    if (!GetMonitorInfoW(mon,&info) || !GetWindowRect(w,&box)) return;
    RECT anchor = info.rcWork;
    if (parent && !IsIconic(parent)) GetWindowRect(parent,&anchor);
    // Moving to a different DPI monitor can resize the window synchronously.
    for (int pass=0;pass<2;++pass) {
        center_geometry(info.rcWork,anchor,&box);
        SetWindowPos(w,NULL,box.left,box.top,box.right-box.left,box.bottom-box.top,
                     SWP_NOACTIVATE|SWP_NOZORDER);
        if (!GetWindowRect(w,&box)) break;
    }
}

int bleep_caption(uint64_t hwnd, int height, int buttons, int menus) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w)) return 0;
    if (menus) bleep_main_hwnd = w;
    DWORD color = RGB(70,52,59);
    DwmSetWindowAttribute(w,34,&color,sizeof(color));
    // SetWindowSubclass with the same (proc,id) replaces the ref data instead
    // of stacking a second subclass, so a retried ChromeInit re-install is
    // safe and refreshes height/buttons/menus. Report the real result:
    // Blood's apply_full_window_chrome treats 0 as failure and must not
    // believe a subclass that was never installed.
    if (!SetWindowSubclass(w,caption_proc,1,(DWORD_PTR)MAKELONG(height,buttons) | ((DWORD_PTR)menus << 32)))
        return 0;
    if (!GetPropW(w,BLEEP_DISPLAY_W L".Centered")) {
        center_window(w,menus);
        SetPropW(w,BLEEP_DISPLAY_W L".Centered",(HANDLE)1);
    }
    // Seed cached geometry now: the fast WM_NCHITTEST path needs a valid dpi
    // before the first WINDOWPOSCHANGED/SIZE, else it falls back silently.
    caption_refresh_geo(w);
    return 1;
}

#include <objbase.h>
#include <stdlib.h>
static const unsigned char brand_icon[]={
#include "../generated/icon_embed.h"
};
static const unsigned char brand_font[]={
#embed "../assets/fonts/Cinzel-Bold.ttf"
};
__declspec(dllexport) const unsigned char cinzel_license[]={
#embed "../assets/fonts/Cinzel-OFL.txt"
};
static wchar_t assets[2][MAX_PATH];
static int assets_swept;
static void release_assets(void) {
    for (int i=0;i<2;i++) if (*assets[i]) DeleteFileW(assets[i]);
}

// Dead-process asset sweep (run once, before this process creates its own
// temps): bleep-<pid>-*.ico/ttf files whose owner pid is gone, plus legacy
// bleep-{GUID}.* orphans, are deleted. Live processes and our own assets
// are never touched; a crash therefore leaves at most two files that the
// next launch reclaims instead of accumulating forever. The third pattern
// covers depth-scan request/response temps (bleep-dscan-<pid>-*.tsv), whose
// creator pid is the killed GUI: a kill mid-scan strands the pair until this
// sweep reclaims them on the next launch.
static void sweep_dead_assets(void) {
    wchar_t dir[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir);
    if (!n || n+16>=MAX_PATH) return;
    const wchar_t *prefixes[3]={BLEEP_NAME_W L"-",BLEEP_NAME_W L"-",BLEEP_NAME_W L"-dscan-"};
    const wchar_t *exts[3]={L"ico",L"ttf",L"tsv"};
    DWORD self=GetCurrentProcessId();
    for (int e=0;e<3;e++) {
        wchar_t pat[MAX_PATH];
        swprintf(pat,MAX_PATH,L"%ls%ls*.%ls",dir,prefixes[e],exts[e]);
        WIN32_FIND_DATAW fd;
        HANDLE h=FindFirstFileW(pat,&fd);
        if (h==INVALID_HANDLE_VALUE) continue;
        int count=0;
        do {
            if (++count>256) break;
            size_t plen=wcslen(prefixes[e]);
            if (_wcsnicmp(fd.cFileName,prefixes[e],plen)) continue;
            if (wcslen(dir)+wcslen(fd.cFileName)>=MAX_PATH) continue;
            wchar_t full[MAX_PATH];
            swprintf(full,MAX_PATH,L"%ls%ls",dir,fd.cFileName);
            if (*assets[0] && !_wcsicmp(full,assets[0])) continue;
            if (*assets[1] && !_wcsicmp(full,assets[1])) continue;
            const wchar_t *p=fd.cFileName+plen;
            int dead=0;
            if (*p==L'{') dead=1; // legacy GUID-named orphan, never current
            else {
                unsigned long pid=0;
                int digits=0;
                while (*p>=L'0' && *p<=L'9') { pid=pid*10+(unsigned long)(*p-L'0'); digits++; p++; }
                if (digits && *p==L'-' && pid && pid!=self) {
                    HANDLE hp=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,(DWORD)pid);
                    if (!hp) dead=1;
                    else {
                        DWORD code=0;
                        dead=!(GetExitCodeProcess(hp,&code) && code==STILL_ACTIVE);
                        CloseHandle(hp);
                    }
                }
            }
            if (dead) DeleteFileW(full);
        } while (FindNextFileW(h,&fd));
        FindClose(h);
    }
}

int bleep_asset(int font, wchar_t *path, uint32_t capacity) {
    int i=!!font;
    if (!assets_swept) { assets_swept=1; sweep_dead_assets(); }
    if (!*assets[i]) {
        DWORD size=i?sizeof brand_font:sizeof brand_icon,written=0;
        const void *data=i?brand_font:brand_icon;
        wchar_t dir[MAX_PATH],file[MAX_PATH];
        DWORD n=GetTempPathW(MAX_PATH,dir);
        if (!data || !size || !n || n+50>=MAX_PATH) return 0;
        swprintf(file,MAX_PATH,L"%ls" BLEEP_NAME_W L"-%lu-%ls.%ls",dir,(unsigned long)GetCurrentProcessId(),i?L"font":L"icon",i?L"ttf":L"ico");
        HANDLE h=CreateFileW(file,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,NULL);
        if (h==INVALID_HANDLE_VALUE) {
            // Stale same-pid leftover from a dead process that held this
            // pid before us (or our own crashed earlier run): reclaim and
            // retry exactly once.
            DeleteFileW(file);
            h=CreateFileW(file,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,NULL);
            if (h==INVALID_HANDLE_VALUE) return 0;
        }
        BOOL ok=WriteFile(h,data,size,&written,NULL);
        CloseHandle(h);
        if (!ok || written!=size) { DeleteFileW(file); return 0; }
        if (!*assets[0] && !*assets[1]) atexit(release_assets);
        wcscpy_s(assets[i],MAX_PATH,file);
    }
    return wcscpy_s(path,capacity,assets[i])==0;
}
#include <shlobj.h>
#include <msi.h>

int bleep_pref(const wchar_t *key, int value, int fallback) {
    if (!key || !*key || wcschr(key, L'=') || wcschr(key, L'[') || wcschr(key, L']')) return -1;
    wchar_t path[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, path)) ||
        wcslen(path) + 24 >= MAX_PATH) return -1;
    wcscat_s(path, MAX_PATH, L"\\" BLEEP_DISPLAY_W);
    DWORD dir_attr = GetFileAttributesW(path);
    if (dir_attr != INVALID_FILE_ATTRIBUTES && (dir_attr & FILE_ATTRIBUTE_REPARSE_POINT)) return -1;
    if (value >= 0 && !CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return -1;
    wcscat_s(path, MAX_PATH, L"\\view.ini");
    if (value < 0) {
        wchar_t raw[32] = {0};
        if (!GetPrivateProfileStringW(L"Inventory", key, L"", raw, 32, path)) return fallback;
        return _wtoi(raw);
    }
    wchar_t num[32];
    swprintf(num, 32, L"%d", value);
    return WritePrivateProfileStringW(L"Inventory", key, num, path) ? value : -1;
}

int bleep_preference(int value) {
    wchar_t path[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, path)) ||
        wcslen(path) + 24 >= MAX_PATH) return -1;
    wcscat_s(path, MAX_PATH, L"\\" BLEEP_DISPLAY_W);
    DWORD dir_attr = GetFileAttributesW(path);
    if (dir_attr != INVALID_FILE_ATTRIBUTES && (dir_attr & FILE_ATTRIBUTE_REPARSE_POINT)) return -1;
    if (value >= 0 && !CreateDirectoryW(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return -1;
    wcscat_s(path, MAX_PATH, L"\\view.ini");
    if (value < 0) return GetPrivateProfileIntW(L"Inventory", L"HideMicrosoft", 0, path);
    return WritePrivateProfileStringW(L"Inventory", L"HideMicrosoft", value ? L"1" : L"0", path) ? value : -1;
}

// Only inspect values from a single ARP registration. Never follow a command or expand its arguments.
int bleep_registry(uint64_t hwnd, const wchar_t *source) {
    HWND owner=(HWND)(uintptr_t)hwnd;
    const wchar_t *paths[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
    };
    HKEY root = !_wcsnicmp(source,L"HKCU\\",5) ? HKEY_CURRENT_USER :
                !_wcsnicmp(source,L"HKLM\\",5) ? HKEY_LOCAL_MACHINE : NULL;
    HKEY key=NULL;
    if (root) for (unsigned i=0;i<ARRAYSIZE(paths);++i) {
        size_t n=wcslen(paths[i]);
        if (_wcsnicmp(source+5,paths[i],n)) continue;
        const wchar_t *leaf=source+5+n;
        if (*leaf && !wcschr(leaf,L'\\'))
            RegOpenKeyExW(root,source+5,0,KEY_QUERY_VALUE|KEY_WOW64_64KEY,&key);
        break;
    }
    if (!key) return bleep_panel(owner,L"Registry entry",L"This program has no readable uninstall key. See Program properties for its registration identifier.");
    const wchar_t *fields[]={L"DisplayName",L"Publisher",L"DisplayVersion",L"InstallDate",
        L"EstimatedSize",L"InstallLocation",L"InstallSource",L"DisplayIcon",L"WindowsInstaller",
        L"UninstallString",L"QuietUninstallString",L"URLInfoAbout",L"HelpLink"};
    wchar_t *text=calloc(65536,sizeof(wchar_t));
    if (!text) { RegCloseKey(key); return 0; }
    swprintf_s(text,65536,L"Key:\t%ls",source);
    for (unsigned i=0;i<ARRAYSIZE(fields);++i) {
        wchar_t value[4096]={0};
        DWORD len=sizeof(value)-sizeof(wchar_t),type=0;
        if (RegQueryValueExW(key,fields[i],NULL,&type,(BYTE*)value,&len)!=ERROR_SUCCESS) continue;
        if (type==REG_DWORD && len==sizeof(DWORD)) {
            DWORD num;
            memcpy(&num,value,sizeof(num));
            swprintf_s(value,ARRAYSIZE(value),L"%lu%ls",num,i==4 ? L" KB" : L"");
        } else if (type!=REG_SZ && type!=REG_EXPAND_SZ) continue;
        if (!value[0]) continue;
        for (wchar_t *p=value; *p; ++p) if (*p<32) *p=L' ';
        size_t at=wcslen(text);
        swprintf_s(text+at,65536-at,L"\n%ls:\t%ls",fields[i],value);
    }
    RegCloseKey(key);
    int result=bleep_panel(owner,L"Registry entry",text);
    free(text);
    return result;
}

int bleep_folder(uint64_t hwnd, const wchar_t *path) {
    if (!path || !path[0] || path[1]!=L':' || path[2]!=L'\\' ||
        wcslen(path)>32000 || wcspbrk(path,L"*?")) return 0;
    wchar_t *text=calloc(65536,sizeof(wchar_t));
    if (!text) return 0;
    swprintf_s(text,65536,L"%ls\\*",path);
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(text,&fd);
    swprintf_s(text,65536,L"Location:\t%ls",path);
    if (h==INVALID_HANDLE_VALUE) {
        wcscat_s(text,65536,GetLastError()==ERROR_FILE_NOT_FOUND ? L"\nEmpty folder" : L"\nFolder unavailable or access denied.");
    } else {
        unsigned shown=0;
        size_t at=wcslen(text);
        do {
            if (!wcscmp(fd.cFileName,L".") || !wcscmp(fd.cFileName,L"..")) continue;
            if (shown==200 || at>65000) { wcscat_s(text,65536,L"\nAdditional items omitted."); break; }
            const wchar_t *kind=(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ? L"Folder" : L"File";
            int n=swprintf_s(text+at,65536-at,L"\n%ls:\t%ls",kind,fd.cFileName);
            if (n<0) break;
            at+=(size_t)n;
            ++shown;
        } while (FindNextFileW(h,&fd));
        FindClose(h);
        if (!shown) wcscat_s(text,65536,L"\nEmpty folder");
    }
    int result=bleep_panel((HWND)(uintptr_t)hwnd,L"Installation folder",text);
    free(text);
    return result;
}

// Never execute command lines from Add/Remove Programs.
#include <process.h>
static HANDLE msi_worker;
static wchar_t msi_code[39];
static INSTALLUILEVEL msi_ui;

static unsigned __stdcall uninstall_product(void *unused) {
    INSTALLUILEVEL prev=MsiSetInternalUI(msi_ui,NULL);
    UINT rc=ERROR_INSTALL_ALREADY_RUNNING;
    for (int attempt=0;attempt<40 && rc==ERROR_INSTALL_ALREADY_RUNNING;attempt++) {
        rc=MsiConfigureProductExW(msi_code,INSTALLLEVEL_DEFAULT,INSTALLSTATE_ABSENT,L"REBOOT=ReallySuppress");
        if (rc==ERROR_INSTALL_ALREADY_RUNNING) Sleep(250);
    }
    MsiSetInternalUI(prev,NULL);
    return rc;
}

static int msi_finish(void) {
    DWORD rc=ERROR_INSTALL_FAILURE;
    GetExitCodeThread(msi_worker,&rc);
    CloseHandle(msi_worker);
    msi_worker=NULL;
    if (rc==ERROR_INSTALL_USEREXIT) return -1;
    if (rc==ERROR_SUCCESS_REBOOT_REQUIRED || rc==ERROR_SUCCESS_REBOOT_INITIATED) return 2;
    return rc==ERROR_SUCCESS ? 1 : -(int)rc;
}

int bleep_msi_result(void) {
    if (!msi_worker) return 0;
    if (WaitForSingleObject(msi_worker,0)==WAIT_TIMEOUT) return 3;
    return msi_finish();
}

int bleep_wait_msi(DWORD ms) {
    if (!msi_worker) return 0;
    if (WaitForSingleObject(msi_worker,ms)==WAIT_TIMEOUT) return 3;
    return msi_finish();
}

static int start_product(const wchar_t *code,const wchar_t *expected,int launch,INSTALLUILEVEL ui) {
    wchar_t name[512];
    DWORD size = 512;
    if (wcslen(code) != 38 || code[0] != L'{' || code[37] != L'}' ||
        MsiQueryProductStateW(code) != INSTALLSTATE_DEFAULT ||
        MsiGetProductInfoW(code, L"ProductName", name, &size) != ERROR_SUCCESS ||
        !size || _wcsicmp(expected, name)) return 0;
    if (!launch) return 1;
    if (msi_worker) {
        // Never block the UI caller on a previous MSI worker: report
        // busy (-999) immediately; the caller polls bleep_msi_result.
        if (WaitForSingleObject(msi_worker,0)==WAIT_TIMEOUT) return -999;
        CloseHandle(msi_worker);
        msi_worker=NULL;
    }
    msi_ui=ui;
    wcscpy_s(msi_code,39,code);
    msi_worker=(HANDLE)_beginthreadex(NULL,0,uninstall_product,NULL,0,NULL);
    return msi_worker ? 3 : 0;
}
int bleep_msi(uint64_t hwnd,const wchar_t *code,const wchar_t *expected,int launch) {
    return start_product(code,expected,launch,INSTALLUILEVEL_NONE);
}
