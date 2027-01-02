#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <winsvc.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <taskschd.h>
#include <ole2.h>
#include <oleauto.h>
#include <objbase.h>
#include <wchar.h>
#include <stdlib.h>
#include <string.h>

#include "../generated/identity.h"

/*
 * Win32 footprint tracer + guarded cleaner for bleep.
 *
 *   int bleep_trace_report(const wchar_t *name, const wchar_t *publisher,
 *                          const wchar_t *install_dir, const wchar_t *src,
 *                          wchar_t *out, DWORD cap_chars);
 *   int bleep_clean_trace(const wchar_t *report, const wchar_t *tag, int apply);
 *   int bleep_clean_findings(const wchar_t *report, const wchar_t *tag, int apply);
 *
 * Report lines: "KIND\tCONF\tPATH\tDETAIL\n"
 *   KIND: 1=shortcut, 2=registry, 3=service, 4=task, 5=folder, 6=file, 7=apppath
 *   CONF: 2=owned, 1=likely, 0=uncertain
 *
 * Never shows UI, never launches the GUI: shortcuts/folders/files attempt
 * Recycle Bin via IFileOperation, with silent direct removal only if recycle
 * is unavailable.
 */

#define TRACE_MAX_ITEMS      1024
#define TRACE_MAX_CHARS      262144
#define TRACE_MAX_PATH       1024
#define TRACE_MAX_DETAIL     1024
#define TRACE_MAX_SCAN       4096
#define TRACE_MAX_DEPTH      4
#define TRACE_MAX_FILES      4096
#define TRACE_MAX_VALUES     256
#define TRACE_MAX_REG_DEPTH  4
#define TRACE_MAX_REG_DATA   65536
#define TRACE_MAX_TASKS      2048
#define TRACE_MAX_SERVICES   4096

enum {
    TRACE_SHORTCUT = 1, TRACE_REGISTRY = 2, TRACE_SERVICE = 3,
    TRACE_TASK = 4, TRACE_FOLDER = 5, TRACE_FILE = 6, TRACE_APPPATH = 7
};

typedef struct {
    int kind;
    int conf;
    wchar_t path[TRACE_MAX_PATH];
    wchar_t detail[TRACE_MAX_DETAIL];
    int seq;
} TraceItem;

typedef struct {
    TraceItem items[TRACE_MAX_ITEMS];
    int count;
    int dropped;        /* add_item calls rejected at TRACE_MAX_ITEMS */
    int dropped_files;  /* install-dir files past TRACE_MAX_FILES */
} TraceList;

typedef struct {
    wchar_t *buf;
    DWORD cap;
    DWORD len;
} TextBuf;

#define R(...) { __VA_ARGS__, NULL }

/* ---------- primitives ---------- */

static int valid_app_name(const wchar_t *name) {
    if (!name) return 0;
    size_t n = wcslen(name);
    if (n < 2 || n > 100) return 0;
    if (name[0] == L'.' || name[0] == L' ' || name[n - 1] == L'.' || name[n - 1] == L' ') return 0;
    if (wcspbrk(name, L"\\/:*?\"<>|\r\n\t")) return 0;
    for (size_t i = 0; i < n; i++) if (name[i] < 0x20) return 0;
    if (!_wcsicmp(name, L"Windows") || !_wcsicmp(name, L"Windows NT") ||
        !_wcsicmp(name, L"Microsoft") || !_wcsicmp(name, L"CLSID") ||
        !_wcsicmp(name, L"Common Files") || !_wcsicmp(name, BLEEP_DISPLAY_W)) return 0;
    return 1;
}

static int valid_tag(const wchar_t *tag) {
    if (!tag) return 0;
    size_t n = wcslen(tag);
    if (n < 1 || n > 80) return 0;
    if (tag[0] == L'.' || wcspbrk(tag, L"\\/:*?\"<>|\r\n\t.")) return 0;
    for (size_t i = 0; i < n; i++) if (tag[i] < 0x20) return 0;
    return 1;
}

static int drive_abs(const wchar_t *p) {
    if (!p) return 0;
    return ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) &&
           p[1] == L':' && p[2] == L'\\';
}

static void strip_trailing(WCHAR *p) {
    size_t n = wcslen(p);
    while (n > 3 && p[n - 1] == L'\\') p[--n] = 0;
}

static int clean_syntax(const wchar_t *p) {
    if (!drive_abs(p)) return 0;
    for (const wchar_t *q = p; *q; ++q) {
        if (*q < 0x20 || *q == L'"' || *q == L'<' || *q == L'>' ||
            *q == L'|' || *q == L'*' || *q == L'?' || *q == L'/') return 0;
        if (q[0] == L'.' && q[1] == L'.' && (q[2] == L'\\' || q[2] == 0)) return 0;
    }
    return 1;
}

static int clean_absolute(const wchar_t *src, wchar_t *out, size_t cap) {
    wchar_t norm[TRACE_MAX_PATH];
    if (!src || !*src || wcslen(src) >= TRACE_MAX_PATH || cap > TRACE_MAX_PATH) return 0;
    if (!GetFullPathNameW(src, TRACE_MAX_PATH, norm, NULL)) return 0;
    if (!clean_syntax(norm)) return 0;
    strip_trailing(norm);
    if (wcslen(norm) < 5 || wcslen(norm) >= cap) return 0;
    wcscpy_s(out, cap, norm);
    return 1;
}

// Normalizes a value or shortcut target to an absolute executable/directory path.
static int clean_target(const wchar_t *src, wchar_t *out, size_t cap) {
    if (!src || wcslen(src) < 4 || wcslen(src) >= TRACE_MAX_PATH || cap > TRACE_MAX_PATH) return 0;
    const wchar_t *s = src;
    while (*s == L' ' || *s == L'\t') s++;
    if (*s == L'"') {
        const wchar_t *e = wcschr(s + 1, L'"');
        if (!e || (size_t)(e - (s + 1)) >= cap) return 0;
        wcsncpy_s(out, cap, s + 1, (size_t)(e - (s + 1)));
    } else {
        wcscpy_s(out, cap, s);
        /* Boundary scan: skip folder segments like Foo.exe.dir. */
        const wchar_t *scan = out;
        for (;;) {
            const wchar_t *ext = StrStrIW(scan, L".exe");
            if (!ext) break;
            if (ext[4] == 0 || ext[4] == L' ' || ext[4] == L'\t') { out[ext + 4 - out] = 0; break; }
            scan = ext + 4;
        }
        size_t n = wcslen(out);
        while (n && (out[n - 1] == L' ' || out[n - 1] == L'\t')) out[--n] = 0;
    }
    strip_trailing(out);
    if (!clean_syntax(out) || wcslen(out) < 5) return 0;
    return 1;
}

static void expand_str(const wchar_t *raw, wchar_t *out, size_t cap) {
    if (!raw || !cap) return;
    out[0] = 0;
    if (!wcschr(raw, L'%')) {
        wcsncpy_s(out, cap, raw, _TRUNCATE);
        return;
    }
    DWORD n = ExpandEnvironmentStringsW(raw, out, (DWORD)cap);
    if (n == 0 || n >= cap) wcsncpy_s(out, cap, raw, _TRUNCATE);
}

static int under_dir(const wchar_t *path, const wchar_t *dir) {
    if (!path || !dir) return 0;
    size_t n = wcslen(dir);
    if (n < 3) return 0;
    return !_wcsnicmp(path, dir, n) && (path[n] == L'\\' || path[n] == 0);
}

/* Strictly below dir: the root itself never qualifies. Shared shell roots
   (Start Menu, Programs, Desktop, ...) are never deletion candidates. */
static int strictly_under_dir(const wchar_t *path, const wchar_t *dir) {
    if (!path || !dir) return 0;
    size_t n = wcslen(dir);
    if (n < 3) return 0;
    return !_wcsnicmp(path, dir, n) && path[n] == L'\\' && path[n + 1];
}

static int is_ancestor_dir(const wchar_t *parent, const wchar_t *child) {
    if (!parent || !child) return 0;
    size_t n = wcslen(parent);
    if (n < 3 || n >= wcslen(child)) return 0;
    return !_wcsnicmp(parent, child, n) && child[n] == L'\\';
}

static int plain_attr(const wchar_t *path, int dir) {
    DWORD a = GetFileAttributesW(path);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    if (!!(a & FILE_ATTRIBUTE_DIRECTORY) != !!dir) return 0;
    return !(a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE));
}

static int verified_path(const wchar_t *path, int dir, wchar_t *out, size_t cap) {
    if (!path || wcslen(path) < 4 || wcslen(path) >= cap) return 0;
    if (!plain_attr(path, dir)) return 0;
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    wchar_t final[TRACE_MAX_PATH + 8];
    DWORD n = GetFinalPathNameByHandleW(h, final, TRACE_MAX_PATH + 8, FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= TRACE_MAX_PATH + 8) return 0;
    if (!wcsncmp(final, L"\\\\?\\", 4)) memmove(final, final + 4, (n - 3) * sizeof(wchar_t));
    if (_wcsicmp(final, path) || !plain_attr(final, dir)) return 0;
    if (wcslen(final) >= cap) return 0;
    wcscpy_s(out, cap, final);
    return 1;
}

static int path_has_dotdot(const wchar_t *p) {
    if (!p || !drive_abs(p)) return 1;
    for (const wchar_t *q = p + 3; *q; ) {
        const wchar_t *e = wcschr(q, L'\\');
        size_t len = e ? (size_t)(e - q) : wcslen(q);
        if ((len == 1 && q[0] == L'.') || (len == 2 && q[0] == L'.' && q[1] == L'.')) return 1;
        if (!e) break;
        q = e + 1;
    }
    return 0;
}

/* Dynamic protected roots; never hardcodes drive letters or usernames. */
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
    static const wchar_t *const blocked_exact[][4] = {
        R(L"Program Files"), R(L"Program Files (x86)"), R(L"ProgramData"),
        R(L"Users"), R(L"Users", L"Public"), R(L"Users", L"Default"),
        R(L"Users", L"All Users"), R(L"Windows")
    };
    static const wchar_t *const user_tree[][4] = {
        R(L"Desktop"), R(L"Documents"), R(L"Pictures"), R(L"Videos"),
        R(L"Music"), R(L"Downloads"), R(L".config"), R(L"scoop"),
        R(L".local", L"share"), R(L"AppData", L"Roaming", L"Microsoft"),
        R(L"AppData", L"Local", L"Microsoft"), R(L"AppData", L"Local", L"Packages"),
        R(L"Microsoft", L"Internet Explorer"), R(L"Microsoft", L"Windows")
    };
    if (!p || !drive_abs(p)) return 1;
    const wchar_t *s = p + 3;
    int comps[8];
    int n = 0;
    while (*s && n < 8) {
        const wchar_t *e = wcschr(s, L'\\');
        size_t len = e ? (size_t)(e - s) : wcslen(s);
        comps[n++] = (int)len;
        if (!e) break;
        s = e + 1;
    }
    int offs[8];
    offs[0] = 3;
    for (int i = 1; i < n; i++) offs[i] = offs[i - 1] + comps[i - 1] + 1;
    #define CEQ(idx, lit) (n > (idx) && comps[idx] == (int)wcslen(lit) && \
                           !_wcsnicmp(p + offs[idx], lit, comps[idx]))
    for (size_t i = 0; i < sizeof blocked_tree / sizeof *blocked_tree; i++) {
        int r = 0;
        while (blocked_tree[i][r]) {
            if (!CEQ(r, blocked_tree[i][r])) break;
            r++;
        }
        if (blocked_tree[i][r] == NULL) return 1;
    }
    for (size_t i = 0; i < sizeof blocked_exact / sizeof *blocked_exact; i++) {
        int r = 0;
        while (blocked_exact[i][r]) {
            if (!CEQ(r, blocked_exact[i][r])) break;
            r++;
        }
        if (n == r && blocked_exact[i][r] == NULL) return 1;
    }
    if (n == 0) return 1; /* drive root (C:\): a shared root, never a candidate */
    if (n == 2 && CEQ(0, L"Users")) return 1;
    if (n == 3 && CEQ(0, L"Users") && CEQ(2, L"AppData")) return 1;
    if (n >= 3 && CEQ(0, L"Users")) {
        for (size_t i = 0; i < sizeof user_tree / sizeof *user_tree; i++) {
            int r = 0;
            while (user_tree[i][r]) {
                if (!CEQ(2 + r, user_tree[i][r])) break;
                r++;
            }
            if (user_tree[i][r] == NULL) return 1;
        }
    }
    #undef CEQ
    /* Also refuse the canonical OS roots returned by the shell. Shared
       roots are exact-only here: app-specific subfolders below them stay
       claimable, the roots themselves never are. */
    static const int csidl[] = { CSIDL_WINDOWS, CSIDL_SYSTEM, CSIDL_PROGRAM_FILES,
                                 CSIDL_PROGRAM_FILESX86, CSIDL_COMMON_APPDATA,
                                 CSIDL_LOCAL_APPDATA, CSIDL_APPDATA, CSIDL_COMMON_PROGRAMS,
                                 CSIDL_PROGRAMS, CSIDL_STARTMENU, CSIDL_DESKTOPDIRECTORY,
                                 CSIDL_COMMON_DESKTOPDIRECTORY, CSIDL_PROFILE };
    wchar_t root[TRACE_MAX_PATH];
    for (size_t i = 0; i < sizeof csidl / sizeof *csidl; i++) {
        if (SUCCEEDED(SHGetFolderPathW(NULL, csidl[i], NULL, 0, root)) &&
            !_wcsicmp(p, root)) return 1;
    }
    /* %LOCALAPPDATA%\Programs is the shared per-user install parent. */
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, root)) &&
        wcslen(root) + 10 < TRACE_MAX_PATH) {
        wchar_t programs[TRACE_MAX_PATH];
        swprintf(programs, TRACE_MAX_PATH, L"%ls\\Programs", root);
        if (!_wcsicmp(p, programs)) return 1;
    }
    return 0;
}

static void tb_add(TextBuf *tb, const wchar_t *s) {
    if (!tb->buf || !tb->cap) return;
    while (*s && tb->len + 1 < tb->cap) tb->buf[tb->len++] = *s++;
    tb->buf[tb->len] = 0;
}

static void tb_num(TextBuf *tb, int n) {
    wchar_t tmp[32];
    swprintf(tmp, 32, L"%d", n);
    tb_add(tb, tmp);
}

static void sanitize_detail(wchar_t *s, size_t cap) {
    for (wchar_t *p = s; *p && (size_t)(p - s) < cap; p++)
        if (*p == L'\t' || *p == L'\n' || *p == L'\r') *p = L' ';
}

/* ---------- item list ---------- */

static void add_item(TraceList *list, int kind, int conf,
                     const wchar_t *path, const wchar_t *detail) {
    if (!path || !*path) return;
    for (int i = 0; i < list->count; i++) {
        if (list->items[i].kind == kind && !_wcsicmp(list->items[i].path, path)) {
            if (conf > list->items[i].conf) list->items[i].conf = conf;
            return;
        }
    }
    if (list->count >= TRACE_MAX_ITEMS) { list->dropped++; return; }
    TraceItem *it = &list->items[list->count++];
    memset(it, 0, sizeof *it);
    it->kind = kind;
    it->conf = conf;
    it->seq = list->count;
    wcsncpy_s(it->path, TRACE_MAX_PATH, path, _TRUNCATE);
    if (detail) wcsncpy_s(it->detail, TRACE_MAX_DETAIL, detail, _TRUNCATE);
    sanitize_detail(it->detail, TRACE_MAX_DETAIL);
}

static int cmp_item(const void *a, const void *b) {
    const TraceItem *x = (const TraceItem *)a, *y = (const TraceItem *)b;
    if (x->kind != y->kind) return x->kind < y->kind ? -1 : 1;
    int c = _wcsicmp(x->path, y->path);
    if (c) return c;
    return x->seq < y->seq ? -1 : (x->seq > y->seq ? 1 : 0);
}

static int co_init(void) {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (hr == RPC_E_CHANGED_MODE) return 0;
    return SUCCEEDED(hr) ? 1 : -1;
}

/* ---------- shortcuts ---------- */

static int shortcut_info(const wchar_t *lnk, wchar_t *target, size_t tcap,
                         wchar_t *wd, size_t wcap) {
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    WIN32_FIND_DATAW wfd;
    target[0] = 0;
    wd[0] = 0;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IShellLinkW, (void **)&sl);
    if (SUCCEEDED(hr)) hr = IShellLinkW_QueryInterface(sl, &IID_IPersistFile,
                                                       (void **)&pf);
    if (SUCCEEDED(hr)) hr = IPersistFile_Load(pf, lnk, STGM_READ);
    wchar_t raw[TRACE_MAX_PATH], dir[TRACE_MAX_PATH], exp[TRACE_MAX_PATH];
    if (SUCCEEDED(hr)) hr = IShellLinkW_GetPath(sl, raw, TRACE_MAX_PATH, &wfd, SLGP_RAWPATH);
    if (SUCCEEDED(hr)) {
        expand_str(raw, exp, TRACE_MAX_PATH);
        if (!clean_target(exp, target, tcap)) target[0] = 0;
        if (SUCCEEDED(IShellLinkW_GetWorkingDirectory(sl, dir, TRACE_MAX_PATH))) {
            expand_str(dir, exp, TRACE_MAX_PATH);
            if (clean_target(exp, wd, wcap)) strip_trailing(wd);
        }
    }
    if (pf) IPersistFile_Release(pf);
    if (sl) IShellLinkW_Release(sl);
    return SUCCEEDED(hr);
}

static int contains_ci(const wchar_t *hay, const wchar_t *needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t n = wcslen(needle);
    for (const wchar_t *p = hay; *p; p++)
        if (!_wcsnicmp(p, needle, n)) return 1;
    return 0;
}

/* Cheap filename prefilter before verified_path + COM shortcut_info
   (mirrors scan.blood token matching): the stem must contain the app name,
   any name token of length >= 4, or the install-dir leaf. Renamed
   shortcuts whose filename shares no such token are skipped without the
   COM load (documented tradeoff in docs/PERFORMANCE.md). */
static int lnk_stem_prefilter(const wchar_t *filename, const wchar_t *name,
                              const wchar_t *install_dir) {
    if (contains_ci(filename, name)) return 1;
    wchar_t tok[128];
    size_t tl = 0;
    for (const wchar_t *p = name;; p++) {
        wchar_t c = *p;
        int alnum = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                    (c >= L'0' && c <= L'9');
        if (alnum && tl + 1 < sizeof tok / sizeof tok[0]) tok[tl++] = c;
        else if (tl >= 4) { tok[tl] = 0; if (contains_ci(filename, tok)) return 1; tl = 0; }
        else tl = 0;
        if (!c) break;
    }
    const wchar_t *leaf = install_dir ? wcsrchr(install_dir, L'\\') : NULL;
    if (leaf && leaf[1] && wcslen(leaf + 1) >= 3 && contains_ci(filename, leaf + 1)) return 1;
    return 0;
}

static int vendor_guard_ok(const wchar_t *path);

/* Generic/shared folder leaves that no single app owns: a shortcut parent
   with one of these names is a shared root or suite folder, never a
   vendor folder candidate, whatever the app is called. */
