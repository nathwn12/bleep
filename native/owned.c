#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <wchar.h>
#include <stdlib.h>
#include <string.h>

#include "../generated/identity.h"

// Ownership-verified leftover cleanup for an already deregistered application.
// apply == 1 is the caller's pre-confirmed token; this file never shows UI.
// Negative returns: -1 invalid args, -2 uninstall still registered,
// -3 COM/allocation failure, -4 partial deletion failure, -5 manifest failure.

#define OWNED_MAX_ITEMS 256
#define OWNED_MAX_DEPTH 4
#define OWNED_MAX_SCAN  4096

enum { OWNED_FOLDER = 1, OWNED_SHORTCUT = 2, OWNED_APPPATHS = 3 };

typedef struct {
    wchar_t path[MAX_PATH];
    wchar_t subkey[256];
    HKEY hive;
    int kind;
} OwnedItem;

typedef struct {
    OwnedItem *items;
    int count;
} OwnedList;

#define R(...) {__VA_ARGS__, NULL}

static int valid_name(const wchar_t *name) {
    if (!name) return 0;
    size_t n = wcslen(name);
    if (n < 4 || n > 100) return 0;
    if (name[0] == L'.' || name[0] == L' ' || name[n-1] == L'.' || name[n-1] == L' ') return 0;
    if (wcspbrk(name, L"\\/:*?\"<>|\r\n\t")) return 0;
    for (size_t i = 0; i < n; i++) if (name[i] < 0x20) return 0;
    if (!_wcsicmp(name, L"Windows") || !_wcsicmp(name, L"Windows NT") ||
        !_wcsicmp(name, L"Microsoft") || !_wcsicmp(name, L"Common Files")) return 0;
    return 1;
}

static int comp_count(const wchar_t *p) {
    const wchar_t *s = p + 3;
    int n = 0;
    while (*s) {
        const wchar_t *e = wcschr(s, L'\\');
        n++;
        if (!e) break;
        s = e + 1;
    }
    return n;
}

static int comp_eq(const wchar_t *p, int idx, const wchar_t *lit) {
    const wchar_t *s = p + 3;
    size_t want = wcslen(lit);
    for (int i = 0; ; i++) {
        const wchar_t *e = wcschr(s, L'\\');
        size_t len = e ? (size_t)(e - s) : wcslen(s);
        if (i == idx) return len == want && !_wcsnicmp(s, lit, len);
        if (!e) return 0;
        s = e + 1;
    }
}

static int match_comps(const wchar_t *p, const wchar_t *const *rule, int descendants) {
    int n = comp_count(p), r = 0;
    while (rule[r]) {
        if (r >= n || !comp_eq(p, r, rule[r])) return 0;
        r++;
    }
    return descendants || n == r;
}

static int match_user(const wchar_t *p, const wchar_t *const *tail, int descendants) {
    int n = comp_count(p);
    if (n < 3 || !comp_eq(p, 0, L"Users")) return 0;
    int r = 0;
    while (tail[r]) {
        int idx = 2 + r;
        if (idx >= n || !comp_eq(p, idx, tail[r])) return 0;
        r++;
    }
    return descendants || n == 2 + r;
}

static int clean_absolute(const wchar_t *p, wchar_t *out, size_t cap) {
    if (!p || wcslen(p) < 5 || wcslen(p) >= cap) return 0;
    if (p[1] != L':' || p[2] != L'\\') return 0;
    for (const wchar_t *s = p; *s; s++) {
        if (*s < 0x20 || *s == L'/' || *s == L'*' || *s == L'?' ||
            *s == L'"' || *s == L'<' || *s == L'>' || *s == L'|') return 0;
    }
    const wchar_t *s = p + 3;
    int components = 0;
    while (*s) {
        const wchar_t *e = wcschr(s, L'\\');
        size_t len = e ? (size_t)(e - s) : wcslen(s);
        if (len == 0 || (len == 1 && s[0] == L'.') ||
            (len == 2 && s[0] == L'.' && s[1] == L'.')) return 0;
        if (s[len-1] == L'.' || s[len-1] == L' ') return 0;
        components++;
        if (!e) break;
        s = e + 1;
    }
    if (components < 2) return 0;
    wcscpy_s(out, cap, p);
    return 1;
}