static int generic_leaf_name(const wchar_t *leaf) {
    static const wchar_t *const bad[] = {
        L"Programs", L"Microsoft", L"Windows", L"Common Files", L"Temp",
        L"Cache", L"Software", L"Data", L"AppData", L"Local", L"Roaming",
        L"Desktop", L"Downloads", L"Documents", L"Pictures", L"Videos",
        L"Music", L"Start Menu", L"Startup", L"Users", L"Public", L"Default"
    };
    if (!leaf) return 1;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        if (!_wcsicmp(leaf, bad[i])) return 1;
    return 0;
}

/* App-specific vendor-folder leaf: the folder name token-matches the app
   name (full name or any >=4-char token) or the install-dir leaf. */
static int vendor_leaf_ok(const wchar_t *final, const wchar_t *name,
                          const wchar_t *install_dir) {
    const wchar_t *leaf = final ? wcsrchr(final, L'\\') : NULL;
    if (!leaf || !leaf[1]) return 0;
    leaf++;
    if (wcslen(leaf) < 3 || generic_leaf_name(leaf)) return 0;
    if (contains_ci(leaf, name)) return 1;
    if (lnk_stem_prefilter(leaf, name, install_dir)) return 1;
    return 0;
}

/* Sibling shortcuts inside a qualified vendor folder: direct .lnk children
   whose filename missed the stem prefilter (e.g. "Console RAR manual.lnk"
   for WinRAR) still surface as their own rows when their target or working
   directory lies under the install dir — the same evidence rule as the
   primary emit. Subdirectories are skipped, never recursed here (nested
   shortcuts stay primary-recursion territory and remain unemitted as
   siblings, so the folder clean fails safe on them). */
static void emit_vendor_siblings(TraceList *list, const wchar_t *dir,
                                 const wchar_t *final_dir, const wchar_t *install_dir,
                                 int *budget, int shared) {
    wchar_t pattern[TRACE_MAX_PATH];
    if (wcslen(dir) + 3 >= TRACE_MAX_PATH) return;
    swprintf(pattern, TRACE_MAX_PATH, L"%ls\\*", dir);
    WIN32_FIND_DATAW find;
    HANDLE h = FindFirstFileW(pattern, &find);
    if (h == INVALID_HANDLE_VALUE) return;
    for (;;) {
        if (!wcscmp(find.cFileName, L".") || !wcscmp(find.cFileName, L"..")) {
            if (!FindNextFileW(h, &find)) break;
            continue;
        }
        if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!FindNextFileW(h, &find)) break;
            continue;
        }
        if (!(find.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT |
                                       FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_OFFLINE)) &&
            *budget > 0) {
            size_t fnn = wcslen(find.cFileName);
            wchar_t child[TRACE_MAX_PATH], cfinal[TRACE_MAX_PATH];
            if (fnn > 4 && !_wcsicmp(find.cFileName + fnn - 4, L".lnk") &&
                wcslen(dir) + fnn + 2 < TRACE_MAX_PATH) {
                swprintf(child, TRACE_MAX_PATH, L"%ls\\%ls", dir, find.cFileName);
                if (verified_path(child, FALSE, cfinal, TRACE_MAX_PATH) &&
                    strictly_under_dir(cfinal, final_dir)) {
                    wchar_t target[TRACE_MAX_PATH], wd[TRACE_MAX_PATH], detail[2 * TRACE_MAX_PATH];
                    if (shortcut_info(cfinal, target, TRACE_MAX_PATH, wd, TRACE_MAX_PATH) &&
                        ((target[0] && under_dir(target, install_dir)) ||
                         (wd[0] && under_dir(wd, install_dir)))) {
                        swprintf(detail, TRACE_MAX_DETAIL, L"target=%ls;wd=%ls;conf=%ls",
                                 target[0] ? target : L"-", wd[0] ? wd : L"-",
                                 shared ? L"target-shared" : L"target");
                        add_item(list, TRACE_SHORTCUT, shared ? 1 : 2, cfinal, detail);
                    }
                }
            }
            if (--*budget <= 0) break;
        }
        if (!FindNextFileW(h, &find)) break;
    }
    FindClose(h);
}

static void scan_lnk_dir(TraceList *list, const wchar_t *dir, int depth,
                         const wchar_t *name, const wchar_t *install_dir, int *budget, int shared) {
    if (depth > TRACE_MAX_DEPTH || *budget <= 0 || !plain_attr(dir, 1)) return;
    wchar_t pattern[TRACE_MAX_PATH];
    if (wcslen(dir) + 3 >= TRACE_MAX_PATH) return;
    swprintf(pattern, TRACE_MAX_PATH, L"%ls\\*", dir);
    WIN32_FIND_DATAW find;
    HANDLE h = FindFirstFileW(pattern, &find);
    if (h == INVALID_HANDLE_VALUE) return;
    for (;;) {
        if (!wcscmp(find.cFileName, L".") || !wcscmp(find.cFileName, L"..") ||
            (find.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT |
                                      FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_OFFLINE))) {
            if (!FindNextFileW(h, &find)) break;
            continue;
        }
        wchar_t child[TRACE_MAX_PATH], final[TRACE_MAX_PATH];
        if (wcslen(dir) + wcslen(find.cFileName) + 2 >= TRACE_MAX_PATH) break;
        swprintf(child, TRACE_MAX_PATH, L"%ls\\%ls", dir, find.cFileName);
        if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan_lnk_dir(list, child, depth + 1, name, install_dir, budget, shared);
        } else {
            size_t n = wcslen(child);
            // Prefilter before verified_path + the per-file ShellLink COM
            // load: only filename-token matches can ever score (see
            // lnk_stem_prefilter), so other shortcuts skip both entirely.
            int stem_match = 0;
            if (n > 4) {
                size_t fnn = wcslen(find.cFileName);
                if (fnn > 4 && !_wcsicmp(find.cFileName + fnn - 4, L".lnk") &&
                    wcslen(find.cFileName) - 4 == wcslen(name) &&
                    !_wcsnicmp(find.cFileName, name, wcslen(name))) stem_match = 1;
            }
            if (n > 4 && !_wcsicmp(child + n - 4, L".lnk") &&
                (stem_match || lnk_stem_prefilter(find.cFileName, name, install_dir)) &&
                verified_path(child, FALSE, final, TRACE_MAX_PATH)) {
                wchar_t target[TRACE_MAX_PATH], wd[TRACE_MAX_PATH], detail[2 * TRACE_MAX_PATH];
                if (shortcut_info(final, target, TRACE_MAX_PATH, wd, TRACE_MAX_PATH)) {
                    int conf = 0;
                    const wchar_t *how = L"stem";
                    if ((target[0] && under_dir(target, install_dir)) ||
                        (wd[0] && under_dir(wd, install_dir))) {
                        /* Shared install root: another app owns this folder
                           too, so a target under it is only likely (conf 1),
                           never owned (conf 2). */
                        conf = shared ? 1 : 2;
                        how = shared ? L"target-shared" : L"target";
                    } else {
                        wchar_t stem[TRACE_MAX_PATH];
                        wcscpy_s(stem, TRACE_MAX_PATH, find.cFileName);
                        stem[wcslen(find.cFileName) - 4] = 0;
                        if (!_wcsicmp(stem, name)) {
                            DWORD ta = target[0] ? GetFileAttributesW(target) : INVALID_FILE_ATTRIBUTES;
                            conf = (ta != INVALID_FILE_ATTRIBUTES && !(ta & FILE_ATTRIBUTE_DIRECTORY)) ? 2 : 1;
                        }
                    }
                    if (conf) {
                        swprintf(detail, TRACE_MAX_DETAIL, L"target=%ls;wd=%ls;conf=%ls",
                                 target[0] ? target : L"-", wd[0] ? wd : L"-", how);
                        add_item(list, TRACE_SHORTCUT, conf, final, detail);
                        /* Shared roots (Programs itself, Desktop itself,
                           suite folders) are presenting-state defects, not
                           candidates: emit only a strictly-below-root,
                           app-specific leaf folder. */
                        if (depth >= 1 && verified_path(dir, TRUE, final, TRACE_MAX_PATH) &&
                            vendor_guard_ok(final) &&
                            vendor_leaf_ok(final, name, install_dir)) {
                            add_item(list, TRACE_FOLDER, 1, final, L"vendor-folder");
                            emit_vendor_siblings(list, dir, final, install_dir, budget, shared);
                        }
                    }
                }
            }
            if (--*budget <= 0) break;
        }
        if (!FindNextFileW(h, &find)) break;
    }
    FindClose(h);
}

static void scan_shortcuts(TraceList *list, const wchar_t *name,
                           const wchar_t *install_dir, int shared) {
    int folders[] = { CSIDL_STARTMENU, CSIDL_PROGRAMS, CSIDL_COMMON_STARTMENU,
                      CSIDL_COMMON_PROGRAMS, CSIDL_DESKTOPDIRECTORY,
                      CSIDL_COMMON_DESKTOPDIRECTORY };
    int budget = TRACE_MAX_SCAN;
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) {
        wchar_t root[TRACE_MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(NULL, folders[i], NULL, 0, root)))
            scan_lnk_dir(list, root, 0, name, install_dir, &budget, shared);
    }
    /* Quick Launch (both classic locations) */
    wchar_t root[TRACE_MAX_PATH], ql[TRACE_MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, root))) {
        swprintf(ql, TRACE_MAX_PATH, L"%ls\\Microsoft\\Internet Explorer\\Quick Launch", root);
        scan_lnk_dir(list, ql, 0, name, install_dir, &budget, shared);
        swprintf(ql, TRACE_MAX_PATH, L"%ls\\Microsoft\\Windows\\Start Menu\\Programs\\Quick Launch", root);
        scan_lnk_dir(list, ql, 0, name, install_dir, &budget, shared);
    }
}

/* ---------- registry ---------- */

static int reg_sz(HKEY key, const wchar_t *value, wchar_t *out, size_t cap) {
    out[0] = 0;
    if (!key) return 0;
    wchar_t raw[TRACE_MAX_PATH], exp[TRACE_MAX_PATH];
    DWORD cb = sizeof raw, type = 0;
    LONG rc = RegGetValueW(key, NULL, value,
                           RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                           &type, raw, &cb);
    if (rc || cb < sizeof(wchar_t)) return 0;
    raw[(cb / sizeof(wchar_t)) - 1] = 0;
    if (type == REG_EXPAND_SZ) expand_str(raw, exp, cap);
    else wcsncpy_s(out, cap, raw, _TRUNCATE);
    return 1;
}

static int reg_dword(HKEY key, const wchar_t *value, DWORD *out) {
    DWORD cb = sizeof *out, type = 0;
    if (!key || RegGetValueW(key, NULL, value, RRF_RT_REG_DWORD, &type, out, &cb)) return 0;
    return type == REG_DWORD;
}

static int value_path_under(const wchar_t *raw, const wchar_t *install_dir,
                            const wchar_t *src, wchar_t *out, size_t cap) {
    wchar_t exp[TRACE_MAX_PATH], clean[TRACE_MAX_PATH];
    expand_str(raw, exp, TRACE_MAX_PATH);
    if (!clean_target(exp, clean, cap)) return 0;
    if (src && !_wcsicmp(clean, src)) return 0;
    if (!under_dir(clean, install_dir)) return 0;
    wcscpy_s(out, cap, clean);
    return 1;
}

static int key_values_under(HKEY key, const wchar_t *install_dir, wchar_t *out, size_t cap,
                            int depth) {
    if (!key || depth > 2) return 0;
    wchar_t name[256], raw[TRACE_MAX_PATH], clean[TRACE_MAX_PATH];
    for (DWORD i = 0; i < TRACE_MAX_VALUES; i++) {
        DWORD nlen = 256, cb = sizeof raw, type = 0;
        if (RegEnumValueW(key, i, name, &nlen, NULL, &type, (BYTE *)raw, &cb)) break;
        if (type != REG_SZ && type != REG_EXPAND_SZ) continue;
        raw[(cb / sizeof(wchar_t)) < TRACE_MAX_PATH ? (cb / sizeof(wchar_t)) - 1 : TRACE_MAX_PATH - 1] = 0;
        if (value_path_under(raw, install_dir, NULL, clean, cap)) {
            wcscpy_s(out, cap, clean);
            return 1;
        }
    }
    wchar_t sub[256];
    for (DWORD i = 0; i < 64; i++) {
        DWORD nlen = 256;
        if (RegEnumKeyExW(key, i, sub, &nlen, NULL, NULL, NULL, NULL)) break;
        HKEY child;
        if (!RegOpenKeyExW(key, sub, 0, KEY_READ | KEY_WOW64_64KEY, &child)) {
            int hit = key_values_under(child, install_dir, out, cap, depth + 1);
            RegCloseKey(child);
            if (hit) return 1;
        }
    }
    return 0;
}

/* Install-dir stem (last path component) usable as a folder/key probe name:
   distinctive enough that coincidental matches are unlikely. */
static int stem_ok(const wchar_t *stem) {
    static const wchar_t *const bad[] = {
        L"Programs", L"Microsoft", L"Windows", L"Common Files", L"Temp",
        L"Cache", L"Software", L"Data", L"AppData", L"Local", L"Roaming"
    };
    if (!stem || wcslen(stem) < 4) return 0;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        if (!_wcsicmp(stem, bad[i])) return 0;
    return 1;
}

static void add_exact_key(TraceList *list, HKEY hive, const wchar_t *label,
                          const wchar_t *subkey, const wchar_t *name,
                          const wchar_t *install_dir, int conf, int shared) {
    wchar_t full[TRACE_MAX_PATH], ev[TRACE_MAX_PATH], detail[TRACE_MAX_PATH];
    swprintf(full, TRACE_MAX_PATH, L"%ls\\%ls", label, subkey);
    HKEY key;
    if (RegOpenKeyExW(hive, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key)) return;
    int hit = key_values_under(key, install_dir, ev, TRACE_MAX_PATH, 0);
    RegCloseKey(key);
    if (hit) {
        swprintf(detail, TRACE_MAX_PATH, L"exact=%ls;evidence=%ls", name, ev);
        /* Values pointing under a shared install root: likely, not owned. */
        add_item(list, TRACE_REGISTRY, shared ? 1 : 2, full, detail);
    } else if (conf) {
        swprintf(detail, TRACE_MAX_PATH, L"exact=%ls", name);
        add_item(list, TRACE_REGISTRY, conf, full, detail);
    }
}

static void scan_uninstall(TraceList *list, HKEY hive, const wchar_t *label,
                           const wchar_t *subkey, const wchar_t *name,
                           const wchar_t *install_dir, const wchar_t *src, int shared) {
    HKEY root;
    if (RegOpenKeyExW(hive, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &root)) return;
    static const wchar_t *const path_values[] = {
        L"InstallLocation", L"DisplayIcon", L"UninstallString",
        L"InstallDir", L"Inno Setup: App Path", L"UninstallDisplayIcon"
    };
    for (DWORD i = 0; i < 4096; i++) {
        wchar_t leaf[256], full[TRACE_MAX_PATH];
        DWORD len = 256;
        if (RegEnumKeyExW(root, i, leaf, &len, NULL, NULL, NULL, NULL)) break;
        HKEY key;
        if (RegOpenKeyExW(root, leaf, 0, KEY_READ | KEY_WOW64_64KEY, &key)) continue;
        DWORD flag = 0;
        int blocked = (reg_dword(key, L"SystemComponent", &flag) && flag) ||
                      (reg_dword(key, L"NoRemove", &flag) && flag);
        wchar_t disp[512], raw[TRACE_MAX_PATH], ev[TRACE_MAX_PATH], srcval[64];
        int disp_ok = reg_sz(key, L"DisplayName", disp, 512) && !_wcsicmp(disp, name);
        int hit = 0;
        if (!blocked) {
            for (size_t v = 0; v < sizeof path_values / sizeof *path_values; v++) {
                if (reg_sz(key, path_values[v], raw, TRACE_MAX_PATH) &&
                    value_path_under(raw, install_dir, src, ev, TRACE_MAX_PATH)) {
                    wcscpy_s(srcval, 64, path_values[v]);
                    hit = 1;
                    break;
                }
            }
        }
        RegCloseKey(key);
        if (hit || (!blocked && disp_ok)) {
            wchar_t detail[TRACE_MAX_PATH];
            swprintf(full, TRACE_MAX_PATH, L"%ls\\%ls\\%ls", label, subkey, leaf);
            if (hit) swprintf(detail, TRACE_MAX_PATH, L"from=%ls;evidence=%ls", srcval, ev);
            else swprintf(detail, TRACE_MAX_PATH, L"display=%ls", name);
            add_item(list, TRACE_REGISTRY, hit ? (shared ? 1 : 2) : 1, full, detail);
        }
    }
    RegCloseKey(root);
}

static void scan_run_values(TraceList *list, HKEY hive, const wchar_t *label,
                            const wchar_t *subkey, const wchar_t *install_dir) {
    HKEY key;
    if (RegOpenKeyExW(hive, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key)) return;
    wchar_t full[TRACE_MAX_PATH], vname[256], raw[TRACE_MAX_PATH], detail[TRACE_MAX_PATH];
    swprintf(full, TRACE_MAX_PATH, L"%ls\\%ls", label, subkey);
    for (DWORD i = 0; i < TRACE_MAX_VALUES; i++) {
        DWORD nlen = 256, cb = sizeof raw, type = 0;
        if (RegEnumValueW(key, i, vname, &nlen, NULL, &type, (BYTE *)raw, &cb)) break;
        if (type != REG_SZ && type != REG_EXPAND_SZ) continue;
        raw[(cb / sizeof(wchar_t)) < TRACE_MAX_PATH ? (cb / sizeof(wchar_t)) - 1 : TRACE_MAX_PATH - 1] = 0;
        wchar_t exp[TRACE_MAX_PATH];
        expand_str(raw, exp, TRACE_MAX_PATH);
        if (StrStrIW(exp, install_dir)) {
            for (wchar_t *q = exp; *q; q++) if (*q == L';') *q = L' ';
            swprintf(detail, TRACE_MAX_PATH, L"value=%ls;data=%ls", vname, exp);
            add_item(list, TRACE_REGISTRY, 2, full, detail);
        }
    }
    RegCloseKey(key);
}