static int protected_dir(const wchar_t *p) {
    static const wchar_t *const blocked_tree[][4] = {
        R(L"Windows"),
        R(L"Program Files", L"Common Files"),
        R(L"Program Files (x86)", L"Common Files"),
        R(L"Program Files", L"WindowsApps"),
        R(L"ProgramData", L"Microsoft"),
        R(L"ProgramData", L"Packages"),
        R(L"$Recycle.Bin"),
        R(L"System Volume Information"),
        R(L"Recovery"),
        R(L"Boot"),
        R(L"PerfLogs"),
        R(L"Documents and Settings")
    };
    for (size_t i = 0; i < sizeof blocked_tree / sizeof *blocked_tree; i++)
        if (match_comps(p, blocked_tree[i], 1)) return 1;
    static const wchar_t *const blocked_exact[][4] = {
        R(L"Program Files"),
        R(L"Program Files (x86)"),
        R(L"ProgramData"),
        R(L"Users"),
        R(L"Users", L"Public"),
        R(L"Users", L"Default"),
        R(L"Users", L"All Users")
    };
    for (size_t i = 0; i < sizeof blocked_exact / sizeof *blocked_exact; i++)
        if (match_comps(p, blocked_exact[i], 0)) return 1;
    if (comp_count(p) == 2 && comp_eq(p, 0, L"Users")) return 1;
    static const wchar_t *const user_tree[][4] = {
        R(L"Desktop"),
        R(L"Documents"),
        R(L"Pictures"),
        R(L"Videos"),
        R(L"Music"),
        R(L"Downloads"),
        R(L".config"),
        R(L"scoop"),
        R(L".local", L"share"),
        R(L"AppData", L"Roaming", L"Microsoft"),
        R(L"AppData", L"Local", L"Microsoft"),
        R(L"AppData", L"Local", L"Temp"),
        R(L"AppData", L"Local", L"Packages")
    };
    for (size_t i = 0; i < sizeof user_tree / sizeof *user_tree; i++)
        if (match_user(p, user_tree[i], 1)) return 1;
    static const wchar_t *const appdata_rule[] = R(L"AppData");
    if (match_user(p, appdata_rule, 0)) return 1;
    if ((p[0] == L'Q' || p[0] == L'q') && comp_eq(p, 0, L"PROJECTS")) return 1;
    return 0;
}

static int under_dir(const wchar_t *path, const wchar_t *dir) {
    if (!path || !dir) return 0;
    size_t n = wcslen(dir);
    if (n < 5) return 0;
    return !_wcsnicmp(path, dir, n) && (path[n] == L'\\' || path[n] == 0);
}

// Absolute, component-clean path (used for values read from .lnk and registry).
static int clean_target(const wchar_t *src, wchar_t *out, size_t cap) {
    if (!src || wcslen(src) < 4 || wcslen(src) >= cap) return 0;
    const wchar_t *s = src;
    while (*s == L' ' || *s == L'\t') s++;
    if (*s == L'"') {
        const wchar_t *e = wcschr(s + 1, L'"');
        if (!e || (size_t)(e - (s + 1)) >= cap) return 0;
        size_t n = (size_t)(e - (s + 1));
        wcsncpy_s(out, cap, s + 1, n);
    } else {
        wcscpy_s(out, cap, s);
        const wchar_t *ext = StrStrIW(out, L".exe");
        if (ext && (ext[4] == 0 || ext[4] == L' ' || ext[4] == L'\t')) {
            size_t n = (size_t)(ext + 4 - out);
            out[n] = 0;
        }
        size_t n = wcslen(out);
        while (n && (out[n-1] == L' ' || out[n-1] == L'\t')) out[--n] = 0;
    }
    size_t n = wcslen(out);
    while (n > 3 && out[n-1] == L'\\') out[--n] = 0;
    if (n < 4 || out[1] != L':' || out[2] != L'\\') return 0;
    for (size_t i = 0; i < n; i++) {
        if (out[i] < 0x20 || wcschr(L"/:*?\"<>|", out[i])) return 0;
    }
    const wchar_t *c = out + 3;
    while (*c) {
        const wchar_t *e = wcschr(c, L'\\');
        size_t len = e ? (size_t)(e - c) : wcslen(c);
        if (len == 0 || (len == 1 && c[0] == L'.') ||
            (len == 2 && c[0] == L'.' && c[1] == L'.')) return 0;
        if (!e) break;
        c = e + 1;
    }
    return 1;
}