static void scan_apppaths(TraceList *list, HKEY hive, const wchar_t *label,
                          const wchar_t *prefix, const wchar_t *name,
                          const wchar_t *install_dir) {
    HKEY root;
    if (RegOpenKeyExW(hive, prefix, 0, KEY_READ | KEY_WOW64_64KEY, &root)) return;
    for (DWORD i = 0; i < 512; i++) {
        wchar_t leaf[256], full[TRACE_MAX_PATH];
        DWORD len = 256;
        if (RegEnumKeyExW(root, i, leaf, &len, NULL, NULL, NULL, NULL)) break;
        size_t nl = wcslen(leaf);
        if (nl < 5 || _wcsicmp(leaf + nl - 4, L".exe")) continue;
        HKEY key;
        if (RegOpenKeyExW(root, leaf, 0, KEY_READ | KEY_WOW64_64KEY, &key)) continue;
        wchar_t def[TRACE_MAX_PATH], pathval[TRACE_MAX_PATH], ev[TRACE_MAX_PATH], detail[TRACE_MAX_PATH];
        int hit = (reg_sz(key, NULL, def, TRACE_MAX_PATH) &&
                   value_path_under(def, install_dir, NULL, ev, TRACE_MAX_PATH)) ||
                  (reg_sz(key, L"Path", pathval, TRACE_MAX_PATH) &&
                   value_path_under(pathval, install_dir, NULL, ev, TRACE_MAX_PATH));
        wchar_t stem[256];
        wcsncpy_s(stem, 256, leaf, nl - 4);
        int stem_ok = !_wcsicmp(stem, name);
        RegCloseKey(key);
        if (!hit && !stem_ok) continue;
        swprintf(full, TRACE_MAX_PATH, L"%ls\\%ls\\%ls", label, prefix, leaf);
        swprintf(detail, TRACE_MAX_PATH, L"target=%ls;stem=%ls", hit ? ev : L"-", stem);
        add_item(list, TRACE_APPPATH, hit ? 2 : 1, full, detail);
    }
    RegCloseKey(root);
}

static void add_stem_key(TraceList *list, HKEY hive, const wchar_t *label,
                         const wchar_t *subkey, const wchar_t *stem,
                         const wchar_t *install_dir, int shared);

static void scan_registry(TraceList *list, const wchar_t *name,
                          const wchar_t *publisher, const wchar_t *install_dir,
                          const wchar_t *src, int shared) {
    static const HKEY hives[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    static const wchar_t *const labels[] = { L"HKCU", L"HKLM" };
    static const wchar_t *const uninst[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
    };
    static const wchar_t *const runkeys[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Run",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
    };
    static const wchar_t *const apppaths[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\App Paths"
    };
    wchar_t sub[TRACE_MAX_PATH];
    for (size_t h = 0; h < 2; h++) {
        int pub_ok = publisher && *publisher && !wcspbrk(publisher, L"\\/:*?\"<>|\r\n\t") &&
                     wcslen(name) + wcslen(publisher) + 24 < TRACE_MAX_PATH;
        /* Exact-name roots under HKCU/HKLM SOFTWARE (and WOW6432Node). */
        const wchar_t *bases[3] = { L"SOFTWARE", L"SOFTWARE\\WOW6432Node", L"SOFTWARE\\Classes" };
        for (size_t b = 0; b < 3; b++) {
            swprintf(sub, TRACE_MAX_PATH, L"%ls\\%ls", bases[b], name);
            add_exact_key(list, hives[h], labels[h], sub, name, install_dir, 2, shared);
            if (pub_ok && b < 2) {
                swprintf(sub, TRACE_MAX_PATH, L"%ls\\%ls\\%ls", bases[b], publisher, name);
                add_exact_key(list, hives[h], labels[h], sub, name, install_dir, 1, shared);
            }
        }
        {
            const wchar_t *sla = wcsrchr(install_dir, L'\\');
            if (sla && sla[1] && _wcsicmp(sla + 1, name) && stem_ok(sla + 1)) {
                wchar_t stem[TRACE_MAX_PATH];
                wcscpy_s(stem, TRACE_MAX_PATH, sla + 1);
                for (size_t b = 0; b < 2; b++) {
                    swprintf(sub, TRACE_MAX_PATH, L"%ls\\%ls", bases[b], stem);
                    add_stem_key(list, hives[h], labels[h], sub, stem, install_dir, shared);
                }
            }
        }
        for (size_t u = 0; u < 2; u++)
            scan_uninstall(list, hives[h], labels[h], uninst[u], name, install_dir, src, shared);
        for (size_t r = 0; r < 4; r++)
            scan_run_values(list, hives[h], labels[h], runkeys[r], install_dir);
        for (size_t a = 0; a < 2; a++)
            scan_apppaths(list, hives[h], labels[h], apppaths[a], name, install_dir);
    }
}

/* Stem key: only reported when a value under the key points at the install
   dir, so a same-named third-party key is not swept up on name alone. */
static void add_stem_key(TraceList *list, HKEY hive, const wchar_t *label,
                         const wchar_t *subkey, const wchar_t *stem,
                         const wchar_t *install_dir, int shared) {
    wchar_t full[TRACE_MAX_PATH], ev[TRACE_MAX_PATH], detail[TRACE_MAX_PATH];
    swprintf(full, TRACE_MAX_PATH, L"%ls\\%ls", label, subkey);
    HKEY key;
    if (RegOpenKeyExW(hive, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key)) return;
    int hit = key_values_under(key, install_dir, ev, TRACE_MAX_PATH, 0);
    RegCloseKey(key);
    if (hit) {
        swprintf(detail, TRACE_MAX_PATH, L"stem=%ls;evidence=%ls", stem, ev);
        add_item(list, TRACE_REGISTRY, shared ? 1 : 2, full, detail);
    }
}

/* ---------- services ---------- */

static int critical_service(const wchar_t *name) {
    static const wchar_t *const crit[] = {
        L"svchost", L"lsass", L"csrss", L"wininit", L"services", L"smss",
        L"System", L"Registry", L"DcomLaunch", L"RpcSs", L"PlugPlay",
        L"Power", L"WinDefend", L"MpDefenderCoreService", L"SecurityHealthService",
        L"EventLog", L"Winmgmt", L"Schedule", L"TrustedInstaller", L"Clause"
    };
    for (size_t i = 0; i < sizeof crit / sizeof *crit; i++)
        if (!_wcsicmp(name, crit[i])) return 1;
    return 0;
}

static void scan_services(TraceList *list, const wchar_t *name,
                          const wchar_t *install_dir, int shared) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL,
                                   SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) return;
    DWORD needed = 0, count = 0, resume = 0;
    EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32 | SERVICE_DRIVER,
                          SERVICE_STATE_ALL, NULL, 0, &needed, &count, &resume, NULL);
    if (needed == 0 || needed > 16 * 1024 * 1024) { CloseServiceHandle(scm); return; }
    BYTE *buf = malloc(needed + 8192);
    if (!buf) { CloseServiceHandle(scm); return; }
    DWORD bytes = needed + 8192;
    for (;;) {
        DWORD got = 0;
        if (!EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32 | SERVICE_DRIVER,
                                   SERVICE_STATE_ALL, buf, bytes, &needed, &got, &resume, NULL)) {
            if (GetLastError() == ERROR_MORE_DATA && needed > bytes) {
                BYTE *nb = realloc(buf, needed + 8192);
                if (!nb) break;
                buf = nb;
                bytes = needed + 8192;
                continue;
            }
            break;
        }
        ENUM_SERVICE_STATUS_PROCESSW *svcs = (ENUM_SERVICE_STATUS_PROCESSW *)buf;
        for (DWORD i = 0; i < got; i++) {
            const wchar_t *sname = svcs[i].lpServiceName;
            if (critical_service(sname)) continue;
            SC_HANDLE svc = OpenServiceW(scm, sname, SERVICE_QUERY_CONFIG);
            if (!svc) continue;
            DWORD cb = 0;
            QueryServiceConfigW(svc, NULL, 0, &cb);
            BYTE *cfgmem = cb ? malloc(cb) : NULL;
            QUERY_SERVICE_CONFIGW *cfg = (QUERY_SERVICE_CONFIGW *)cfgmem;
            int ok = cfg && QueryServiceConfigW(svc, cfg, cb, &cb);
            CloseServiceHandle(svc);
            if (!ok) { free(cfgmem); continue; }
            wchar_t exp[TRACE_MAX_PATH], clean[TRACE_MAX_PATH], detail[TRACE_MAX_PATH];
            expand_str(cfg->lpBinaryPathName, exp, TRACE_MAX_PATH);
            int under = value_path_under(exp, install_dir, NULL, clean, TRACE_MAX_PATH);
            int exact = !_wcsicmp(sname, name);
            if (under || exact) {
                swprintf(detail, TRACE_MAX_PATH, L"binary=%ls", clean[0] ? clean : exp);
                /* Binary under a shared install root is only likely;
                   an exact service-name match stays owned. */
                add_item(list, TRACE_SERVICE, (shared && under && !exact) ? 1 : 2, sname, detail);
            }
            free(cfgmem);
        }
        if (!resume) break;
    }
    free(buf);
    CloseServiceHandle(scm);
}

/* ---------- scheduled tasks ---------- */

static VARIANT var_i4(LONG v) {
    VARIANT x;
    VariantInit(&x);
    x.vt = VT_I4;
    x.lVal = v;
    return x;
}

static int task_action_matches(IAction *action, const wchar_t *install_dir,
                               wchar_t *ev, size_t cap) {
    TASK_ACTION_TYPE type = TASK_ACTION_EXEC;
    if (FAILED(IAction_get_Type(action, &type)) || type != TASK_ACTION_EXEC) return 0;
    IExecAction *exec = NULL;
    if (FAILED(IAction_QueryInterface(action, &IID_IExecAction, (void **)&exec)) || !exec) return 0;
    int hit = 0;
    BSTR path = NULL, args = NULL;
    wchar_t clean[TRACE_MAX_PATH];
    if (SUCCEEDED(IExecAction_get_Path(exec, &path)) && path) {
        wchar_t exp[TRACE_MAX_PATH];
        expand_str(path, exp, TRACE_MAX_PATH);
        if (value_path_under(exp, install_dir, NULL, clean, TRACE_MAX_PATH)) {
            hit = 1;
            wcscpy_s(ev, cap, clean);
        } else {
            if (SUCCEEDED(IExecAction_get_Arguments(exec, &args)) && args) {
                wchar_t aexp[TRACE_MAX_PATH];
                expand_str(args, aexp, TRACE_MAX_PATH);
                if (StrStrIW(aexp, install_dir)) {
                    hit = 1;
                    wcscpy_s(ev, cap, aexp);
                }
            }
        }
    }
    if (path) SysFreeString(path);
    if (args) SysFreeString(args);
    IExecAction_Release(exec);
    return hit;
}

static void scan_task_folder(TraceList *list, ITaskFolder *folder,
                             int depth, const wchar_t *name, const wchar_t *install_dir,
                             int *examined) {
    if (depth > TRACE_MAX_DEPTH || *examined >= TRACE_MAX_TASKS) return;
    BSTR fpath = NULL;
    if (FAILED(ITaskFolder_get_Path(folder, &fpath)) || !fpath) return;
    wchar_t folder_path[280];
    if (SysStringLen(fpath) >= 280) { SysFreeString(fpath); return; }
    wcscpy_s(folder_path, 280, fpath);
    SysFreeString(fpath);
    if (!_wcsnicmp(folder_path, L"\\Microsoft", 10) &&
        (folder_path[10] == 0 || folder_path[10] == L'\\')) return;

    IRegisteredTaskCollection *tasks = NULL;
    if (SUCCEEDED(ITaskFolder_GetTasks(folder, TASK_ENUM_HIDDEN, &tasks)) && tasks) {
        LONG n = 0;
        if (SUCCEEDED(IRegisteredTaskCollection_get_Count(tasks, &n))) {
            for (LONG i = 0; i < n && *examined < TRACE_MAX_TASKS; i++) {
                VARIANT idx = var_i4(i + 1);
                IRegisteredTask *reg = NULL;
                if (SUCCEEDED(IRegisteredTaskCollection_get_Item(tasks, idx, &reg)) && reg) {
                    (*examined)++;
                    BSTR tname = NULL;
                    if (SUCCEEDED(IRegisteredTask_get_Name(reg, &tname)) && tname) {
                        wchar_t ev[TRACE_MAX_PATH], full[TRACE_MAX_PATH], detail[TRACE_MAX_PATH];
                        int exact = !_wcsicmp(tname, name);
                        int under = 0;
                        ITaskDefinition *def = NULL;
                        if (SUCCEEDED(IRegisteredTask_get_Definition(reg, &def)) && def) {
                            IActionCollection *actions = NULL;
                            if (SUCCEEDED(ITaskDefinition_get_Actions(def, &actions)) && actions) {
                                LONG ac = 0;
                                if (SUCCEEDED(IActionCollection_get_Count(actions, &ac))) {
                                    for (LONG j = 0; j < ac && !under; j++) {
                                        IAction *action = NULL;
                                        if (SUCCEEDED(IActionCollection_get_Item(actions, j + 1, &action)) && action) {
                                            under = task_action_matches(action, install_dir,
                                                                        ev, TRACE_MAX_PATH);
                                            IAction_Release(action);
                                        }
                                    }
                                }
                                IActionCollection_Release(actions);
                            }
                            ITaskDefinition_Release(def);
                        }
                        if (under || exact) {
                            size_t fl = wcslen(folder_path);
                            if (fl && folder_path[fl - 1] == L'\\')
                                swprintf(full, TRACE_MAX_PATH, L"%ls%ls", folder_path, tname);
                            else swprintf(full, TRACE_MAX_PATH, L"%ls\\%ls", folder_path, tname);
                            swprintf(detail, TRACE_MAX_PATH, L"exec=%ls", under ? ev : L"-");
                            add_item(list, TRACE_TASK, 2, full, detail);
                        }
                        SysFreeString(tname);
                    }
                    IRegisteredTask_Release(reg);
                }
                VariantClear(&idx);
            }
        }
        IRegisteredTaskCollection_Release(tasks);
    }
    if (depth >= TRACE_MAX_DEPTH || *examined >= TRACE_MAX_TASKS) return;
    ITaskFolderCollection *subs = NULL;
    if (SUCCEEDED(ITaskFolder_GetFolders(folder, TASK_ENUM_HIDDEN, &subs)) && subs) {
        LONG n = 0;
        if (SUCCEEDED(ITaskFolderCollection_get_Count(subs, &n))) {
            for (LONG i = 0; i < n && *examined < TRACE_MAX_TASKS; i++) {
                VARIANT idx = var_i4(i + 1);
                ITaskFolder *child = NULL;
                if (SUCCEEDED(ITaskFolderCollection_get_Item(subs, idx, &child)) && child) {
                    scan_task_folder(list, child, depth + 1, name, install_dir, examined);
                    ITaskFolder_Release(child);
                }
                VariantClear(&idx);
            }
        }
        ITaskFolderCollection_Release(subs);
    }
}

static void scan_tasks(TraceList *list, const wchar_t *name,
                       const wchar_t *install_dir) {
    ITaskService *svc = NULL;
    ITaskFolder *root = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_ITaskService, (void **)&svc);
    if (FAILED(hr)) return;
    VARIANT empty;
    VariantInit(&empty);
    hr = ITaskService_Connect(svc, empty, empty, empty, empty);
    if (SUCCEEDED(hr)) hr = ITaskService_GetFolder(svc, L"\\", &root);
    if (SUCCEEDED(hr) && root) {
        int examined = 0;
        scan_task_folder(list, root, 0, name, install_dir, &examined);
    }
    if (root) ITaskFolder_Release(root);
    ITaskService_Release(svc);
}

/* Normalize a raw InstallLocation for comparison: trim, strip surrounding
   quotes, expand environment variables, then clean_absolute (also resolves
   relative spellings via GetFullPathNameW). */
static int normalize_install_loc(const wchar_t *raw, wchar_t *out, size_t cap) {
    wchar_t exp[TRACE_MAX_PATH];
    expand_str(raw, exp, TRACE_MAX_PATH);
    const wchar_t *s = exp;
    while (*s == L' ' || *s == L'\t') s++;
    wchar_t trimmed[TRACE_MAX_PATH];
    if (*s == L'"') {
        const wchar_t *e = wcschr(s + 1, L'"');
        if (!e) return 0;
        size_t n = (size_t)(e - (s + 1));
        if (n == 0 || n >= TRACE_MAX_PATH) return 0;
        wcsncpy_s(trimmed, TRACE_MAX_PATH, s + 1, n);
    } else {
        wcsncpy_s(trimmed, TRACE_MAX_PATH, s, _TRUNCATE);
    }
    size_t n = wcslen(trimmed);
    while (n && (trimmed[n - 1] == L' ' || trimmed[n - 1] == L'\t')) trimmed[--n] = 0;
    return clean_absolute(trimmed, out, cap);
}

/* True when a different registered app claims the same InstallLocation:
   suite/shared roots must not be claimed at conf 2 on the trace path, where
   the force path's shared_install guard never runs. "Different" means a
   different DisplayName, or the same DisplayName with a different
   non-empty Publisher. InstallLocations are normalized (quotes, env vars,
   relative spellings) before comparison. */