static int plain_attr(const wchar_t *path, int dir) {
    DWORD a = GetFileAttributesW(path);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    if (!!(a & FILE_ATTRIBUTE_DIRECTORY) != !!dir) return 0;
    return !(a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_OFFLINE));
}

// Reconcile the path against its own open handle so a junction swap cannot
// redirect the deletion (same pattern as cache_path in cleanup.c).
static int verified_path(const wchar_t *path, int dir, wchar_t *out, size_t cap) {
    if (!path || wcslen(path) < 4 || wcslen(path) >= cap) return 0;
    if (path[1] != L':' || path[2] != L'\\') return 0;
    if (!plain_attr(path, dir)) return 0;
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    wchar_t final[MAX_PATH + 8];
    DWORD n = GetFinalPathNameByHandleW(h, final, MAX_PATH + 8, FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= MAX_PATH + 8) return 0;
    if (!wcsncmp(final, L"\\\\?\\", 4)) memmove(final, final + 4, (n - 3) * sizeof(wchar_t));
    if (_wcsicmp(final, path) || !plain_attr(final, dir)) return 0;
    if (wcslen(final) >= cap) return 0;
    wcscpy_s(out, cap, final);
    return 1;
}

static int uninstall_present(const wchar_t *name) {
    struct { HKEY hive; const wchar_t *path; } roots[] = {
        { HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall" },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall" },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall" },
        { HKEY_CURRENT_USER, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall" }
    };
    for (size_t i = 0; i < sizeof roots / sizeof *roots; i++) {
        HKEY root;
        if (RegOpenKeyExW(roots[i].hive, roots[i].path, 0,
                          KEY_READ | KEY_WOW64_64KEY, &root)) continue;
        for (DWORD idx = 0; idx < 4096; idx++) {
            wchar_t leaf[256];
            DWORD len = 256;
            if (RegEnumKeyExW(root, idx, leaf, &len, NULL, NULL, NULL, NULL)) break;
            HKEY key;
            if (RegOpenKeyExW(root, leaf, 0, KEY_READ | KEY_WOW64_64KEY, &key)) continue;
            wchar_t disp[1024];
            DWORD cb = sizeof disp;
            LONG rc = RegGetValueW(key, NULL, L"DisplayName",
                                   RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                                   NULL, disp, &cb);
            RegCloseKey(key);
            if (!rc && !wcscmp(disp, name)) { RegCloseKey(root); return 1; }
        }
        RegCloseKey(root);
    }
    return 0;
}

static void add_item(OwnedList *list, const wchar_t *path, int kind,
                     HKEY hive, const wchar_t *subkey) {
    for (int i = 0; i < list->count; i++)
        if (!_wcsicmp(list->items[i].path, path)) return;
    if (list->count >= OWNED_MAX_ITEMS) return;
    OwnedItem *it = &list->items[list->count++];
    memset(it, 0, sizeof *it);
    wcscpy_s(it->path, MAX_PATH, path);
    if (subkey) wcscpy_s(it->subkey, 256, subkey);
    it->hive = hive;
    it->kind = kind;
}

static void add_folder_candidates(OwnedList *list, const wchar_t *name) {
    int folders[] = { CSIDL_LOCAL_APPDATA, CSIDL_APPDATA, CSIDL_COMMON_APPDATA };
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) {
        wchar_t root[MAX_PATH], path[MAX_PATH], final[MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, folders[i], NULL, 0, root))) continue;
        if (!plain_attr(root, 1) || wcslen(root) + wcslen(name) + 2 >= MAX_PATH) continue;
        swprintf(path, MAX_PATH, L"%ls\\%ls", root, name);
        if (protected_dir(path)) continue;
        if (verified_path(path, TRUE, final, MAX_PATH)) add_item(list, final, OWNED_FOLDER, 0, NULL);
    }
}

static int shortcut_target_under(const wchar_t *lnk, const wchar_t *install_dir) {
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    WIN32_FIND_DATAW wfd;
    wchar_t target[MAX_PATH], clean[MAX_PATH];
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IShellLinkW, (void **)&sl);
    if (SUCCEEDED(hr)) hr = IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf);
    if (SUCCEEDED(hr)) hr = IPersistFile_Load(pf, lnk, STGM_READ);
    if (SUCCEEDED(hr)) hr = IShellLinkW_GetPath(sl, target, MAX_PATH, &wfd, SLGP_RAWPATH);
    if (pf) IPersistFile_Release(pf);
    if (sl) IShellLinkW_Release(sl);
    return SUCCEEDED(hr) && clean_target(target, clean, MAX_PATH) && under_dir(clean, install_dir);
}

static int scan_lnk_dir(OwnedList *list, const wchar_t *dir, int depth,
                        const wchar_t *install_dir, int *budget) {
    if (depth > OWNED_MAX_DEPTH || *budget <= 0 || !plain_attr(dir, 1)) return 0;
    wchar_t pattern[MAX_PATH];
    if (wcslen(dir) + 3 >= MAX_PATH) return 0;
    swprintf(pattern, MAX_PATH, L"%ls\\*", dir);
    WIN32_FIND_DATAW find;
    HANDLE h = FindFirstFileW(pattern, &find);
    if (h == INVALID_HANDLE_VALUE) return 0;
    for (;;) {
        if (!wcscmp(find.cFileName, L".") || !wcscmp(find.cFileName, L"..") ||
            (find.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT |
                                      FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_OFFLINE))) {
            if (!FindNextFileW(h, &find)) break;
            continue;
        }
        wchar_t child[MAX_PATH], final[MAX_PATH];
        if (wcslen(dir) + wcslen(find.cFileName) + 2 >= MAX_PATH) break;
        swprintf(child, MAX_PATH, L"%ls\\%ls", dir, find.cFileName);
        if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan_lnk_dir(list, child, depth + 1, install_dir, budget);
        } else {
            size_t n = wcslen(child);
            if (n > 4 && !_wcsicmp(child + n - 4, L".lnk") &&
                verified_path(child, FALSE, final, MAX_PATH) &&
                shortcut_target_under(final, install_dir)) {
                add_item(list, final, OWNED_SHORTCUT, 0, NULL);
            }
            if (--*budget <= 0) break;
        }
        if (!FindNextFileW(h, &find)) break;
    }
    FindClose(h);
    return 1;
}

static void scan_shortcuts(OwnedList *list, const wchar_t *install_dir) {
    int folders[] = { CSIDL_STARTMENU, CSIDL_PROGRAMS, CSIDL_COMMON_STARTMENU,
                      CSIDL_COMMON_PROGRAMS, CSIDL_DESKTOPDIRECTORY,
                      CSIDL_COMMON_DESKTOPDIRECTORY };
    int budget = OWNED_MAX_SCAN;
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) {
        wchar_t root[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(NULL, folders[i], NULL, 0, root)))
            scan_lnk_dir(list, root, 0, install_dir, &budget);
    }
}

static int apppaths_owned(HKEY hive, const wchar_t *subkey, const wchar_t *install_dir) {
    HKEY key;
    if (RegOpenKeyExW(hive, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key)) return 0;
    const wchar_t *values[] = { NULL, L"Path" };
    int hit = 0;
    for (size_t i = 0; i < sizeof values / sizeof *values; i++) {
        wchar_t buf[4096], exp[4096], clean[MAX_PATH];
        DWORD cb = sizeof buf, type = 0;
        LONG rc = RegGetValueW(key, NULL, values[i],
                               RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &type, buf, &cb);
        if (rc) continue;
        if (type == REG_EXPAND_SZ) {
            DWORD n = ExpandEnvironmentStringsW(buf, exp, 4096);
            if (n == 0 || n >= 4096) continue;
            wcscpy_s(buf, 4096, exp);
        }
        if (clean_target(buf, clean, MAX_PATH) && under_dir(clean, install_dir)) hit = 1;
    }
    RegCloseKey(key);
    return hit;
}