static int install_shared_with_other(const wchar_t *name, const wchar_t *publisher,
                                     const wchar_t *install_dir) {
    static const HKEY hives[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    static const wchar_t *const uninst[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
    };
    for (size_t h = 0; h < 2; h++) {
        for (size_t u = 0; u < 2; u++) {
            HKEY root;
            if (RegOpenKeyExW(hives[h], uninst[u], 0, KEY_READ | KEY_WOW64_64KEY, &root)) continue;
            int found = 0;
            for (DWORD i = 0; i < 4096 && !found; i++) {
                wchar_t leaf[256], disp[512], raw[TRACE_MAX_PATH], clean[TRACE_MAX_PATH];
                DWORD len = 256;
                if (RegEnumKeyExW(root, i, leaf, &len, NULL, NULL, NULL, NULL)) break;
                HKEY key;
                if (RegOpenKeyExW(root, leaf, 0, KEY_READ | KEY_WOW64_64KEY, &key)) continue;
                int same_name = reg_sz(key, L"DisplayName", disp, 512) && !_wcsicmp(disp, name);
                int own = same_name;
                if (same_name && publisher && *publisher) {
                    wchar_t pub[512];
                    if (reg_sz(key, L"Publisher", pub, 512) && *pub &&
                        _wcsicmp(pub, publisher)) own = 0;
                }
                if (!own && reg_sz(key, L"InstallLocation", raw, TRACE_MAX_PATH) &&
                    normalize_install_loc(raw, clean, TRACE_MAX_PATH) &&
                    !_wcsicmp(clean, install_dir)) found = 1;
                RegCloseKey(key);
            }
            RegCloseKey(root);
            if (found) return 1;
        }
    }
    return 0;
}

/* ---------- folders and files ---------- */

static void scan_folders_files(TraceList *list, const wchar_t *name,
                               const wchar_t *publisher,
                               const wchar_t *install_dir, int shared) {
    /* Shared/suite roots: another registration owns this folder too, so
       neither the folder nor the files under it are this app's alone
       (shared computed once in bleep_trace_report, all surfaces). A
       generic install leaf (Programs, Cache, ...) is a shared parent,
       never one app's folder. */
    const wchar_t *ileaf = wcsrchr(install_dir, L'\\');
    int generic_install = ileaf && generic_leaf_name(ileaf + 1);
    if (!shared && !generic_install &&
        !protected_dir(install_dir) && plain_attr(install_dir, 1))
        add_item(list, TRACE_FOLDER, 2, install_dir, L"install-dir");

    int nfiles = 0;
    /* Breadth-first walk of the install dir: root plus subdirectories to
       depth 4 (TRACE_MAX_DEPTH), bounded dir count. Files are verified
       and added as found (no fixed file buffer); files past
       TRACE_MAX_FILES are counted in list->dropped_files so the report
       can surface the truncation. */
    enum { FILE_WALK_MAX_DEPTH = 4, FILE_WALK_MAX_DIRS = 256 };
    struct { wchar_t path[TRACE_MAX_PATH]; int depth; } stack[FILE_WALK_MAX_DIRS];
    int sp = 0, dirs_seen = 0;
    wcscpy_s(stack[sp].path, TRACE_MAX_PATH, install_dir);
    stack[sp].depth = 0;
    sp++;
    while (!shared && !generic_install && sp > 0 && dirs_seen < FILE_WALK_MAX_DIRS) {
        const wchar_t *dir = stack[--sp].path;
        int depth = stack[sp].depth;
        wchar_t cur[TRACE_MAX_PATH];
        wcscpy_s(cur, TRACE_MAX_PATH, dir);
        dirs_seen++;
        wchar_t pattern[TRACE_MAX_PATH];
        if (wcslen(cur) + 3 >= TRACE_MAX_PATH) continue;
        swprintf(pattern, TRACE_MAX_PATH, L"%ls\\*", cur);
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM |
                                       FILE_ATTRIBUTE_OFFLINE)) continue;
            wchar_t child[TRACE_MAX_PATH];
            if (wcslen(cur) + wcslen(fd.cFileName) + 2 >= TRACE_MAX_PATH) continue;
            swprintf(child, TRACE_MAX_PATH, L"%ls\\%ls", cur, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (depth < FILE_WALK_MAX_DEPTH && sp < FILE_WALK_MAX_DIRS) {
                    wcscpy_s(stack[sp].path, TRACE_MAX_PATH, child);
                    stack[sp].depth = depth + 1;
                    sp++;
                }
            } else if (nfiles < TRACE_MAX_FILES) {
                wchar_t final[TRACE_MAX_PATH];
                if (verified_path(child, FALSE, final, TRACE_MAX_PATH)) {
                    add_item(list, TRACE_FILE, 2, final, L"under-install-dir");
                    nfiles++;
                }
            } else {
                list->dropped_files++;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    int roots[] = { CSIDL_LOCAL_APPDATA, CSIDL_APPDATA, CSIDL_COMMON_APPDATA };
    int pub_ok = publisher && *publisher && !wcspbrk(publisher, L"\\/:*?\"<>|\r\n\t") &&
                 wcscmp(publisher, L".") && wcscmp(publisher, L"..") &&
                 publisher[wcslen(publisher) - 1] != L'.' &&
                 publisher[wcslen(publisher) - 1] != L' ' &&
                 wcslen(name) + wcslen(publisher) + 24 < TRACE_MAX_PATH;
    for (size_t i = 0; i < sizeof roots / sizeof *roots; i++) {
        wchar_t base[TRACE_MAX_PATH], path[TRACE_MAX_PATH], final[TRACE_MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, roots[i], NULL, 0, base))) continue;
        if (wcslen(base) + wcslen(name) + 2 >= TRACE_MAX_PATH) continue;
        swprintf(path, TRACE_MAX_PATH, L"%ls\\%ls", base, name);
        if (!generic_leaf_name(name) && !protected_dir(path) &&
            verified_path(path, TRUE, final, TRACE_MAX_PATH) &&
            !is_ancestor_dir(final, install_dir))
            add_item(list, TRACE_FOLDER, 2, final, L"exact-name");
        if (pub_ok && !generic_leaf_name(name) &&
            wcslen(base) + wcslen(publisher) + wcslen(name) + 3 < TRACE_MAX_PATH) {
            swprintf(path, TRACE_MAX_PATH, L"%ls\\%ls\\%ls", base, publisher, name);
            if (!protected_dir(path) && verified_path(path, TRUE, final, TRACE_MAX_PATH) &&
                !is_ancestor_dir(final, install_dir))
                add_item(list, TRACE_FOLDER, 2, final, L"publisher-nested");
        }
        if (roots[i] == CSIDL_LOCAL_APPDATA && !generic_leaf_name(name) &&
            wcslen(base) + wcslen(name) + 11 < TRACE_MAX_PATH) {
            swprintf(path, TRACE_MAX_PATH, L"%ls\\Programs\\%ls", base, name);
            if (!protected_dir(path) && verified_path(path, TRUE, final, TRACE_MAX_PATH) &&
                !is_ancestor_dir(final, install_dir))
                add_item(list, TRACE_FOLDER, 2, final, L"programs-name");
        }
    }
    {
        const wchar_t *sla = wcsrchr(install_dir, L'\\');
        if (sla && sla[1] && _wcsicmp(sla + 1, name) && stem_ok(sla + 1) &&
            !generic_leaf_name(sla + 1)) {
            wchar_t stem[TRACE_MAX_PATH];
            wcscpy_s(stem, TRACE_MAX_PATH, sla + 1);
            int sroots[] = { CSIDL_LOCAL_APPDATA, CSIDL_APPDATA,
#ifdef CSIDL_LOCAL_APPDATA_LOW
                             CSIDL_LOCAL_APPDATA_LOW,
#endif
                             CSIDL_COMMON_APPDATA };
            for (size_t i = 0; i < sizeof sroots / sizeof *sroots; i++) {
                wchar_t base[TRACE_MAX_PATH], path[TRACE_MAX_PATH], final[TRACE_MAX_PATH];
                if (FAILED(SHGetFolderPathW(NULL, sroots[i], NULL, 0, base))) continue;
                if (wcslen(base) + wcslen(stem) + 2 >= TRACE_MAX_PATH) continue;
                swprintf(path, TRACE_MAX_PATH, L"%ls\\%ls", base, stem);
                if (protected_dir(path)) continue;
                if (verified_path(path, TRUE, final, TRACE_MAX_PATH) &&
                    !is_ancestor_dir(final, install_dir))
                    add_item(list, TRACE_FOLDER, 1, final, L"stem-name");
            }
        }
    }
}

/* Localized/redirection-aware desktop folders via the shell folder API
   (never a hardcoded "Desktop" leaf or drive). which: 0 = current user
   desktop, 1 = common (public) desktop. Returns 1 on success. */
int bleep_desktop_dir(int which, wchar_t *out, DWORD cap_chars) {
    if (!out || cap_chars < 2) return 0;
    out[0] = 0;
    int csidl = which == 1 ? CSIDL_COMMON_DESKTOPDIRECTORY : CSIDL_DESKTOPDIRECTORY;
    if (FAILED(SHGetFolderPathW(NULL, csidl, NULL, 0, out))) { out[0] = 0; return 0; }
    if (wcslen(out) >= cap_chars) { out[0] = 0; return 0; }
    return 1;
}

/* True when a registry path sits under \Software\Bleep\ (either hive label):
   bleep's own recovery data must never be reported as another app's footprint. */
static int path_under_bleep_software(const wchar_t *p) {
    static const wchar_t needle[] = L"\\" BLEEP_REG_KEY_W;
    const size_t nl = sizeof needle / sizeof *needle - 1;
    if (!p) return 0;
    for (const wchar_t *s = p; *s; s++)
        if (!_wcsnicmp(s, needle, nl) && (s[nl] == 0 || s[nl] == L'\\')) return 1;
    return 0;
}

/* True when a filesystem path sits under \Bleep\Cache\ (the declared
   inventory cache): the cache is bleep's own managed data and must never
   be reported or cleaned as an app footprint (defense in depth beside the
   Blood-layer self-filter). */
static int path_under_bleep_cache(const wchar_t *p) {
    static const wchar_t needle[] = L"\\" BLEEP_DISPLAY_W L"\\Cache";
    const size_t nl = sizeof needle / sizeof *needle - 1;
    if (!p) return 0;
    for (const wchar_t *s = p; *s; s++)
        if (!_wcsnicmp(s, needle, nl) && (s[nl] == 0 || s[nl] == L'\\')) return 1;
    return 0;
}

/* ---------- trace report ---------- */

int bleep_trace_report(const wchar_t *name, const wchar_t *publisher,
                       const wchar_t *install_dir, const wchar_t *src,
                       wchar_t *out, DWORD cap_chars) {
    wchar_t install[TRACE_MAX_PATH], source[TRACE_MAX_PATH];
    if (!valid_app_name(name) || !clean_absolute(install_dir, install, TRACE_MAX_PATH) ||
        protected_dir(install) || !out || cap_chars < 64) return -1;
    if (src && *src) {
        if (!clean_absolute(src, source, TRACE_MAX_PATH)) source[0] = 0;
    } else source[0] = 0;
    out[0] = 0;

    int com = co_init();
    if (com < 0) return -3;

    TraceList *list = calloc(1, sizeof *list);
    if (!list) { if (com) CoUninitialize(); return -3; }

    int shared = install_shared_with_other(name, publisher, install);
    scan_shortcuts(list, name, install, shared);
    scan_registry(list, name, publisher, install, source, shared);
    scan_services(list, name, install, shared);
    scan_tasks(list, name, install);
    scan_folders_files(list, name, publisher, install, shared);

    qsort(list->items, (size_t)list->count, sizeof(TraceItem), cmp_item);

    TextBuf tb = { out, cap_chars, 0 };
    int dropped = list->dropped + list->dropped_files;
    /* Reserve the last slot for the kind-0 truncation marker (every parser
       rejects kind 0, so cleaners and the GUI ignore it) when anything was
       dropped at a cap. The marker itself is not counted in the return. */
    int limit = dropped > 0 ? TRACE_MAX_ITEMS - 1 : TRACE_MAX_ITEMS;
    int written = 0;
    DWORD last_start = 0;
    for (int i = 0; i < list->count && written < limit; i++) {
        TraceItem *it = &list->items[i];
        /* Self-filter: bleep's own \Software\Bleep registry data is never
           another app's leftover (the Bleep-name exception is unreachable
           today because valid_app_name rejects "Bleep" above). */
        if (it->kind == TRACE_REGISTRY && _wcsicmp(name, BLEEP_DISPLAY_W) &&
            path_under_bleep_software(it->path)) continue;
        if (path_under_bleep_cache(it->path)) continue;
        DWORD start = tb.len;
        tb_num(&tb, it->kind); tb_add(&tb, L"\t");
        tb_num(&tb, it->conf); tb_add(&tb, L"\t");
        tb_add(&tb, it->path); tb_add(&tb, L"\t");
        tb_add(&tb, it->detail); tb_add(&tb, L"\n");
        if (tb.len >= TRACE_MAX_CHARS || tb.len + 1 >= tb.cap) {
            tb.len = start;
            out[tb.len] = 0;
            dropped += list->count - i;
            break;
        }
        last_start = start;
        written++;
        if (i + 1 >= list->count) break;
        if (written >= limit) dropped += list->count - (i + 1);
    }
    if (dropped > 0) {
        wchar_t marker[64];
        swprintf(marker, 64, L"0\t0\ttruncated\ttruncated dropped=%d\n", dropped);
        DWORD mlen = (DWORD)wcslen(marker);
        if ((DWORD)(tb.len + mlen) >= TRACE_MAX_CHARS || tb.len + mlen + 1 >= tb.cap) {
            if (written > 0) { tb.len = last_start; out[tb.len] = 0; written--; dropped++; }
            swprintf(marker, 64, L"0\t0\ttruncated\ttruncated dropped=%d\n", dropped);
            mlen = (DWORD)wcslen(marker);
        }
        if ((DWORD)(tb.len + mlen) < TRACE_MAX_CHARS && tb.len + mlen + 1 < tb.cap)
            tb_add(&tb, marker);
    }
    out[tb.len] = 0;
    free(list);
    if (com) CoUninitialize();
    return written;
}

/* ---------- cleaner ---------- */

static HKEY split_prefix(const wchar_t *path, const wchar_t **label,
                         const wchar_t **subkey) {
    if (!path) return 0;
    if (!wcsncmp(path, L"HKCU\\", 5)) { *label = L"HKCU"; *subkey = path + 5; return HKEY_CURRENT_USER; }
    if (!wcsncmp(path, L"HKLM\\", 5)) { *label = L"HKLM"; *subkey = path + 5; return HKEY_LOCAL_MACHINE; }
    return 0;
}

static int comp_eq(const wchar_t *p, int idx, const wchar_t *lit) {
    const wchar_t *s = p;
    size_t want = wcslen(lit);
    for (int i = 0; ; i++) {
        const wchar_t *e = wcschr(s, L'\\');
        size_t len = e ? (size_t)(e - s) : wcslen(s);
        if (i == idx) return len == want && !_wcsnicmp(s, lit, len);
        if (!e) return 0;
        s = e + 1;
    }
}

static int comp_count(const wchar_t *p) {
    int n = 0;
    const wchar_t *s = p;
    while (*s) {
        n++;
        const wchar_t *e = wcschr(s, L'\\');
        if (!e) break;
        s = e + 1;
    }
    return n;
}

/* Structural guard for caller-supplied registry report lines. */
static int reg_guard_ok(int kind, const wchar_t *path, const wchar_t *detail,
                        HKEY *hive, const wchar_t **subkey, wchar_t *value,
                        size_t vcap) {
    const wchar_t *label = NULL, *sk = NULL;
    HKEY h = split_prefix(path, &label, &sk);
    if (!h || !*sk || wcschr(sk, L'/')) return 0;
    *hive = h;
    *subkey = sk;
    value[0] = 0;
    int n = comp_count(sk);
    if (n > 12) return 0;
    if (!_wcsicmp(sk, BLEEP_REG_KEY_W) || !_wcsnicmp(sk, BLEEP_REG_PREFIX_W, (int)(sizeof(BLEEP_REG_PREFIX_W)/sizeof(wchar_t)-1))) return 0;
    if (!_wcsnicmp(sk, L"SOFTWARE\\Windows NT", 19)) return 0;
    if (!_wcsnicmp(sk, L"SOFTWARE\\Classes\\CLSID", 22)) return 0;

    /* Exact-name owned roots (and WOW6432Node mirror). Stem findings use the
       same branches: add_stem_key only reports them with a value pointing at
       the install dir, the same evidence bar as an exact-name hit. */
    if (kind == TRACE_REGISTRY || kind == TRACE_APPPATH) {
        if (wcsstr(detail, L"exact=") || wcsstr(detail, L"stem=")) {
            int safe_mid = !comp_eq(sk, 2, L"Microsoft") && !comp_eq(sk, 2, L"Windows NT") &&
                           !comp_eq(sk, 2, L"Classes") && !comp_eq(sk, 2, BLEEP_DISPLAY_W);
            if (n == 2 && comp_eq(sk, 0, L"SOFTWARE") &&
                !comp_eq(sk, 1, L"Microsoft") && !comp_eq(sk, 1, L"Windows NT") &&
                !comp_eq(sk, 1, L"Classes") && !comp_eq(sk, 1, BLEEP_DISPLAY_W)) return 1;
            if (n == 3 && comp_eq(sk, 0, L"SOFTWARE") &&
                (comp_eq(sk, 1, L"Classes") || comp_eq(sk, 1, L"WOW6432Node")) &&
                !comp_eq(sk, 2, L"CLSID")) return 1;
            if (n == 3 && comp_eq(sk, 0, L"SOFTWARE") && safe_mid &&
                !comp_eq(sk, 1, L"Microsoft") && !comp_eq(sk, 1, L"Windows NT") &&
                !comp_eq(sk, 1, L"Classes") && !comp_eq(sk, 1, L"WOW6432Node")) return 1;
            if (n == 4 && comp_eq(sk, 0, L"SOFTWARE") && comp_eq(sk, 1, L"WOW6432Node") &&
                safe_mid && !comp_eq(sk, 2, L"Microsoft") &&
                !comp_eq(sk, 2, L"Windows NT") && !comp_eq(sk, 2, L"Classes")) return 1;
        }
    }
    /* Whitelisted leaves inside Microsoft trees. */
    int wow = comp_eq(sk, 0, L"SOFTWARE") && comp_eq(sk, 1, L"WOW6432Node");
    int base = wow ? 2 : 0;
    if (kind == TRACE_REGISTRY) {
        if (comp_eq(sk, base, L"SOFTWARE") && comp_eq(sk, base + 1, L"Microsoft") &&
            comp_eq(sk, base + 2, L"Windows") && comp_eq(sk, base + 3, L"CurrentVersion")) {
            if (comp_eq(sk, base + 4, L"Uninstall") && n == base + 6 &&
                (wcsstr(detail, L"evidence=") || wcsstr(detail, L"display="))) return 1;
            if ((comp_eq(sk, base + 4, L"Run") || comp_eq(sk, base + 4, L"RunOnce")) &&
                n == base + 5) {
                const wchar_t *v = wcsstr(detail, L"value=");
                if (v) {
                    v += 6;
                    size_t k = 0;
                    while (*v && *v != L';' && k + 1 < vcap) value[k++] = *v++;
                    value[k] = 0;
                    if (k > 0 && !wcschr(value, L'\\')) return 1;
                }
            }
        }
    } else if (kind == TRACE_APPPATH) {
        if (comp_eq(sk, base, L"SOFTWARE") && comp_eq(sk, base + 1, L"Microsoft") &&
            comp_eq(sk, base + 2, L"Windows") && comp_eq(sk, base + 3, L"CurrentVersion") &&
            comp_eq(sk, base + 4, L"App Paths") && n == base + 6 &&
            _wcsicmp(sk + wcslen(sk) - 4, L".exe") == 0) return 1;
    }
    return 0;
}

static int shortcut_guard_ok(const wchar_t *path) {
    if (!path || !drive_abs(path) || path_has_dotdot(path)) return 0;
    int csidls[] = { CSIDL_STARTMENU, CSIDL_PROGRAMS, CSIDL_COMMON_STARTMENU,
                     CSIDL_COMMON_PROGRAMS, CSIDL_DESKTOPDIRECTORY,
                     CSIDL_COMMON_DESKTOPDIRECTORY };
    wchar_t root[TRACE_MAX_PATH], ql[TRACE_MAX_PATH];
    for (size_t i = 0; i < sizeof csidls / sizeof *csidls; i++) {
        if (SUCCEEDED(SHGetFolderPathW(NULL, csidls[i], NULL, 0, root)) &&
            strictly_under_dir(path, root)) return 1;
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, root))) {
        swprintf(ql, TRACE_MAX_PATH, L"%ls\\Microsoft\\Internet Explorer\\Quick Launch", root);
        if (strictly_under_dir(path, ql)) return 1;
        swprintf(ql, TRACE_MAX_PATH, L"%ls\\Microsoft\\Windows\\Start Menu\\Programs\\Quick Launch", root);
        if (strictly_under_dir(path, ql)) return 1;
    }
    return 0;
}

static int path_guard_ok(int kind, const wchar_t *path) {
    if (kind == TRACE_SHORTCUT) return shortcut_guard_ok(path);
    if (kind != TRACE_FOLDER && kind != TRACE_FILE) return 0;
    if (!path || !drive_abs(path) || path_has_dotdot(path)) return 0;
    if (protected_dir(path)) return 0;
    return 1;
}

/* Vendor-folder items (empty Start Menu/Desktop shortcut parents, traced at
   depth >= 1) live under trees protected_dir() blocks wholesale
   (Roaming\Microsoft, ProgramData\Microsoft), so they carry a precise
   guard instead: strictly below a shell shortcut root, never a root. */