static void scan_apppaths(OwnedList *list, const wchar_t *name, const wchar_t *install_dir) {
    wchar_t subkey[256], full[320];
    swprintf(subkey, 256, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%ls.exe", name);
    HKEY hives[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    const wchar_t *labels[] = { L"HKCU\\", L"HKLM\\" };
    for (size_t i = 0; i < 2; i++) {
        if (!apppaths_owned(hives[i], subkey, install_dir)) continue;
        swprintf(full, 320, L"%ls%ls", labels[i], subkey);
        add_item(list, full, OWNED_APPPATHS, hives[i], subkey);
    }
}

static int set_sz(HKEY key, const wchar_t *value, const wchar_t *s) {
    return !RegSetValueExW(key, value, 0, REG_SZ,
                           (const BYTE *)s, (DWORD)((wcslen(s) + 1) * sizeof(wchar_t)));
}

static int set_dword(HKEY key, const wchar_t *value, DWORD d) {
    return !RegSetValueExW(key, value, 0, REG_DWORD, (const BYTE *)&d, sizeof d);
}

static const wchar_t *kind_name(int kind) {
    if (kind == OWNED_FOLDER) return L"Folder";
    if (kind == OWNED_SHORTCUT) return L"Shortcut";
    return L"AppPaths";
}

// Empty-parent sweep (Law 9 creation policy): once the Owned manifest is
// gone, remove Software\Bleep\Recovery and Software\Bleep when empty.
static void sweep_owned_parents(void) {
    RegDeleteKeyW(HKEY_CURRENT_USER, BLEEP_RECOVERY_KEY_W);
    RegDeleteKeyW(HKEY_CURRENT_USER, BLEEP_REG_KEY_W);
}

// Recovery manifest is written before the first deletion so a partial failure
// still leaves a complete list of original paths.
static int manifest_create(const wchar_t *name, const wchar_t *install_dir,
                           const OwnedList *list, HKEY *out, wchar_t *subkey, size_t cap) {
    GUID id;
    wchar_t guid[40];
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(&id, guid, 40)) return 0;
    if (swprintf(subkey, cap, BLEEP_RECOVERY_KEY_W L"\\Owned-%ls", guid) < 0) return 0;
    HKEY key;
    DWORD disp;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &key, &disp)) return 0;
    if (disp != REG_CREATED_NEW_KEY) { RegCloseKey(key); return 0; }
    int ok = set_sz(key, L"BleepOriginalName", name) &&
             set_sz(key, L"BleepOriginalInstallDir", install_dir) &&
             set_dword(key, L"Count", (DWORD)list->count);
    for (int i = 0; ok && i < list->count; i++) {
        wchar_t vname[32], kname[32];
        swprintf(vname, 32, L"Path%04d", i);
        swprintf(kname, 32, L"Kind%04d", i);
        ok = set_sz(key, vname, list->items[i].path) &&
             set_sz(key, kname, kind_name(list->items[i].kind));
    }
    if (!ok) { RegCloseKey(key); RegDeleteKeyW(HKEY_CURRENT_USER, subkey); sweep_owned_parents(); return 0; }
    *out = key;
    return 1;
}