static int vendor_guard_ok(const wchar_t *path) {
    if (!path || !drive_abs(path) || path_has_dotdot(path)) return 0;
    static const int roots[] = { CSIDL_STARTMENU, CSIDL_PROGRAMS, CSIDL_COMMON_STARTMENU,
                                 CSIDL_COMMON_PROGRAMS, CSIDL_DESKTOPDIRECTORY,
                                 CSIDL_COMMON_DESKTOPDIRECTORY };
    /* A shell root itself (Programs below Start Menu included) is a shared
       root, never a candidate: equality with any root refuses outright,
       before the strictly-below test can pass on an ancestor root. */
    for (size_t i = 0; i < sizeof roots / sizeof *roots; i++) {
        wchar_t root[TRACE_MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, roots[i], NULL, 0, root))) continue;
        if (!_wcsicmp(path, root)) return 0;
    }
    for (size_t i = 0; i < sizeof roots / sizeof *roots; i++) {
        wchar_t root[TRACE_MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, roots[i], NULL, 0, root))) continue;
        if (strictly_under_dir(path, root)) return 1;
    }
    return 0;
}

static int item_guard_ok(int kind, const wchar_t *path, const wchar_t *detail) {
    if (kind == TRACE_FOLDER && detail && !_wcsicmp(detail, L"vendor-folder"))
        return vendor_guard_ok(path);
    return path_guard_ok(kind, path);
}

static int parse_line(const wchar_t *line, TraceItem *it) {
    const wchar_t *t1 = wcschr(line, L'\t');
    if (!t1) return 0;
    const wchar_t *t2 = wcschr(t1 + 1, L'\t');
    if (!t2) return 0;
    const wchar_t *t3 = wcschr(t2 + 1, L'\t');
    if (!t3) return 0;
    int kind = _wtoi(line), conf = _wtoi(t1 + 1);
    if (kind < 1 || kind > 7 || conf < 0 || conf > 2) return 0;
    size_t plen = (size_t)(t3 - (t2 + 1));
    size_t dlen = wcslen(t3 + 1);
    if (plen < 2 || plen >= TRACE_MAX_PATH || dlen >= TRACE_MAX_DETAIL) return 0;
    memset(it, 0, sizeof *it);
    it->kind = kind;
    it->conf = conf;
    wcsncpy_s(it->path, TRACE_MAX_PATH, t2 + 1, plen);
    wcscpy_s(it->detail, TRACE_MAX_DETAIL, t3 + 1);
    return 1;
}

static int set_sz(HKEY key, const wchar_t *value, const wchar_t *s) {
    return !RegSetValueExW(key, value, 0, REG_SZ,
                           (const BYTE *)s, (DWORD)((wcslen(s) + 1) * sizeof(wchar_t)));
}

static int set_dword(HKEY key, const wchar_t *value, DWORD d) {
    return !RegSetValueExW(key, value, 0, REG_DWORD, (const BYTE *)&d, sizeof d);
}

static const wchar_t *kind_label(int kind) {
    switch (kind) {
        case TRACE_SHORTCUT: return L"Shortcut";
        case TRACE_REGISTRY: return L"Registry";
        case TRACE_SERVICE: return L"Service";
        case TRACE_TASK: return L"Task";
        case TRACE_FOLDER: return L"Folder";
        case TRACE_FILE: return L"File";
        case TRACE_APPPATH: return L"AppPath";
        default: return L"Unknown";
    }
}

static const wchar_t *disp_ok(int ok, int gone, int kind) {
    if (ok) return (kind == TRACE_SHORTCUT || kind == TRACE_FOLDER || kind == TRACE_FILE)
                   ? L"recycled" : L"deleted";
    if (gone) return L"already-gone";
    return L"failed";
}

/* Back up a whole registry subtree into dest (values named exactly as original).
   Returns 0 on any incomplete or oversized backup so callers refuse to delete. */
static int backup_reg_tree(HKEY hive, const wchar_t *subkey, HKEY dest, int depth) {
    HKEY src;
    if (depth > TRACE_MAX_REG_DEPTH ||
        RegOpenKeyExW(hive, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &src)) return 0;
    int ok = 1;
    wchar_t name[256];
    BYTE *data = malloc(TRACE_MAX_REG_DATA);
    if (!data) { RegCloseKey(src); return 0; }
    DWORD i = 0;
    for (; i < TRACE_MAX_VALUES; i++) {
        DWORD nlen = 256, cb = TRACE_MAX_REG_DATA, type = 0;
        LONG rc = RegEnumValueW(src, i, name, &nlen, NULL, &type, data, &cb);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc || cb > TRACE_MAX_REG_DATA || RegSetValueExW(dest, name, 0, type, data, cb)) {
            ok = 0;
            break;
        }
    }
    if (ok && i == TRACE_MAX_VALUES) {
        DWORD nlen = 256, cb = TRACE_MAX_REG_DATA, type = 0;
        if (RegEnumValueW(src, i, name, &nlen, NULL, &type, data, &cb) != ERROR_NO_MORE_ITEMS)
            ok = 0;
    }
    wchar_t child[512], childpath[TRACE_MAX_PATH];
    i = 0;
    for (; i < 64 && ok; i++) {
        DWORD nlen = 256;
        LONG rc = RegEnumKeyExW(src, i, child, &nlen, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc || !wcscmp(child, L".") || !wcscmp(child, L"..")) { ok = 0; break; }
        HKEY cdest;
        if (RegCreateKeyExW(dest, child, 0, NULL, 0, KEY_READ | KEY_WRITE,
                            NULL, &cdest, NULL)) { ok = 0; break; }
        swprintf(childpath, TRACE_MAX_PATH, L"%ls\\%ls", subkey, child);
        if (!backup_reg_tree(hive, childpath, cdest, depth + 1)) ok = 0;
        RegCloseKey(cdest);
    }
    if (ok && i == 64) {
        DWORD nlen = 256;
        if (RegEnumKeyExW(src, 64, child, &nlen, NULL, NULL, NULL, NULL) != ERROR_NO_MORE_ITEMS)
            ok = 0;
    }
    free(data);
    RegCloseKey(src);
    return ok;
}

/* Delete owned leaf keys bottom-up. */
static int delete_reg_tree(HKEY hive, const wchar_t *subkey, int depth) {
    HKEY key;
    LONG orc = depth > TRACE_MAX_REG_DEPTH ? ERROR_INVALID_PARAMETER :
               RegOpenKeyExW(hive, subkey, 0, DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &key);
    if (orc) return orc == ERROR_FILE_NOT_FOUND ? 1 : 0;
    int ok = 1;
    wchar_t child[256], childpath[TRACE_MAX_PATH];
    for (DWORD i = 0; i < 64; i++) {
        DWORD nlen = 256;
        if (RegEnumKeyExW(key, i, child, &nlen, NULL, NULL, NULL, NULL)) break;
        swprintf(childpath, TRACE_MAX_PATH, L"%ls\\%ls", subkey, child);
        /* Only step back when the child actually went away: a failed child
           delete leaves it at this index and i-- would spin forever. */
        if (!delete_reg_tree(hive, childpath, depth + 1)) { ok = 0; break; }
        i--; /* indices shift after each child deletion */
    }
    RegCloseKey(key);
    LONG rc = RegDeleteKeyExW(hive, subkey, KEY_WOW64_64KEY, 0);
    if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) ok = 0;
    return ok;
}

/* The shared fallback tag (and its per-chunk variants bleep-clean-c<N>) is
   reused by every GUI/batch clean and can never be purged (bleep_purge
   requires a GUID tag), so its manifests must not accumulate: wipe stale
   contents at create and delete the whole tag root on full success. GUID
   tags keep their manifests (purge/restore stays possible). */
static int is_bleep_clean_tag(const wchar_t *tag) {
    return tag && (!_wcsicmp(tag, L"bleep-clean") ||
                   !_wcsnicmp(tag, L"bleep-clean-c", 13));
}

static void wipe_manifest_contents(HKEY hive, HKEY manifest, const wchar_t *mpath) {
    wchar_t vname[512];
    DWORD vi = 0;
    for (;;) {
        DWORD vlen = 512;
        if (RegEnumValueW(manifest, 0, vname, &vlen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        if (RegDeleteValueW(manifest, vname)) break;
        vi++;
        if (vi > 65536) break;
    }
    wchar_t (*subs)[256] = NULL;
    DWORD nsubs = 0, cap = 0;
    for (DWORD i = 0;; i++) {
        wchar_t child[256];
        DWORD nlen = 256;
        if (RegEnumKeyExW(manifest, i, child, &nlen, NULL, NULL, NULL, NULL)) break;
        if (nsubs == cap) {
            DWORD ncap = cap ? cap * 2 : 16;
            wchar_t (*nb)[256] = realloc(subs, ncap * sizeof *nb);
            if (!nb) break;
            subs = nb;
            cap = ncap;
        }
        wcscpy_s(subs[nsubs++], 256, child);
        if (nsubs >= 4096) break;
    }
    for (DWORD i = 0; i < nsubs; i++) {
        wchar_t childpath[TRACE_MAX_PATH];
        swprintf(childpath, TRACE_MAX_PATH, L"%ls\\%ls", mpath, subs[i]);
        delete_reg_tree(hive, childpath, 0);
    }
    free(subs);
}

/* Empty-parent sweep (Law 9 creation policy): after a tag root is deleted,
   remove Software\Bleep\Recovery and Software\Bleep when they hold nothing
   (no subkeys, no values). A non-empty parent (quarantine record,
   RestartChecks, a sibling manifest) makes this a safe no-op. */
static void sweep_empty_bleep_parents(HKEY hive) {
    const wchar_t *parents[2] = { BLEEP_RECOVERY_KEY_W, BLEEP_REG_KEY_W };
    for (int i = 0; i < 2; i++) {
        HKEY key;
        if (RegOpenKeyExW(hive, parents[i], 0, KEY_READ | KEY_WOW64_64KEY, &key))
            continue;
        DWORD nsubs = 0, nvalues = 0;
        int empty = !RegQueryInfoKeyW(key, NULL, NULL, NULL, &nsubs, NULL, NULL,
                                      &nvalues, NULL, NULL, NULL, NULL) &&
                    !nsubs && !nvalues;
        RegCloseKey(key);
        if (empty) RegDeleteKeyW(hive, parents[i]);
    }
}

/* After both manifest handles are closed: on full success of a bleep-clean
   family clean, delete the manifest tree and the tag root (when the sibling
   manifest is absent). Partial failures keep the manifest for harvest.
   Success is failed==0 (counted explicitly by the caller), NOT
   removed==count: already-gone items count as removed but may never have
   existed in the pre-check count, and a failed item can coincide with a
   gone one to fake removed==count while a failure stands. */
static void finish_bleepclean_manifest(HKEY mhive, const wchar_t *root,
                                       const wchar_t *mpath, const wchar_t *tag,
                                       const wchar_t *sibling_leaf,
                                       int failed, int count) {
    if (!is_bleep_clean_tag(tag) || count <= 0 || failed != 0) return;
    if (!delete_reg_tree(mhive, mpath, 0)) return;
    wchar_t sibling[280];
    swprintf(sibling, 280, L"%ls\\%ls", root, sibling_leaf);
    HKEY sk;
    if (!RegOpenKeyExW(mhive, sibling, 0, KEY_READ | KEY_WOW64_64KEY, &sk)) {
        RegCloseKey(sk);
    } else {
        RegDeleteKeyExW(mhive, root, KEY_WOW64_64KEY, 0);
    }
    sweep_empty_bleep_parents(mhive);
}

int bleep_new_guid_tag(wchar_t *out, DWORD cap) {
    if (!out || cap < 40) return 0;
    GUID id;
    if (FAILED(CoCreateGuid(&id))) return 0;
    return StringFromGUID2(&id, out, cap) > 0 ? 1 : 0;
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
                             FOF_NOCONFIRMATION | FOF_NOERRORUI |
                             FOF_SILENT | FOF_ALLOWUNDO |
                             FOFX_RECYCLEONDELETE | FOFX_NOCOPYHOOKS);
    if (SUCCEEDED(hr)) hr = IFileOperation_DeleteItem(op, item, NULL);
    if (SUCCEEDED(hr)) hr = IFileOperation_PerformOperations(op);
    if (SUCCEEDED(hr)) hr = IFileOperation_GetAnyOperationsAborted(op, &aborted);
    if (op) IFileOperation_Release(op);
    if (item) IShellItem_Release(item);

    DWORD a = GetFileAttributesW(path);
    if (a != INVALID_FILE_ATTRIBUTES) {
        BOOL isdir = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
        BOOL done = isdir ? RemoveDirectoryW(path) : DeleteFileW(path);
        if (!done && !isdir && GetLastError() == ERROR_ACCESS_DENIED) {
            SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
            done = DeleteFileW(path);
        }
        if (!done && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
            return (int)GetLastError();
    }
    if (FAILED(hr)) return (int)hr;
    if (aborted) return -1;
    return 0;
}

/* Restart Manager (rstrtmgr.dll) is loaded dynamically on the failure path
   only: no import library, no header dependency, and no new syscalls on the
   happy path. Hand-declared from the documented RM_PROCESS_INFO layout
   (RM_UNIQUE_PROCESS, strAppName[256], strServiceShortName[64], app type,
   status, session id, restartable). Rm is used purely as a locker oracle;
   termination stays bleep's own audited TerminateProcess below. */
typedef struct {
    DWORD dwProcessId;
    FILETIME ProcessStartTime;
} RM_UNIQUE_PROCESS_BLEEP;

typedef struct {
    RM_UNIQUE_PROCESS_BLEEP Process;
    WCHAR strAppName[256];
    WCHAR strServiceShortName[64];
    DWORD ApplicationType;
    ULONG AppStatus;
    DWORD TSSessionId;
    BOOL bRestartable;
} RM_PROCESS_INFO_BLEEP;

typedef DWORD (WINAPI *PFN_RmStartSession)(DWORD *, DWORD, WCHAR *);
typedef DWORD (WINAPI *PFN_RmRegisterResources)(DWORD, UINT, const wchar_t **,
                                                UINT, DWORD *, UINT,
                                                const wchar_t **);
typedef DWORD (WINAPI *PFN_RmGetList)(DWORD, UINT *, UINT *,
                                      RM_PROCESS_INFO_BLEEP *, DWORD *);
typedef DWORD (WINAPI *PFN_RmEndSession)(DWORD);

static PFN_RmStartSession pfn_RmStartSession;
static PFN_RmRegisterResources pfn_RmRegisterResources;
static PFN_RmGetList pfn_RmGetList;
static PFN_RmEndSession pfn_RmEndSession;
static int rm_loader_tried;

static int rm_load(void) {
    if (rm_loader_tried) return pfn_RmStartSession != NULL;
    rm_loader_tried = 1;
    HMODULE m = LoadLibraryExW(L"rstrtmgr.dll", NULL,
                               LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return 0;
    pfn_RmStartSession =
        (PFN_RmStartSession)(void *)GetProcAddress(m, "RmStartSession");
    pfn_RmRegisterResources =
        (PFN_RmRegisterResources)(void *)GetProcAddress(m, "RmRegisterResources");
    pfn_RmGetList = (PFN_RmGetList)(void *)GetProcAddress(m, "RmGetList");
    pfn_RmEndSession =
        (PFN_RmEndSession)(void *)GetProcAddress(m, "RmEndSession");
    return pfn_RmStartSession && pfn_RmRegisterResources && pfn_RmGetList &&
           pfn_RmEndSession;
}

static const wchar_t *path_basename(const wchar_t *p) {
    const wchar_t *s = p ? wcsrchr(p, L'\\') : NULL;
    return s ? s + 1 : p;
}

/* Fail-closed locker policy: a pid is killable only when Rm attributes the
   lock to the exact file being deleted, the image query succeeds, the
   session is ours, and the image is not a system-critical binary. Explorer
   (the shell-extension host in the WinRAR leftover case) is the single
   denylist exception, scoped to lockers of files under the clean target;
   the shell auto-respawns. Any doubt refuses the kill and the item is
   left in place with its real error. */
static int locker_denied(const wchar_t *image) {
    static const wchar_t *const denied[] = {
        L"smss.exe", L"csrss.exe", L"wininit.exe", L"winlogon.exe",
        L"services.exe", L"lsass.exe", L"svchost.exe", BLEEP_GUI_EXE_W
    };
    const wchar_t *base = path_basename(image);
    if (!base) return 1;
    for (size_t i = 0; i < sizeof denied / sizeof *denied; i++)
        if (!_wcsicmp(base, denied[i])) return 1;
    return 0;
}

static int locker_image(DWORD pid, wchar_t *out, DWORD cap) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) return 0;
    DWORD n = cap;
    BOOL ok = QueryFullProcessImageNameW(h, 0, out, &n);
    CloseHandle(h);
    return ok != FALSE;
}

/* Terminate Rm-reported lockers of one file. Returns 1 when at least one
   process was terminated; the caller retries the delete exactly once and
   otherwise surfaces the real Win32 error. Never called on the happy path. */
static int rm_kill_lockers(const wchar_t *file, const wchar_t *clean_root) {
    if (!rm_load()) return 0;
    DWORD own_session = 0xFFFFFFFF;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &own_session)) return 0;
    DWORD sess = 0;
    WCHAR key[33];
    if (pfn_RmStartSession(&sess, 0, key) != ERROR_SUCCESS) return 0;
    int killed = 0;
    const wchar_t *names[1] = { file };
    if (pfn_RmRegisterResources(sess, 1, names, 0, NULL, 0, NULL) ==
        ERROR_SUCCESS) {
        UINT needed = 0, count = 0;
        DWORD reasons = 0;
        DWORD rc = pfn_RmGetList(sess, &needed, &count, NULL, &reasons);
        if (rc == ERROR_MORE_DATA && needed > 0 && needed <= 256) {
            RM_PROCESS_INFO_BLEEP *list = calloc(needed, sizeof *list);
            if (list) {
                count = needed;
                if (pfn_RmGetList(sess, &needed, &count, list, &reasons) ==
                    ERROR_SUCCESS) {
                    for (UINT i = 0; i < count; i++) {
                        DWORD pid = list[i].Process.dwProcessId;
                        if (!pid || pid == 4 || pid == GetCurrentProcessId())
                            continue;
                        DWORD psess = 0xFFFFFFFF;
                        if (!ProcessIdToSessionId(pid, &psess) ||
                            psess != own_session)
                            continue;
                        wchar_t image[TRACE_MAX_PATH];
                        if (!locker_image(pid, image, TRACE_MAX_PATH))
                            continue;
                        if (locker_denied(image)) continue;
                        int is_explorer =
                            !_wcsicmp(path_basename(image), L"explorer.exe");
                        if (is_explorer && !under_dir(file, clean_root))
                            continue;
                        if (!is_explorer && !list[i].bRestartable) continue;
                        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE,
                                               FALSE, pid);
                        if (!h) continue;
                        DWORD code = 0;
                        wchar_t again[TRACE_MAX_PATH];
                        if (GetExitCodeProcess(h, &code) &&
                            code == STILL_ACTIVE &&
                            locker_image(pid, again, TRACE_MAX_PATH) &&
                            !_wcsicmp(again, image) &&
                            TerminateProcess(h, 1)) {
                            killed = 1;
                            WaitForSingleObject(h, 2000);
                        }
                        CloseHandle(h);
                    }
                }
                free(list);
            }
        }
    }
    pfn_RmEndSession(sess);
    return killed;
}

/* Same binary (package.blood c_sources): the only schedule path trace
   clean may use. It re-checks ownership/protection itself, records first,
   and maps its own failures; trace clean never writes the boot queue
   directly. */
extern int bleep_schedule_delete(const wchar_t *path, int apply);

#define CONTENTS_MAX_DIRS 256
#define CONTENTS_MAX_FILES 4096
#define RM_MAX_PER_FOLDER 64

typedef struct {
    wchar_t (*files)[TRACE_MAX_PATH];
    int nfiles, capfiles;
    wchar_t (*dirs)[TRACE_MAX_PATH];
    int ndirs, capdirs;
} ContentsList;

static int contents_push(wchar_t (**arr)[TRACE_MAX_PATH], int *n, int *cap,
                         const wchar_t *path) {
    if (*n >= *cap) {
        int ncap = *cap ? *cap * 2 : 32;
        wchar_t (*nb)[TRACE_MAX_PATH] =
            realloc(*arr, (size_t)ncap * sizeof *nb);
        if (!nb) return 0;
        *arr = nb;
        *cap = ncap;
    }
    wcscpy_s((*arr)[*n], TRACE_MAX_PATH, path);
    (*n)++;
    return 1;
}

/* Preflight collect for the contents-aware fallback: every entry must be
   verified (final path, no reparse), strictly under root, and guard-clean
   BEFORE anything is deleted; any reparse/system/offline entry, cap, or
   verify failure aborts the whole sweep so no partial delete starts from a
   tree that could not be fully accounted for. */
static int collect_contents(const wchar_t *root, ContentsList *cl) {
    struct { wchar_t path[TRACE_MAX_PATH]; int depth; } stack[CONTENTS_MAX_DIRS];
    int sp = 0, dirs_seen = 0;
    wcscpy_s(stack[sp].path, TRACE_MAX_PATH, root);
    stack[sp].depth = 0;
    sp++;
    while (sp > 0 && dirs_seen < CONTENTS_MAX_DIRS) {
        wchar_t cur[TRACE_MAX_PATH];
        int depth = stack[--sp].depth;
        wcscpy_s(cur, TRACE_MAX_PATH, stack[sp].path);
        dirs_seen++;
        if (wcslen(cur) + 3 >= TRACE_MAX_PATH) return 0;
        wchar_t pattern[TRACE_MAX_PATH];
        swprintf(pattern, TRACE_MAX_PATH, L"%ls\\*", cur);
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_NOT_FOUND) continue;
            return 0;
        }
        int bad = 0;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            if (fd.dwFileAttributes &
                (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM |
                 FILE_ATTRIBUTE_OFFLINE)) { bad = 1; break; }
            if (wcslen(cur) + wcslen(fd.cFileName) + 2 >= TRACE_MAX_PATH) {
                bad = 1; break;
            }
            wchar_t child[TRACE_MAX_PATH];
            swprintf(child, TRACE_MAX_PATH, L"%ls\\%ls", cur, fd.cFileName);
            int isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            wchar_t final[TRACE_MAX_PATH];
            if (!verified_path(child, isdir, final, TRACE_MAX_PATH) ||
                !strictly_under_dir(final, root) ||
                !path_guard_ok(isdir ? TRACE_FOLDER : TRACE_FILE, final)) {
                bad = 1; break;
            }
            if (isdir) {
                if (!contents_push(&cl->dirs, &cl->ndirs, &cl->capdirs, final)) {
                    bad = 1; break;
                }
                if (depth >= TRACE_MAX_DEPTH || sp >= CONTENTS_MAX_DIRS) {
                    bad = 1; break;
                }
                wcscpy_s(stack[sp].path, TRACE_MAX_PATH, final);
                stack[sp].depth = depth + 1;
                sp++;
            } else {
                if (cl->nfiles >= CONTENTS_MAX_FILES ||
                    !contents_push(&cl->files, &cl->nfiles, &cl->capfiles,
                                   final)) {
                    bad = 1; break;
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (bad) return 0;
    }
    return sp == 0;
}

/* Contents-aware fallback for a non-vendor folder whose whole-tree recycle
   failed (the locked-leftover shape: one mapped .tmp under an install
   folder made the bare RemoveDirectoryW return ERROR_DIR_NOT_EMPTY
   forever). Files delete first, directories post-order, each child
   re-verified immediately before its delete; a child locked by another
   process gets one guarded Restart Manager locker termination and one
   retry. Error precedence: preflight abort is ERROR_DIR_NOT_EMPTY (the
   contents genuinely remain); a child failure surfaces the child's real
   error; an emptied root surfaces its real gle, never 145-after-empty.
   The empty-shell endgame makes one schedule-on-reboot attempt through
   the existing owned-path gate and otherwise leaves the folder alone:
   success is claimed only when the path is actually gone. */
static int clean_folder_contents(const wchar_t *root) {
    ContentsList cl;
    memset(&cl, 0, sizeof cl);
    if (!collect_contents(root, &cl)) {
        free(cl.files);
        free(cl.dirs);
        return ERROR_DIR_NOT_EMPTY;
    }
    int first_ec = 0;
    int rm_tried = 0;
    for (int i = 0; i < cl.nfiles; i++) {
        wchar_t *child = cl.files[i];
        if (GetFileAttributesW(child) == INVALID_FILE_ATTRIBUTES) continue;
        wchar_t final[TRACE_MAX_PATH];
        if (!verified_path(child, 0, final, TRACE_MAX_PATH) ||
            !strictly_under_dir(final, root) ||
            !path_guard_ok(TRACE_FILE, final)) {
            if (!first_ec) first_ec = ERROR_ACCESS_DENIED;
            continue;
        }
        int ec = recycle_one(final);
        if (ec != 0 && GetFileAttributesW(final) != INVALID_FILE_ATTRIBUTES) {
            if (rm_tried < RM_MAX_PER_FOLDER) {
                rm_tried++;
                if (rm_kill_lockers(final, root)) ec = recycle_one(final);
            }
            if (ec != 0 &&
                GetFileAttributesW(final) != INVALID_FILE_ATTRIBUTES &&
                !first_ec)
                first_ec = ec;
        }
    }
    for (int i = cl.ndirs - 1; i >= 0; i--) {
        wchar_t *child = cl.dirs[i];
        if (GetFileAttributesW(child) == INVALID_FILE_ATTRIBUTES) continue;
        wchar_t final[TRACE_MAX_PATH];
        if (!verified_path(child, 1, final, TRACE_MAX_PATH) ||
            !strictly_under_dir(final, root) ||
            !path_guard_ok(TRACE_FOLDER, final)) {
            if (!first_ec) first_ec = ERROR_ACCESS_DENIED;
            continue;
        }
        int ec = recycle_one(final);
        if (ec != 0 &&
            GetFileAttributesW(final) != INVALID_FILE_ATTRIBUTES && !first_ec)
            first_ec = ec;
    }
    free(cl.files);
    free(cl.dirs);
    if (first_ec) return first_ec;
    if (RemoveDirectoryW(root)) return 0;
    {
        DWORD gle = GetLastError();
        if (GetFileAttributesW(root) == INVALID_FILE_ATTRIBUTES) return 0;
        (void)bleep_schedule_delete(root, 1);
        return (int)gle;
    }
}

/* Vendor folder (clean time): the folder row consents only to removing
   the folder itself, and only when it is empty. Contained shortcuts are
   cleaned through their own checked rows (primary matches and scan-time
   siblings whose target/working directory lies under the install dir);
   there is no clean-time sweep, so a shortcut with no row of its own —
   e.g. a foreign app's .lnk in a token-matched folder — is never deleted
   by checking the folder row. Any remaining content fails the item. */

static int clean_vendor_folder(const wchar_t *path) {
    if (!vendor_guard_ok(path)) return ERROR_ACCESS_DENIED;
    if (RemoveDirectoryW(path)) return 0;
    {
        DWORD gle = GetLastError();
        /* Already gone (e.g. removed as an emptied parent by a nested
           vendor row): success, never a claimed failure. */
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return 0;
        return (int)gle;
    }
}

/* Vendor folders (Start Menu/Desktop parent of a matched shortcut): the
   folder is removed only when empty (see clean_vendor_folder). Checked
   shortcut rows inside it clean first (vendor pass runs last); any
   remaining content — including a .lnk with no row of its own — fails
   the item honestly and the folder is left in place. */
static int clean_path_item(int kind, const wchar_t *detail, const wchar_t *path) {
    if (kind == TRACE_FOLDER && detail && !_wcsicmp(detail, L"vendor-folder"))
        return clean_vendor_folder(path);
    /* Shared install folder: claimed by another registration. Refuse
       outright — never the whole-tree recycle either (mirrors the
       bleep_schedule_delete shared gate in cleanup.c). */
    if (kind == TRACE_FOLDER && detail &&
        StrStrIW(detail, L"shared with another registration"))
        return ERROR_ACCESS_DENIED;
    if (kind == TRACE_FOLDER &&
        !(detail && StrStrIW(detail, L"shared with another registration"))) {
        int ec = recycle_one(path);
        if (ec == 0 || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
            return 0;
        return clean_folder_contents(path);
    }
    if (kind == TRACE_FILE) {
        int ec = recycle_one(path);
        if (ec == 0 || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
            return 0;
        if (rm_kill_lockers(path, path)) {
            ec = recycle_one(path);
            if (ec == 0 || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
                return 0;
        }
        return ec;
    }
    return recycle_one(path);
}

static int delete_service(const wchar_t *sname) {
    if (critical_service(sname)) return ERROR_ACCESS_DENIED;
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return (int)GetLastError();
    SC_HANDLE svc = OpenServiceW(scm, sname, SERVICE_STOP | DELETE);
    if (!svc) { int err = (int)GetLastError(); CloseServiceHandle(scm); return err; }
    SERVICE_STATUS st;
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &st)) {
        DWORD err = GetLastError();
        if (err != ERROR_SERVICE_NOT_ACTIVE && err != ERROR_SERVICE_CANNOT_ACCEPT_CTRL) {
            CloseServiceHandle(svc); CloseServiceHandle(scm); return (int)err;
        }
    }
    int err = 0;
    if (!DeleteService(svc) && GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST)
        err = (int)GetLastError();
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return err;
}

static int delete_task(const wchar_t *full) {
    if (*full != L'\\') return ERROR_INVALID_PARAMETER;
    const wchar_t *slash = wcsrchr(full + 1, L'\\');
    wchar_t folder[280], name[280];
    if (slash) {
        size_t flen = (size_t)(slash - full);
        if (flen >= 280 || wcslen(slash + 1) >= 280) return ERROR_INVALID_PARAMETER;
        wcsncpy_s(folder, 280, full, flen);
        wcscpy_s(name, 280, slash + 1);
    } else {
        wcscpy_s(folder, 280, L"\\");
        wcsncpy_s(name, 280, full + 1, _TRUNCATE);
    }
    if (!_wcsnicmp(folder, L"\\Microsoft", 10) &&
        (folder[10] == 0 || folder[10] == L'\\')) return ERROR_ACCESS_DENIED;
    ITaskService *svc = NULL;
    ITaskFolder *tdir = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_ITaskService, (void **)&svc);
    if (FAILED(hr)) return (int)hr;
    VARIANT empty;
    VariantInit(&empty);
    hr = ITaskService_Connect(svc, empty, empty, empty, empty);
    if (SUCCEEDED(hr)) hr = ITaskService_GetFolder(svc, folder, &tdir);
    if (SUCCEEDED(hr)) hr = ITaskFolder_DeleteTask(tdir, name, 0);
    if (tdir) ITaskFolder_Release(tdir);
    ITaskService_Release(svc);
    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return (int)hr;
    return 0;
}

static int service_exists(const wchar_t *name) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return 0;
    SC_HANDLE svc = OpenServiceW(scm, name, SERVICE_QUERY_CONFIG);
    int exists = svc != NULL;
    if (svc) CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return exists;
}

static int task_exists(const wchar_t *full) {
    ITaskService *svc = NULL;
    int exists = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
                                   &IID_ITaskService, (void **)&svc))) {
        VARIANT empty; VariantInit(&empty);
        if (SUCCEEDED(ITaskService_Connect(svc, empty, empty, empty, empty))) {
            wchar_t folder[280], name[280];
            const wchar_t *slash = wcsrchr(full + 1, L'\\');
            int split_ok = 0;
            if (slash) {
                if ((size_t)(slash - full) < 280 && wcslen(slash + 1) < 280) {
                    wcsncpy_s(folder, 280, full, (size_t)(slash - full));
                    wcscpy_s(name, 280, slash + 1);
                    split_ok = 1;
                }
            } else if (wcslen(full + 1) < 280) {
                wcscpy_s(folder, 280, L"\\");
                wcscpy_s(name, 280, full + 1);
                split_ok = 1;
            }
            if (split_ok) {
                ITaskFolder *tdir = NULL;
                if (SUCCEEDED(ITaskService_GetFolder(svc, folder, &tdir)) && tdir) {
                    IRegisteredTask *reg = NULL;
                    if (SUCCEEDED(ITaskFolder_GetTask(tdir, name, &reg)) && reg) {
                        exists = 1;
                        IRegisteredTask_Release(reg);
                    }
                    ITaskFolder_Release(tdir);
                }
            }
        }
        ITaskService_Release(svc);
    }
    return exists;
}

static int guid_tag(const wchar_t *tag) {
    if (!tag || wcslen(tag) != 38 || tag[0] != L'{' || tag[37] != L'}') return 0;
    for (int i = 1; i < 37; i++) {
        wchar_t c = tag[i];
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (c != L'-') return 0;
        } else if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') ||
                     (c >= L'A' && c <= L'F'))) return 0;
    }
    GUID id;
    return SUCCEEDED(CLSIDFromString(tag, &id));
}

/* Recovery keys live in the original registration hive: prefer HKCU, then HKLM.
   A trace-only stub without the recovery values is ignored. */
static HKEY recovery_hive_for_tag(const wchar_t *tag) {
    if (!guid_tag(tag)) return HKEY_CURRENT_USER;
    const HKEY hives[2] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    wchar_t root[256];
    swprintf(root, 256, BLEEP_RECOVERY_KEY_W L"\\%ls", tag);
    for (int i = 0; i < 2; i++) {
        HKEY key;
        if (!RegOpenKeyExW(hives[i], root, 0, KEY_READ, &key)) {
            DWORD cb = 0;
            int has = !RegQueryValueExW(key, L"BleepOriginalSource", NULL, NULL, NULL, &cb) &&
                      !RegQueryValueExW(key, L"BleepQuarantinePath", NULL, NULL, NULL, &cb);
            RegCloseKey(key);
            if (has) return hives[i];
        }
    }
    return HKEY_CURRENT_USER;
}

/* Delete a stale persisted report value (TraceReport/FindingsReport) under a
   tag root so a later harvest can never read a previous run's manifest.
   No-op when the root does not exist. */
static void clear_report_value(const wchar_t *tag, const wchar_t *vname) {
    HKEY mhive = recovery_hive_for_tag(tag);
    wchar_t root[256];
    swprintf(root, 256, BLEEP_RECOVERY_KEY_W L"\\%ls", tag);
    HKEY rootkey;
    if (!RegOpenKeyExW(mhive, root, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &rootkey)) {
        RegDeleteValueW(rootkey, vname);
        RegCloseKey(rootkey);
    }
}

/* Count==0 apply path: no manifest is written, so the report value is
   cleared (existing) and, for the bleep-clean family only, the whole
   stale tag root from a prior partial run is deleted (Law 9: nothing
   under Recovery\bleep-clean* may persist between operations). GUID
   tags keep their root: it is the quarantine purge/restore record. */
static void clear_stale_count0(const wchar_t *tag, const wchar_t *vname) {
    clear_report_value(tag, vname);
    if (!is_bleep_clean_tag(tag)) return;
    HKEY mhive = recovery_hive_for_tag(tag);
    wchar_t root[256];
    swprintf(root, 256, BLEEP_RECOVERY_KEY_W L"\\%ls", tag);
    delete_reg_tree(mhive, root, 0);
    sweep_empty_bleep_parents(mhive);
}

/* Delete one manifest tag root (per-chunk GUID tags and the bleep-clean
   ephemeral batch tag) at operation end: success, failure, and cancel
   paths alike (Law 9). Refuses quarantine tags (BleepQuarantinePath
   present) so purge/restore records can never be deleted by accident.
   Returns 1 when the root is gone afterwards. */
int bleep_delete_recovery_tag(const wchar_t *tag) {
    if (!valid_tag(tag)) return 0;
    HKEY mhive = recovery_hive_for_tag(tag);
    wchar_t root[256];
    swprintf(root, 256, BLEEP_RECOVERY_KEY_W L"\\%ls", tag);
    HKEY probe;
    if (!RegOpenKeyExW(mhive, root, 0, KEY_READ | KEY_WOW64_64KEY, &probe)) {
        DWORD cb = 0;
        int quarantine = !RegQueryValueExW(probe, L"BleepQuarantinePath", NULL, NULL, NULL, &cb);
        RegCloseKey(probe);
        if (quarantine) return 0;
    }
    if (!delete_reg_tree(mhive, root, 0)) return 0;
    HKEY chk;
    if (!RegOpenKeyExW(mhive, root, 0, KEY_READ | KEY_WOW64_64KEY, &chk)) {
        RegCloseKey(chk);
        return 0;
    }
    if (GetLastError() != ERROR_FILE_NOT_FOUND) return 0;
    sweep_empty_bleep_parents(mhive);
    sweep_empty_bleep_parents(mhive == HKEY_CURRENT_USER ? HKEY_LOCAL_MACHINE
                                                         : HKEY_CURRENT_USER);
    return 1;
}

/* ---------- depth findings cleaner ---------- */

typedef struct {
    HKEY hive;
    wchar_t subkey[TRACE_MAX_PATH];
    wchar_t value[TRACE_MAX_PATH];
    int is_value;
} FindingReg;

static int reg_path_syntax_ok(const wchar_t *sk) {
    if (!sk || !*sk || wcslen(sk) >= TRACE_MAX_PATH) return 0;
    size_t total = wcslen(sk);
    if (sk[0] == L'\\' || sk[total - 1] == L'\\') return 0;
    const wchar_t *p = sk;
    while (*p) {
        const wchar_t *e = wcschr(p, L'\\');
        size_t len = e ? (size_t)(e - p) : wcslen(p);
        if (len == 0 || len >= 256) return 0;
        if (len == 1 && p[0] == L'.') return 0;
        if (len == 2 && p[0] == L'.' && p[1] == L'.') return 0;
        for (size_t i = 0; i < len; i++) {
            wchar_t c = p[i];
            if (c < 0x20 || c == L'/' || c == L'"' || c == L'<' || c == L'>' ||
                c == L'|' || c == L'?' || c == L'*') return 0;
        }
        if (!e) break;
        p = e + 1;
    }
    return 1;
}