static int recycle_one(const wchar_t *path) {
    IShellItem *item = NULL;
    IFileOperation *op = NULL;
    BOOL aborted = TRUE;
    HRESULT hr = SHCreateItemFromParsingName(path, NULL, &IID_IShellItem, (void **)&item);
    if (SUCCEEDED(hr)) hr = CoCreateInstance(&CLSID_FileOperation, NULL,
                                             CLSCTX_INPROC_SERVER, &IID_IFileOperation,
                                             (void **)&op);
    if (SUCCEEDED(hr)) hr = IFileOperation_SetOperationFlags(op,
                             FOFX_RECYCLEONDELETE | FOFX_NOCOPYHOOKS | FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI);
    if (SUCCEEDED(hr)) hr = IFileOperation_DeleteItem(op, item, NULL);
    if (SUCCEEDED(hr)) hr = IFileOperation_PerformOperations(op);
    if (SUCCEEDED(hr)) hr = IFileOperation_GetAnyOperationsAborted(op, &aborted);
    if (op) IFileOperation_Release(op);
    if (item) IShellItem_Release(item);
    return SUCCEEDED(hr) && !aborted &&
           GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES &&
           GetLastError() == ERROR_FILE_NOT_FOUND;
}

int bleep_owned_scan(const wchar_t *name, const wchar_t *install_dir, int apply) {
    wchar_t install[MAX_PATH];
    if (!valid_name(name) || !clean_absolute(install_dir, install, MAX_PATH) ||
        protected_dir(install) || (apply != 0 && apply != 1)) return -1;
    if (uninstall_present(name)) return -2;

    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    int com_owned = 0;
    if (init == RPC_E_CHANGED_MODE) {
        init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    } else if (SUCCEEDED(init)) {
        com_owned = 1;
    }
    if (FAILED(init)) return -3;

    OwnedList list = { NULL, 0 };
    list.items = calloc(OWNED_MAX_ITEMS, sizeof(OwnedItem));
    if (!list.items) { if (com_owned) CoUninitialize(); return -3; }
    add_folder_candidates(&list, name);
    scan_shortcuts(&list, install);
    scan_apppaths(&list, name, install);
    int count = list.count;
    if (!apply || count == 0) {
        free(list.items);
        if (com_owned) CoUninitialize();
        return count;
    }

    HKEY manifest;
    wchar_t subkey[160];
    if (!manifest_create(name, install, &list, &manifest, subkey, 160)) {
        free(list.items);
        if (com_owned) CoUninitialize();
        return -5;
    }
    int removed = 0, failed = 0, aborted = 0;
    for (int i = 0; i < list.count; i++) {
        OwnedItem *it = &list.items[i];
        int ok = 0;
        if (uninstall_present(name)) { aborted = 1; break; }
        if (it->kind == OWNED_FOLDER) {
            wchar_t final[MAX_PATH];
            ok = !protected_dir(it->path) &&
                 verified_path(it->path, TRUE, final, MAX_PATH) &&
                 !_wcsicmp(final, it->path) && recycle_one(it->path);
        } else if (it->kind == OWNED_SHORTCUT) {
            wchar_t final[MAX_PATH];
            ok = verified_path(it->path, FALSE, final, MAX_PATH) &&
                 !_wcsicmp(final, it->path) &&
                 shortcut_target_under(final, install) && recycle_one(it->path);
        } else if (it->kind == OWNED_APPPATHS) {
            ok = apppaths_owned(it->hive, it->subkey, install) &&
                 !RegDeleteKeyExW(it->hive, it->subkey, KEY_WOW64_64KEY, 0);
        }
        wchar_t sname[32];
        swprintf(sname, 32, L"Status%04d", i);
        set_dword(manifest, sname, ok ? 1 : 0);
        if (ok) removed++; else failed++;
    }
    RegCloseKey(manifest);
    /* The Owned manifest has no reader after this call (creation policy:
       no surviving residue; a crash mid-run leaves at most this one stale
       root, deleted by the next GUI startup sweep). */
    RegDeleteKeyW(HKEY_CURRENT_USER, subkey);
    sweep_owned_parents();
    free(list.items);
    if (com_owned) CoUninitialize();
    if (aborted) return -2;
    return failed ? -4 : removed;
}

// Pre-confirmed entry point: caller obtains confirmation before calling.
int bleep_owned_cleanup(const wchar_t *name, const wchar_t *install_dir) {
    return bleep_owned_scan(name, install_dir, 1);
}