static int reg_comp_copy(const wchar_t *sk, int idx, wchar_t *out, size_t cap) {
    const wchar_t *s = sk;
    for (int i = 0; ; i++) {
        const wchar_t *e = wcschr(s, L'\\');
        size_t len = e ? (size_t)(e - s) : wcslen(s);
        if (i == idx) {
            if (len == 0 || len >= cap) return 0;
            wcsncpy_s(out, cap, s, len);
            out[len] = 0;
            return 1;
        }
        if (!e) return 0;
        s = e + 1;
    }
}

static int finding_service_name(const wchar_t *path, wchar_t *out, size_t cap) {
    if (!path || !*path || wcslen(path) >= TRACE_MAX_PATH) return 0;
    static const wchar_t *const svc_prefix = L"HKLM\\SYSTEM\\CurrentControlSet\\Services\\";
    const wchar_t *name = path;
    size_t plen = wcslen(svc_prefix);
    if (!_wcsnicmp(path, svc_prefix, plen)) {
        name = path + plen;
    } else if (!_wcsnicmp(path, L"HKLM\\", 5) || !_wcsnicmp(path, L"HKCU\\", 5) ||
               !_wcsnicmp(path, L"HKCR\\", 5)) {
        return 0;
    }
    if (!*name || wcschr(name, L'\\') || wcschr(name, L'/')) return 0;
    size_t n = wcslen(name);
    if (n >= 256 || n >= cap) return 0;
    for (size_t i = 0; i < n; i++) if (name[i] < 0x20) return 0;
    if (critical_service(name)) return 0;
    wcscpy_s(out, cap, name);
    return 1;
}

static int finding_task_path(const wchar_t *path, wchar_t *out, size_t cap) {
    if (!path || !*path || wcslen(path) >= TRACE_MAX_PATH) return 0;
    static const wchar_t *const task_prefix =
        L"HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Schedule\\TaskCache\\Tree\\";
    size_t plen = wcslen(task_prefix);
    wchar_t task[512];
    if (!_wcsnicmp(path, task_prefix, plen)) {
        const wchar_t *leaf = path + plen;
        if (!*leaf || wcschr(leaf, L'\\') || wcschr(leaf, L'/')) return 0;
        size_t n = wcslen(leaf);
        if (n >= 280) return 0;
        for (size_t i = 0; i < n; i++) if (leaf[i] < 0x20) return 0;
        if (swprintf(task, 512, L"\\%ls", leaf) < 0) return 0;
    } else if (path[0] == L'\\') {
        if (wcslen(path) >= 512) return 0;
        for (const wchar_t *q = path; *q; q++) if (*q < 0x20) return 0;
        wcscpy_s(task, 512, path);
    } else {
        return 0;
    }
    size_t tl = wcslen(task);
    if (tl < 2 || tl >= cap) return 0;
    if (!_wcsnicmp(task, L"\\Microsoft", 10)) return 0;
    wcscpy_s(out, cap, task);
    return 1;
}

/* Guarded registry target for depth findings: key tree, or single value for
   Run/RunOnce and MuiCache entries. Detail text is never trusted for structure. */
static int finding_reg_target(int kind, const wchar_t *path, FindingReg *t) {
    if (!path) return 0;
    HKEY hive = 0;
    const wchar_t *sk = NULL;
    if (!_wcsnicmp(path, L"HKCU\\", 5)) { hive = HKEY_CURRENT_USER; sk = path + 5; }
    else if (!_wcsnicmp(path, L"HKLM\\", 5)) { hive = HKEY_LOCAL_MACHINE; sk = path + 5; }
    else if (!_wcsnicmp(path, L"HKCR\\", 5)) { hive = HKEY_CLASSES_ROOT; sk = path + 5; }
    else return 0;
    if (!reg_path_syntax_ok(sk)) return 0;
    memset(t, 0, sizeof *t);
    t->hive = hive;
    if (hive == HKEY_CLASSES_ROOT) {
        if (sk[0] == L'.') return 0;
        static const wchar_t *const blocked[] = {
            L"CLSID", L"Interface", L"TypeLib", L"AppID", L"Control", L"Installer",
            L"MIME", L"Printers", L"SystemFileAssociations", L"Applications",
            L"Directory", L"Drive", L"Folder", L"AllFilesystemObjects", L"*",
            L"Unknown", L"Local Settings", L"Wow6432Node", L"Software"
        };
        for (size_t i = 0; i < sizeof blocked / sizeof *blocked; i++)
            if (comp_eq(sk, 0, blocked[i])) return 0;
        if (kind == TRACE_APPPATH) return 0;
        wcscpy_s(t->subkey, TRACE_MAX_PATH, sk);
        return 1;
    }
    if (!comp_eq(sk, 0, L"SOFTWARE")) return 0;
    int n = comp_count(sk);
    if (n < 2) return 0;
    int wow = comp_eq(sk, 1, L"WOW6432Node");
    int b = wow ? 2 : 1;
    if (n <= b) return 0;
    static const wchar_t *const muikey =
        L"SOFTWARE\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\Shell\\MuiCache";
    size_t mlen = wcslen(muikey);
    if (!_wcsnicmp(sk, muikey, mlen) && (sk[mlen] == L'\\' || sk[mlen] == 0)) {
        if (sk[mlen] == 0 || !sk[mlen + 1] || kind == TRACE_APPPATH) return 0;
        const wchar_t *val = sk + mlen + 1;
        if (wcslen(val) >= TRACE_MAX_PATH) return 0;
        for (const wchar_t *q = val; *q; q++) if (*q < 0x20) return 0;
        wcscpy_s(t->subkey, TRACE_MAX_PATH, muikey);
        wcscpy_s(t->value, TRACE_MAX_PATH, val);
        t->is_value = 1;
        return 1;
    }
    if (comp_eq(sk, b, BLEEP_DISPLAY_W) || comp_eq(sk, b, L"Windows NT") ||
        comp_eq(sk, b, L"Policies") || comp_eq(sk, b, L"Windows") ||
        comp_eq(sk, b, L"WOW6432Node")) return 0;
    if (comp_eq(sk, b, L"Classes")) {
        if (n != b + 2 || comp_eq(sk, b + 1, L"CLSID")) return 0;
        if (kind == TRACE_APPPATH) return 0;
        wcscpy_s(t->subkey, TRACE_MAX_PATH, sk);
        return 1;
    }
    if (comp_eq(sk, b, L"Microsoft")) {
        if (!comp_eq(sk, b + 1, L"Windows") || !comp_eq(sk, b + 2, L"CurrentVersion"))
            return 0;
        if (comp_eq(sk, b + 3, L"Uninstall")) {
            if (n != b + 5 || kind == TRACE_APPPATH) return 0;
            wcscpy_s(t->subkey, TRACE_MAX_PATH, sk);
            return 1;
        }
        if (comp_eq(sk, b + 3, L"Run") || comp_eq(sk, b + 3, L"RunOnce")) {
            if (n != b + 5 || kind == TRACE_APPPATH) return 0;
            wchar_t val[TRACE_MAX_PATH];
            if (!reg_comp_copy(sk, b + 4, val, TRACE_MAX_PATH)) return 0;
            wchar_t parent[TRACE_MAX_PATH];
            wcscpy_s(parent, TRACE_MAX_PATH, sk);
            wchar_t *slash = wcsrchr(parent, L'\\');
            if (!slash || slash == parent) return 0;
            *slash = 0;
            wcscpy_s(t->subkey, TRACE_MAX_PATH, parent);
            wcscpy_s(t->value, TRACE_MAX_PATH, val);
            t->is_value = 1;
            return 1;
        }
        if (comp_eq(sk, b + 3, L"App Paths")) {
            if (n != b + 5) return 0;
            wchar_t leaf[TRACE_MAX_PATH];
            if (!reg_comp_copy(sk, b + 4, leaf, TRACE_MAX_PATH)) return 0;
            size_t ll = wcslen(leaf);
            if (ll < 5 || _wcsicmp(leaf + ll - 4, L".exe")) return 0;
            wcscpy_s(t->subkey, TRACE_MAX_PATH, sk);
            return 1;
        }
        return 0;
    }
    if (kind == TRACE_APPPATH) return 0;
    wcscpy_s(t->subkey, TRACE_MAX_PATH, sk);
    return 1;
}

static int finding_reg_exists(const FindingReg *t) {
    HKEY key;
    if (RegOpenKeyExW(t->hive, t->subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key)) return 0;
    int exists = 1;
    if (t->is_value) {
        DWORD cb = 0;
        exists = !RegQueryValueExW(key, t->value, NULL, NULL, NULL, &cb);
    }
    RegCloseKey(key);
    return exists;
}

/* 1 = backed up and safe to delete, 0 = key/value already absent, -1 = error. */
static int finding_reg_backup(const FindingReg *t, HKEY manifest, const wchar_t *idx, LONG *err) {
    HKEY src = NULL;
    LONG orc = RegOpenKeyExW(t->hive, t->subkey, 0, KEY_READ | KEY_WOW64_64KEY, &src);
    if (orc) {
        if (orc == ERROR_FILE_NOT_FOUND) return 0;
        *err = orc;
        return -1;
    }
    HKEY bk = NULL;
    DWORD d0 = 0;
    LONG brc = RegCreateKeyExW(manifest, idx, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &bk, &d0);
    if (brc) { RegCloseKey(src); *err = brc; return -1; }
    int backed = 0, absent = 0;
    if (t->is_value) {
        DWORD cb = TRACE_MAX_REG_DATA, type = 0;
        BYTE *data = malloc(TRACE_MAX_REG_DATA);
        LONG qrc = ERROR_NOT_ENOUGH_MEMORY;
        if (data) qrc = RegQueryValueExW(src, t->value, NULL, &type, data, &cb);
        if (qrc == ERROR_SUCCESS) {
            backed = set_sz(bk, L"BleepValueName", t->value) &&
                     set_dword(bk, L"BleepValueType", type) &&
                     !RegSetValueExW(bk, L"BleepValueData", 0, type, data, cb);
            if (!backed) *err = ERROR_WRITE_FAULT;
        } else if (qrc == ERROR_FILE_NOT_FOUND) absent = 1;
        else *err = qrc;
        free(data);
    } else {
        backed = backup_reg_tree(t->hive, t->subkey, bk, 0);
        if (!backed) *err = ERROR_WRITE_FAULT;
    }
    RegCloseKey(bk);
    RegCloseKey(src);
    if (absent) return 0;
    return backed ? 1 : -1;
}

static int finding_reg_delete(const FindingReg *t, int *gone) {
    if (t->is_value) {
        HKEY wk = NULL;
        LONG orc = RegOpenKeyExW(t->hive, t->subkey, 0, KEY_WRITE | KEY_WOW64_64KEY, &wk);
        if (orc) {
            if (orc == ERROR_FILE_NOT_FOUND) { *gone = 1; return 0; }
            return (int)orc;
        }
        LONG drc = RegDeleteValueW(wk, t->value);
        RegCloseKey(wk);
        if (drc == ERROR_SUCCESS) return 0;
        if (drc == ERROR_FILE_NOT_FOUND) { *gone = 1; return 0; }
        return (int)drc;
    }
    if (delete_reg_tree(t->hive, t->subkey, 0)) return 0;
    HKEY chk = NULL;
    LONG crc = RegOpenKeyExW(t->hive, t->subkey, 0, KEY_READ | KEY_WOW64_64KEY, &chk);
    if (crc == ERROR_FILE_NOT_FOUND) { *gone = 1; return 0; }
    if (!crc) RegCloseKey(chk);
    return (int)(crc ? crc : ERROR_ACCESS_DENIED);
}

/* Depth finding line: "KIND\tPATH\tDETAIL\n". KIND accepts 1..7
   (1=shortcut, 2=registry, 3=service, 4=task, 5=folder, 6=file, 7=apppath)
   or the matching FindingKind names. */
static int parse_finding_line(const wchar_t *line, TraceItem *it) {
    const wchar_t *t1 = wcschr(line, L'\t');
    if (!t1) return 0;
    const wchar_t *t2 = wcschr(t1 + 1, L'\t');
    if (!t2) return 0;
    size_t klen = (size_t)(t1 - line);
    if (klen == 0 || klen >= 32) return 0;
    wchar_t kindbuf[32];
    wcsncpy_s(kindbuf, 32, line, klen);
    kindbuf[klen] = 0;
    int kind = 0;
    if (kindbuf[0] >= L'0' && kindbuf[0] <= L'9') {
        for (size_t i = 0; i < klen; i++) {
            if (kindbuf[i] < L'0' || kindbuf[i] > L'9') return 0;
            kind = kind * 10 + (int)(kindbuf[i] - L'0');
            if (kind > 100) return 0;
        }
    } else if (!_wcsicmp(kindbuf, L"shortcut")) kind = TRACE_SHORTCUT;
    else if (!_wcsicmp(kindbuf, L"registry")) kind = TRACE_REGISTRY;
    else if (!_wcsicmp(kindbuf, L"service")) kind = TRACE_SERVICE;
    else if (!_wcsicmp(kindbuf, L"task")) kind = TRACE_TASK;
    else if (!_wcsicmp(kindbuf, L"folder") || !_wcsicmp(kindbuf, L"installdir") ||
             !_wcsicmp(kindbuf, L"install-dir") || !_wcsicmp(kindbuf, L"directory")) kind = TRACE_FOLDER;
    else if (!_wcsicmp(kindbuf, L"file")) kind = TRACE_FILE;
    else if (!_wcsicmp(kindbuf, L"apppath") || !_wcsicmp(kindbuf, L"app-path") ||
             !_wcsicmp(kindbuf, L"app_path")) kind = TRACE_APPPATH;
    else return 0;
    if (kind < TRACE_SHORTCUT || kind > TRACE_APPPATH) return 0;
    size_t plen = (size_t)(t2 - (t1 + 1));
    if (plen < 1 || plen >= TRACE_MAX_PATH) return 0;
    const wchar_t *detail = t2 + 1;
    size_t dlen = wcslen(detail);
    while (dlen && (detail[dlen - 1] == L'\r' || detail[dlen - 1] == L'\n')) dlen--;
    if (dlen >= TRACE_MAX_DETAIL) dlen = TRACE_MAX_DETAIL - 1;
    memset(it, 0, sizeof *it);
    it->kind = kind;
    it->conf = 0;
    wcsncpy_s(it->path, TRACE_MAX_PATH, t1 + 1, plen);
    it->path[plen] = 0;
    if (wcspbrk(it->path, L"\t\r\n")) return 0;
    wcsncpy_s(it->detail, TRACE_MAX_DETAIL, detail, dlen);
    it->detail[dlen] = 0;
    sanitize_detail(it->detail, TRACE_MAX_DETAIL);
    return 1;
}

int bleep_clean_trace(const wchar_t *report, const wchar_t *tag, int apply) {
    if (!report || !valid_tag(tag) || (apply != 0 && apply != 1)) return -1;
    TraceItem *items = calloc(TRACE_MAX_ITEMS, sizeof(TraceItem));
    if (!items) { if (apply == 1) clear_report_value(tag, L"TraceReport"); return -3; }
    int n = 0;
    const wchar_t *p = report;
    while (*p && n < TRACE_MAX_ITEMS) {
        const wchar_t *e = wcschr(p, L'\n');
        size_t len = e ? (size_t)(e - p) : wcslen(p);
        wchar_t line[TRACE_MAX_PATH + TRACE_MAX_DETAIL];
        if (len > 0 && len < TRACE_MAX_PATH + TRACE_MAX_DETAIL - 1) {
            wcsncpy_s(line, TRACE_MAX_PATH + TRACE_MAX_DETAIL, p, len);
            line[len] = 0;
            TraceItem it;
            if (parse_line(line, &it)) items[n++] = it;
        }
        if (!e) break;
        p = e + 1;
    }

    /* Structural guard: discard any unchecked/unsafe line. */
    int eligible = 0;
    for (int i = 0; i < n; i++) {
        TraceItem *it = &items[i];
        int ok = 0;
        if (it->kind == TRACE_REGISTRY || it->kind == TRACE_APPPATH) {
            HKEY hive; const wchar_t *sk; wchar_t value[256];
            ok = reg_guard_ok(it->kind, it->path, it->detail, &hive, &sk,
                              value, 256);
        } else if (it->kind == TRACE_SERVICE) {
            ok = wcslen(it->path) < 256 && !wcschr(it->path, L'\\') &&
                 !critical_service(it->path);
        } else if (it->kind == TRACE_TASK) {
            ok = it->path[0] == L'\\' && wcslen(it->path) < 512 &&
                 _wcsnicmp(it->path, L"\\Microsoft", 10);
        } else {
            ok = item_guard_ok(it->kind, it->path, it->detail);
        }
        if (ok) items[eligible++] = *it;
    }
    /* Compact in place so items[0..eligible) are all guard-passing. */
    /* (The loop above already compacts into the prefix.) */

    int com = co_init();
    if (com < 0) { free(items); if (apply == 1) clear_report_value(tag, L"TraceReport"); return -3; }

    /* Existence check for dry-run and apply. */
    int count = 0;
    for (int i = 0; i < eligible; i++) {
        TraceItem *it = &items[i];
        int exists = 0;
        if (it->kind == TRACE_REGISTRY || it->kind == TRACE_APPPATH) {
            HKEY hive; const wchar_t *sk; wchar_t value[256];
            if (reg_guard_ok(it->kind, it->path, it->detail, &hive, &sk, value, 256)) {
                HKEY key;
                if (!RegOpenKeyExW(hive, sk, 0, KEY_READ | KEY_WOW64_64KEY, &key)) {
                    DWORD cb = 0;
                    exists = value[0] ? !RegQueryValueExW(key, value, NULL, NULL, NULL, &cb)
                                      : 1;
                    RegCloseKey(key);
                }
            }
        } else if (it->kind == TRACE_SHORTCUT || it->kind == TRACE_FILE ||
                   it->kind == TRACE_FOLDER) {
            wchar_t final[TRACE_MAX_PATH];
            if (item_guard_ok(it->kind, it->path, it->detail) &&
                verified_path(it->path, it->kind == TRACE_FOLDER, final, TRACE_MAX_PATH))
                exists = 1;
        } else if (it->kind == TRACE_SERVICE) {
            exists = service_exists(it->path);
        } else if (it->kind == TRACE_TASK) {
            exists = task_exists(it->path);
        }
        if (exists) count++;
    }
    if (!apply || count == 0) {
        free(items);
        if (com) CoUninitialize();
        if (apply == 1) clear_stale_count0(tag, L"TraceReport");
        return count;
    }

    /* Recovery manifest in the same hive as the recovery key (HKCU or HKLM). */
    HKEY mhive = recovery_hive_for_tag(tag);
    wchar_t root[256], tracekey[280];
    swprintf(root, 256, BLEEP_RECOVERY_KEY_W L"\\%ls", tag);
    swprintf(tracekey, 280, L"%ls\\Trace", root);
    HKEY manifest;
    DWORD disp = 0;
    if (RegCreateKeyExW(mhive, tracekey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &manifest, &disp)) {
        /* No manifest was written; do not leave the partially created
           key chain behind (Law 9). Root delete fails harmlessly when a
           sibling manifest still lives under the tag root. */
        delete_reg_tree(mhive, tracekey, 0);
        RegDeleteKeyExW(mhive, root, KEY_WOW64_64KEY, 0);
        sweep_empty_bleep_parents(mhive);
        free(items);
        if (com) CoUninitialize();
        return -2;
    }
    /* A reopened manifest (shared bleep-clean tag, reused GUID tag) must not
       keep stale PathNNNN values or %04d backup subkeys from earlier runs. */
    wipe_manifest_contents(mhive, manifest, tracekey);
    HKEY rootkey;
    if (RegOpenKeyExW(mhive, root, 0, KEY_READ | KEY_WRITE, &rootkey)) {
        RegCloseKey(manifest);
        delete_reg_tree(mhive, tracekey, 0);
        RegDeleteKeyExW(mhive, root, KEY_WOW64_64KEY, 0);
        sweep_empty_bleep_parents(mhive);
        free(items);
        if (com) CoUninitialize();
        return -2;
    }
    set_sz(rootkey, L"BleepTraceTag", tag);
    set_dword(rootkey, L"Count", (DWORD)count);
    /* No stale report may survive into this run (summary alloc failure
       below must read as "no manifest", never as the previous run's). */
    RegDeleteValueW(rootkey, L"TraceReport");

    TextBuf summary = { NULL, 0, 0 };
    int removed = 0, failed = 0;
    /* Two passes: vendor-folder items (empty shortcut parents) run last,
       after the shortcuts inside them have been cleaned. The vendor pass
       runs in reverse report order so a nested vendor folder (later in
       the path-sorted report) empties before its parent. */
    for (int pass = 0; pass < 2; pass++) {
    for (int ii = 0; ii < eligible; ii++) {
        int i = (pass == 1) ? (eligible - 1 - ii) : ii;
        TraceItem *it = &items[i];
        int vendor = (it->kind == TRACE_FOLDER && it->detail && !_wcsicmp(it->detail, L"vendor-folder"));
        if ((pass == 1) != vendor) continue;
        wchar_t idx[32], status[32], err[32];
        swprintf(idx, 32, L"%04d", i);
        swprintf(status, 32, L"Status%04d", i);
        swprintf(err, 32, L"Error%04d", i);
        int ok = 0, gone = 0, ec = 0;
        HKEY hive = 0; const wchar_t *sk = NULL; wchar_t value[256] = { 0 };

        if (it->kind == TRACE_REGISTRY || it->kind == TRACE_APPPATH) {
            if (!reg_guard_ok(it->kind, it->path, it->detail, &hive, &sk, value, 256)) {
                ec = ERROR_ACCESS_DENIED;
            } else {
                HKEY src = NULL;
                LONG orc = RegOpenKeyExW(hive, sk, 0, KEY_READ | KEY_WOW64_64KEY, &src);
                if (orc) {
                    if (orc == ERROR_FILE_NOT_FOUND) { gone = 1; ec = 0; }
                    else ec = (int)orc;
                } else {
                    /* Backup must succeed before any value or key is deleted. */
                    HKEY bk = NULL;
                    DWORD d0 = 0;
                    int backed = 0, absent = 0;
                    LONG brc = RegCreateKeyExW(manifest, idx, 0, NULL, 0, KEY_READ | KEY_WRITE,
                                               NULL, &bk, &d0);
                    if (!brc) {
                        if (value[0]) {
                            DWORD cb = TRACE_MAX_REG_DATA, type = 0;
                            BYTE *data = malloc(TRACE_MAX_REG_DATA);
                            LONG qrc = ERROR_NOT_ENOUGH_MEMORY;
                            if (data) qrc = RegQueryValueExW(src, value, NULL, &type, data, &cb);
                            if (qrc == ERROR_SUCCESS) {
                                backed = set_sz(bk, L"BleepValueName", value) &&
                                         set_dword(bk, L"BleepValueType", type) &&
                                         !RegSetValueExW(bk, L"BleepValueData", 0, type, data, cb);
                            } else if (qrc == ERROR_FILE_NOT_FOUND) absent = 1;
                            else ec = (int)qrc;
                            free(data);
                        } else {
                            backed = backup_reg_tree(hive, sk, bk, 0);
                            if (!backed) ec = ERROR_WRITE_FAULT;
                        }
                        RegCloseKey(bk);
                    } else {
                        ec = (int)brc;
                    }
                    RegCloseKey(src);
                    if (absent) { gone = 1; ec = 0; }
                    else if (!backed) {
                        if (ec == 0) ec = ERROR_WRITE_FAULT;
                    } else if (value[0]) {
                        HKEY wk;
                        if (!RegOpenKeyExW(hive, sk, 0, KEY_WRITE | KEY_WOW64_64KEY, &wk)) {
                            LONG drc = RegDeleteValueW(wk, value);
                            if (drc == ERROR_SUCCESS) ok = 1;
                            else if (drc == ERROR_FILE_NOT_FOUND) { ec = 0; gone = 1; }
                            else ec = (int)drc;
                            RegCloseKey(wk);
                        } else {
                            LONG e2 = GetLastError();
                            if (e2 == ERROR_FILE_NOT_FOUND) { ec = 0; gone = 1; }
                            else ec = (int)e2;
                        }
                    } else {
                        ok = delete_reg_tree(hive, sk, 0);
                        if (!ok) {
                            HKEY chk;
                            LONG crc = RegOpenKeyExW(hive, sk, 0, KEY_READ | KEY_WOW64_64KEY, &chk);
                            if (crc == ERROR_FILE_NOT_FOUND) { gone = 1; ec = 0; }
                            else {
                                if (!crc) RegCloseKey(chk);
                                ec = (int)(crc ? crc : ERROR_ACCESS_DENIED);
                            }
                        }
                    }
                }
            }
        } else if (it->kind == TRACE_SHORTCUT || it->kind == TRACE_FOLDER || it->kind == TRACE_FILE) {
            if (!item_guard_ok(it->kind, it->path, it->detail)) {
                ec = ERROR_ACCESS_DENIED;
            } else if (GetFileAttributesW(it->path) == INVALID_FILE_ATTRIBUTES) {
                gone = 1; ec = 0;
            } else {
                /* Mirror bleep_clean_findings: re-verify the item (type +
                   final path, no reparse) and re-guard on the final path
                   before cleaning anything. */
                wchar_t final[TRACE_MAX_PATH];
                if (!verified_path(it->path, it->kind == TRACE_FOLDER, final, TRACE_MAX_PATH) ||
                    !item_guard_ok(it->kind, final, it->detail)) {
                    ec = ERROR_ACCESS_DENIED;
                } else {
                    ec = clean_path_item(it->kind, it->detail, final);
                    if (ec == 0) ok = 1;
                    else if (GetFileAttributesW(final) == INVALID_FILE_ATTRIBUTES) { gone = 1; ec = 0; }
                }
            }
        } else if (it->kind == TRACE_SERVICE) {
            ec = delete_service(it->path);
            if (ec == 0 || ec == ERROR_SERVICE_DOES_NOT_EXIST) { ok = 1; ec = 0; }
        } else if (it->kind == TRACE_TASK) {
            ec = delete_task(it->path);
            if (ec == 0) ok = 1;
        }
        if (ok || gone) removed++; else failed++;
        set_dword(manifest, status, 1);
        set_dword(manifest, err, (DWORD)ec);
        wchar_t kname[32];
        swprintf(kname, 32, L"Kind%04d", i); set_sz(manifest, kname, kind_label(it->kind));
        swprintf(kname, 32, L"Path%04d", i); set_sz(manifest, kname, it->path);
        swprintf(kname, 32, L"Detail%04d", i); set_sz(manifest, kname, it->detail);
        swprintf(kname, 32, L"Disposition%04d", i); set_sz(manifest, kname, disp_ok(ok, gone, it->kind));

        /* Persisted per-item disposition report. */
        wchar_t dline[TRACE_MAX_PATH + TRACE_MAX_DETAIL + 128];
        swprintf(dline, TRACE_MAX_PATH + TRACE_MAX_DETAIL + 128,
                 L"%d\t%d\t%ls\t%ls\t%ld\n", it->kind, it->conf, it->path,
                 disp_ok(ok, gone, it->kind), (long)ec);
        if (!summary.buf) {
            summary.buf = calloc(TRACE_MAX_CHARS, sizeof(wchar_t));
            if (summary.buf) { summary.cap = TRACE_MAX_CHARS; }
        }
        if (summary.buf) tb_add(&summary, dline);
    }
    }
    int summary_ok = summary.buf != NULL;
    if (summary.buf) {
        set_sz(rootkey, L"TraceReport", summary.buf);
        free(summary.buf);
    }
    RegCloseKey(rootkey);
    RegCloseKey(manifest);
    finish_bleepclean_manifest(mhive, root, tracekey, tag, L"Findings", failed, count);
    free(items);
    if (com) CoUninitialize();
    /* A missing summary would harvest as an empty (clean) manifest;
       surface it as the memory error instead of false success. */
    if (failed > 0 && !summary_ok) return -3;
    return removed;
}

/* Clean checked depth findings. Each report line is "KIND\tPATH\tDETAIL\n"
   where KIND is 1=shortcut, 2=registry, 3=service, 4=task, 5=folder, 6=file,
   7=apppath (or the matching FindingKind name). Returns the removed/eligible
   count, or negative on error (-1 invalid args, -2 manifest, -3 COM/memory).
   Registry entries are backed up under Bleep\Recovery\<tag>\Findings first. */
int bleep_clean_findings(const wchar_t *report, const wchar_t *tag, int apply) {
    if (!report || !valid_tag(tag) || (apply != 0 && apply != 1)) return -1;
    TraceItem *items = calloc(TRACE_MAX_ITEMS, sizeof(TraceItem));
    if (!items) { if (apply == 1) clear_report_value(tag, L"FindingsReport"); return -3; }
    int n = 0;
    const wchar_t *p = report;
    while (*p && n < TRACE_MAX_ITEMS) {
        const wchar_t *e = wcschr(p, L'\n');
        size_t len = e ? (size_t)(e - p) : wcslen(p);
        wchar_t line[TRACE_MAX_PATH + TRACE_MAX_DETAIL];
        if (len > 0 && len < TRACE_MAX_PATH + TRACE_MAX_DETAIL - 1) {
            wcsncpy_s(line, TRACE_MAX_PATH + TRACE_MAX_DETAIL, p, len);
            line[len] = 0;
            TraceItem it;
            if (parse_finding_line(line, &it)) items[n++] = it;
        }
        if (!e) break;
        p = e + 1;
    }

    /* Structural guard: discard any unchecked/unsafe line. */
    int eligible = 0;
    for (int i = 0; i < n; i++) {
        TraceItem *it = &items[i];
        int ok = 0;
        if (it->kind == TRACE_SHORTCUT || it->kind == TRACE_FOLDER || it->kind == TRACE_FILE) {
            ok = item_guard_ok(it->kind, it->path, it->detail);
        } else if (it->kind == TRACE_REGISTRY || it->kind == TRACE_APPPATH) {
            FindingReg t;
            ok = finding_reg_target(it->kind, it->path, &t);
        } else if (it->kind == TRACE_SERVICE) {
            wchar_t name[256];
            ok = finding_service_name(it->path, name, 256);
        } else if (it->kind == TRACE_TASK) {
            wchar_t task[512];
            ok = finding_task_path(it->path, task, 512);
        }
        if (ok) {
            int dup = 0;
            for (int j = 0; j < eligible; j++) {
                if (items[j].kind == it->kind && !_wcsicmp(items[j].path, it->path)) { dup = 1; break; }
            }
            if (!dup) items[eligible++] = *it;
        }
    }

    int com = co_init();
    if (com < 0) { free(items); if (apply == 1) clear_report_value(tag, L"FindingsReport"); return -3; }

    /* Existence check for dry-run and apply. */
    int count = 0;
    for (int i = 0; i < eligible; i++) {
        TraceItem *it = &items[i];
        int exists = 0;
        if (it->kind == TRACE_REGISTRY || it->kind == TRACE_APPPATH) {
            FindingReg t;
            if (finding_reg_target(it->kind, it->path, &t)) exists = finding_reg_exists(&t);
        } else if (it->kind == TRACE_SHORTCUT || it->kind == TRACE_FOLDER || it->kind == TRACE_FILE) {
            wchar_t final[TRACE_MAX_PATH];
            if (item_guard_ok(it->kind, it->path, it->detail) &&
                verified_path(it->path, it->kind == TRACE_FOLDER, final, TRACE_MAX_PATH))
                exists = 1;
        } else if (it->kind == TRACE_SERVICE) {
            wchar_t name[256];
            if (finding_service_name(it->path, name, 256) && service_exists(name)) exists = 1;
        } else if (it->kind == TRACE_TASK) {
            wchar_t task[512];
            if (finding_task_path(it->path, task, 512) && task_exists(task)) exists = 1;
        }
        if (exists) count++;
    }
    if (!apply || count == 0) {
        free(items);
        if (com) CoUninitialize();
        if (apply == 1) clear_stale_count0(tag, L"FindingsReport");
        return count;
    }

    /* Recovery manifest in the same hive as the recovery key (HKCU or HKLM). */
    HKEY mhive = recovery_hive_for_tag(tag);
    wchar_t root[256], findkey[280];
    swprintf(root, 256, BLEEP_RECOVERY_KEY_W L"\\%ls", tag);
    swprintf(findkey, 280, L"%ls\\Findings", root);
    HKEY manifest;
    DWORD disp = 0;
    if (RegCreateKeyExW(mhive, findkey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &manifest, &disp)) {
        delete_reg_tree(mhive, findkey, 0);
        RegDeleteKeyExW(mhive, root, KEY_WOW64_64KEY, 0);
        sweep_empty_bleep_parents(mhive);
        free(items);
        if (com) CoUninitialize();
        return -2;
    }
    wipe_manifest_contents(mhive, manifest, findkey);
    HKEY rootkey;
    if (RegOpenKeyExW(mhive, root, 0, KEY_READ | KEY_WRITE, &rootkey)) {
        RegCloseKey(manifest);
        delete_reg_tree(mhive, findkey, 0);
        RegDeleteKeyExW(mhive, root, KEY_WOW64_64KEY, 0);
        sweep_empty_bleep_parents(mhive);
        free(items);
        if (com) CoUninitialize();
        return -2;
    }
    set_sz(rootkey, L"BleepFindingsTag", tag);
    set_dword(rootkey, L"FindingsCount", (DWORD)count);
    RegDeleteValueW(rootkey, L"FindingsReport");

    TextBuf summary = { NULL, 0, 0 };
    int removed = 0, failed = 0;
    /* Two passes: vendor-folder items run last, in reverse report order
       for nested folders (see bleep_clean_trace). */
    for (int pass = 0; pass < 2; pass++) {
    for (int ii = 0; ii < eligible; ii++) {
        int i = (pass == 1) ? (eligible - 1 - ii) : ii;
        TraceItem *it = &items[i];
        int vendor = (it->kind == TRACE_FOLDER && it->detail && !_wcsicmp(it->detail, L"vendor-folder"));
        if ((pass == 1) != vendor) continue;
        wchar_t idx[32], status[32], err[32];
        swprintf(idx, 32, L"%04d", i);
        swprintf(status, 32, L"Status%04d", i);
        swprintf(err, 32, L"Error%04d", i);
        int ok = 0, gone = 0, ec = 0;

        if (it->kind == TRACE_REGISTRY || it->kind == TRACE_APPPATH) {
            FindingReg t;
            if (!finding_reg_target(it->kind, it->path, &t)) {
                ec = ERROR_ACCESS_DENIED;
            } else {
                LONG lec = 0;
                int br = finding_reg_backup(&t, manifest, idx, &lec);
                if (br == 0) { gone = 1; ec = 0; }
                else if (br < 0) { ec = lec ? (int)lec : ERROR_WRITE_FAULT; }
                else {
                    int dgone = 0;
                    int drc = finding_reg_delete(&t, &dgone);
                    if (drc == 0) { if (dgone) gone = 1; else ok = 1; }
                    else ec = drc;
                }
            }
        } else if (it->kind == TRACE_SHORTCUT || it->kind == TRACE_FOLDER || it->kind == TRACE_FILE) {
            if (!item_guard_ok(it->kind, it->path, it->detail)) {
                ec = ERROR_ACCESS_DENIED;
            } else if (GetFileAttributesW(it->path) == INVALID_FILE_ATTRIBUTES) {
                gone = 1; ec = 0;
            } else {
                wchar_t final[TRACE_MAX_PATH];
                if (!verified_path(it->path, it->kind == TRACE_FOLDER, final, TRACE_MAX_PATH) ||
                    !item_guard_ok(it->kind, final, it->detail)) {
                    ec = ERROR_ACCESS_DENIED;
                } else {
                    ec = clean_path_item(it->kind, it->detail, final);
                    if (ec == 0) ok = 1;
                    else if (GetFileAttributesW(final) == INVALID_FILE_ATTRIBUTES) { gone = 1; ec = 0; }
                }
            }
        } else if (it->kind == TRACE_SERVICE) {
            wchar_t name[256];
            if (!finding_service_name(it->path, name, 256)) ec = ERROR_ACCESS_DENIED;
            else {
                ec = delete_service(name);
                if (ec == 0 || ec == ERROR_SERVICE_DOES_NOT_EXIST) { ok = 1; ec = 0; }
            }
        } else if (it->kind == TRACE_TASK) {
            wchar_t task[512];
            if (!finding_task_path(it->path, task, 512)) ec = ERROR_ACCESS_DENIED;
            else {
                ec = delete_task(task);
                if (ec == 0) ok = 1;
            }
        }
        if (ok || gone) removed++; else failed++;
        set_dword(manifest, status, 1);
        set_dword(manifest, err, (DWORD)ec);
        wchar_t kname[32];
        swprintf(kname, 32, L"Kind%04d", i); set_sz(manifest, kname, kind_label(it->kind));
        swprintf(kname, 32, L"Path%04d", i); set_sz(manifest, kname, it->path);
        swprintf(kname, 32, L"Detail%04d", i); set_sz(manifest, kname, it->detail);
        swprintf(kname, 32, L"Disposition%04d", i); set_sz(manifest, kname, disp_ok(ok, gone, it->kind));

        wchar_t dline[TRACE_MAX_PATH + TRACE_MAX_DETAIL + 128];
        swprintf(dline, TRACE_MAX_PATH + TRACE_MAX_DETAIL + 128,
                 L"%d\t%ls\t%ls\t%ld\n", it->kind, it->path,
                 disp_ok(ok, gone, it->kind), (long)ec);
        if (!summary.buf) {
            summary.buf = calloc(TRACE_MAX_CHARS, sizeof(wchar_t));
            if (summary.buf) { summary.cap = TRACE_MAX_CHARS; }
        }
        if (summary.buf) tb_add(&summary, dline);
    }
    }
    int summary_ok = summary.buf != NULL;
    if (summary.buf) {
        set_sz(rootkey, L"FindingsReport", summary.buf);
        free(summary.buf);
    }
    RegCloseKey(rootkey);
    RegCloseKey(manifest);
    finish_bleepclean_manifest(mhive, root, findkey, tag, L"Trace", failed, count);
    free(items);
    if (com) CoUninitialize();
    /* A missing summary would harvest as an empty (clean) manifest;
       surface it as the memory error instead of false success. */
    if (failed > 0 && !summary_ok) return -3;
    return removed;
}