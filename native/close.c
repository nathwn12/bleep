/* close.c -- Bleep application blocker discovery and closure (Win32, UTF-16).
 *
 * Exported symbols:
 *   int bleep_blockers(const wchar_t *folder, int apply);
 *   int bleep_blockers_report(const wchar_t *folder, wchar_t *out, DWORD cap);
 *
 * apply == 0: enumerate only; return matched windows + processes + services + tasks.
 * apply == 1: request WM_CLOSE on matched windows and SERVICE_CONTROL_STOP on
 *             matched services; return (actions << 8) | flags where actions is
 *             the number of successful signals and flags are:
 *               0x01 windows signalled, 0x02 services signalled,
 *               0x04 processes terminated, 0x08 services deleted,
 *               0x10 tasks deleted.
 * apply == 2: additionally terminate still-running matched processes and delete
 *             matched services and tasks (explicit caller opt-in).
 * apply == 3: signal windows and stop+delete matched services only; plain
 *             processes are left running (force-quarantine service clearing).
 *
 * Errors: -1 invalid or protected folder / arguments, -2 access denied,
 *         -3 enumeration or COM/API failure. Never force-kills at apply < 2,
 *         never deletes services/tasks at apply < 2, no dialogs, no shell
 *         interpreter, no persistence. The calling process is excluded from
 *         matches so it cannot close or terminate itself.
 *
 * Link libs: kernel32 user32 advapi32 shlwapi ole32 oleaut32 taskschd
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsvc.h>
#include <taskschd.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <ole2.h>
#include <oleauto.h>
#include <stdint.h>
#include <wchar.h>

#include "../generated/identity.h"

#define BLEEP_MAX_PATH      1024
#define BLEEP_MAX_TASKS     200
#define BLEEP_MAX_DEPTH     3
#define BLEEP_MAX_SERVICES  4096

#define BLEEP_F_WINDOWS     0x01u
#define BLEEP_F_SERVICES    0x02u
#define BLEEP_F_PROCESSES   0x04u
#define BLEEP_F_DEL_SVCS    0x08u
#define BLEEP_F_DEL_TASKS   0x10u

typedef struct {
    HWND hwnd;
    DWORD pid;
    WCHAR title[256];
} WinItem;

typedef struct {
    DWORD pid;
    WCHAR path[BLEEP_MAX_PATH];
} ProcItem;

typedef struct {
    WCHAR name[256];
    WCHAR display[256];
    WCHAR path[BLEEP_MAX_PATH];
} SvcItem;

typedef struct {
    WCHAR folder[280];
    WCHAR name[280];
    WCHAR path[BLEEP_MAX_PATH];
} TaskItem;

typedef struct {
    ITaskService *sched;
    BOOL com_init;
    /* TRUE only after the COM root folder was reached and scanned. Task
       deletion is gated on this; the registry fallback sets it FALSE. */
    BOOL com_ok;
} TaskCom;

typedef struct {
    WCHAR root[BLEEP_MAX_PATH];
    WinItem *wins;
    int nwins, capwins;
    ProcItem *procs;
    int nprocs, capprocs;
    SvcItem *svcs;
    int nsvcs, capsvcs;
    TaskItem *tasks;
    int ntasks, captasks;
    int denied;
    int failed;
    int apply_delete;
} Inventory;

typedef struct {
    WCHAR *buf;
    DWORD cap;
    DWORD len;
} TextBuf;

/* ---------- path primitives ---------- */

static BOOL drive_abs(const WCHAR *p) {
    if (!p) return FALSE;
    BOOL letter = (p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z');
    return letter && p[1] == L':' && p[2] == L'\\';
}

static void strip_trailing(WCHAR *p) {
    size_t n = wcslen(p);
    while (n > 3 && p[n - 1] == L'\\') p[--n] = 0;
}

static BOOL clean_syntax(const WCHAR *p) {
    if (!drive_abs(p)) return FALSE;
    for (const WCHAR *q = p; *q; ++q) {
        if (*q < 32 || *q == L'"' || *q == L'<' || *q == L'>' ||
            *q == L'|' || *q == L'*' || *q == L'?' || *q == L'/') return FALSE;
        if (q[0] == L'.' && q[1] == L'.' && (q[2] == L'\\' || q[2] == 0)) return FALSE;
    }
    return TRUE;
}

static BOOL under(const WCHAR *path, const WCHAR *base, BOOL allow_equal) {
    size_t n = wcslen(base);
    if (!n || _wcsnicmp(path, base, n)) return FALSE;
    if (path[n] == L'\\') return TRUE;
    return allow_equal && path[n] == 0;
}

static BOOL reparse_ancestor(const WCHAR *p) {
    WCHAR buf[BLEEP_MAX_PATH];
    size_t n = wcslen(p);
    if (n >= BLEEP_MAX_PATH) return TRUE;
    memcpy(buf, p, (n + 1) * sizeof(WCHAR));
    strip_trailing(buf);
    for (WCHAR *q = buf + 3; *q; ) {
        WCHAR *slash = wcschr(q, L'\\');
        if (slash) *slash = 0;
        DWORD a = GetFileAttributesW(buf);
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) return TRUE;
        if (!slash) break;
        *slash = L'\\';
        q = slash + 1;
    }
    return FALSE;
}

/* Opens without traversing the final reparse point, resolves the canonical
 * path, and rejects any mismatch between the input and the resolved path. */
static BOOL canonical_handle(const WCHAR *path, BOOL dir, WCHAR *out, DWORD cap) {
    DWORD a = GetFileAttributesW(path);
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !!(a & FILE_ATTRIBUTE_DIRECTORY) != dir) return FALSE;
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    WCHAR tmp[BLEEP_MAX_PATH + 8];
    DWORD n = GetFinalPathNameByHandleW(h, tmp, BLEEP_MAX_PATH + 8, FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= BLEEP_MAX_PATH + 8) return FALSE;
    const WCHAR *src = tmp;
    if (!wcsncmp(tmp, L"\\\\?\\", 4)) src = tmp + 4;
    if (!drive_abs(src)) return FALSE;
    WCHAR norm[BLEEP_MAX_PATH], cmp[BLEEP_MAX_PATH];
    if (!GetFullPathNameW(path, BLEEP_MAX_PATH, norm, NULL)) return FALSE;
    strip_trailing(norm);
    if (wcslen(src) >= BLEEP_MAX_PATH) return FALSE;
    wcscpy_s(cmp, BLEEP_MAX_PATH, src);
    strip_trailing(cmp);
    if (_wcsicmp(norm, cmp)) return FALSE;
    if (wcslen(src) >= cap) return FALSE;
    wcscpy_s(out, cap, src);
    strip_trailing(out);
    return TRUE;
}

static BOOL canonical_file_under(const WCHAR *path, const WCHAR *root,
                                 WCHAR *out, DWORD cap) {
    WCHAR norm[BLEEP_MAX_PATH];
    if (!GetFullPathNameW(path, BLEEP_MAX_PATH, norm, NULL)) return FALSE;
    if (!clean_syntax(norm) || reparse_ancestor(norm)) return FALSE;
    if (!canonical_handle(norm, FALSE, out, cap)) return FALSE;
    return under(out, root, FALSE);
}

static BOOL exe_from_cmd(const WCHAR *cmd, WCHAR *out, DWORD cap) {
    while (*cmd == L' ' || *cmd == L'\t') ++cmd;
    WCHAR raw[BLEEP_MAX_PATH];
    if (*cmd == L'"') {
        const WCHAR *end = wcschr(cmd + 1, L'"');
        if (!end) return FALSE;
        size_t n = (size_t)(end - cmd - 1);
        if (!n || n >= BLEEP_MAX_PATH) return FALSE;
        wcsncpy_s(raw, BLEEP_MAX_PATH, cmd + 1, n);
    } else {
        const WCHAR *end = cmd;
        while (*end && *end != L' ' && *end != L'\t') ++end;
        size_t n = (size_t)(end - cmd);
        if (!n || n >= BLEEP_MAX_PATH) return FALSE;
        wcsncpy_s(raw, BLEEP_MAX_PATH, cmd, n);
    }
    if (wcschr(raw, L'%')) {
        WCHAR exp[BLEEP_MAX_PATH];
        DWORD n = ExpandEnvironmentStringsW(raw, exp, BLEEP_MAX_PATH);
        if (!n || n >= BLEEP_MAX_PATH) return FALSE;
        wcscpy_s(raw, BLEEP_MAX_PATH, exp);
    }
    if (!drive_abs(raw)) return FALSE;
    if (wcslen(raw) >= cap) return FALSE;
    wcscpy_s(out, cap, raw);
    return TRUE;
}

static void add_protected(WCHAR roots[][BLEEP_MAX_PATH], int *n, const WCHAR *p) {
    WCHAR can[BLEEP_MAX_PATH];
    if (*n >= 8 || !p || !clean_syntax(p)) return;
    if (canonical_handle(p, TRUE, can, BLEEP_MAX_PATH))
        wcscpy_s(roots[(*n)++], BLEEP_MAX_PATH, can);
}

static void add_protected_env(WCHAR roots[][BLEEP_MAX_PATH], int *n,
                              const WCHAR *var, const WCHAR *child) {
    WCHAR base[BLEEP_MAX_PATH];
    DWORD len = GetEnvironmentVariableW(var, base, BLEEP_MAX_PATH);
    if (!len || len >= BLEEP_MAX_PATH) return;
    size_t blen = wcslen(base);
    if (blen + wcslen(child) + 2 >= BLEEP_MAX_PATH) return;
    if (base[blen - 1] != L'\\') wcscat_s(base, BLEEP_MAX_PATH, L"\\");
    wcscat_s(base, BLEEP_MAX_PATH, child);
    add_protected(roots, n, base);
}

static int validate_folder(const WCHAR *folder, WCHAR *root, DWORD cap) {
    WCHAR norm[BLEEP_MAX_PATH];
    if (!folder || !root || !cap || !GetFullPathNameW(folder, BLEEP_MAX_PATH, norm, NULL))
        return -1;
    if (!clean_syntax(norm)) return -1;
    strip_trailing(norm);
    if (wcslen(norm) <= 3 || reparse_ancestor(norm)) return -1;
    if (!canonical_handle(norm, TRUE, root, cap)) return -1;

    WCHAR prot[8][BLEEP_MAX_PATH];
    int np = 0;
    WCHAR win[MAX_PATH];
    if (GetWindowsDirectoryW(win, MAX_PATH) && win[0])
        add_protected(prot, &np, win);
    add_protected_env(prot, &np, L"ProgramFiles", L"Common Files");
    add_protected_env(prot, &np, L"ProgramFiles(x86)", L"Common Files");
    add_protected_env(prot, &np, L"ProgramData", L"Microsoft");
    for (int i = 0; i < np; ++i)
        if (under(root, prot[i], TRUE)) return -1;
    return 0;
}

/* ---------- inventory ---------- */

static BOOL ensure(void **arr, int *cap, int need, size_t elem) {
    if (need <= *cap) return TRUE;
    int nc = *cap ? *cap * 2 : 16;
    if (nc < need) nc = need;
    void *p = realloc(*arr, (size_t)nc * elem);
    if (!p) return FALSE;
    *arr = p;
    *cap = nc;
    return TRUE;
}

static BOOL pid_path(DWORD pid, WCHAR *out, DWORD cap) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) return FALSE;
    DWORD n = cap;
    BOOL ok = QueryFullProcessImageNameW(h, 0, out, &n);
    CloseHandle(h);
    return ok;
}

static BOOL pid_under(Inventory *inv, DWORD pid, WCHAR *canonical) {
    WCHAR raw[BLEEP_MAX_PATH];
    if (!pid || pid == 4 || pid == GetCurrentProcessId()) return FALSE;
    if (!pid_path(pid, raw, BLEEP_MAX_PATH)) return FALSE;
    return canonical_file_under(raw, inv->root, canonical, BLEEP_MAX_PATH);
}

static BOOL CALLBACK window_cb(HWND hwnd, LPARAM lp) {
    Inventory *inv = (Inventory *)lp;
    if (!IsWindowVisible(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    WCHAR canonical[BLEEP_MAX_PATH];
    if (!pid_under(inv, pid, canonical)) return TRUE;
    if (!ensure((void **)&inv->wins, &inv->capwins, inv->nwins + 1, sizeof *inv->wins)) {
        inv->failed = 1;
        return FALSE;
    }
    WinItem *w = &inv->wins[inv->nwins++];
    w->hwnd = hwnd;
    w->pid = pid;
    w->title[0] = 0;
    GetWindowTextW(hwnd, w->title, 256);
    return TRUE;
}

static void collect_windows(Inventory *inv) {
    if (!EnumWindows(window_cb, (LPARAM)inv)) inv->failed = 1;
}

static void collect_processes(Inventory *inv) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
        else inv->failed = 1;
        return;
    }
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof pe;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        WCHAR canonical[BLEEP_MAX_PATH];
        if (!pid_under(inv, pe.th32ProcessID, canonical)) continue;
        if (!ensure((void **)&inv->procs, &inv->capprocs, inv->nprocs + 1,
                    sizeof *inv->procs)) {
            inv->failed = 1;
            break;
        }
        ProcItem *p = &inv->procs[inv->nprocs++];
        p->pid = pe.th32ProcessID;
        wcscpy_s(p->path, BLEEP_MAX_PATH, canonical);
    }
    CloseHandle(snap);
}

static BOOL protected_service(const WCHAR *s) {
    static const WCHAR *const bad[] = {
        L"microsoft", L"windows", L"defender", L"security", L"update"
    };
    for (int i = 0; i < 5; ++i)
        if (StrStrIW(s, bad[i])) return TRUE;
    return FALSE;
}

static void collect_services(Inventory *inv) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) {
        if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
        else inv->failed = 1;
        return;
    }
    DWORD bytes = 64 * 1024;
    ENUM_SERVICE_STATUS_PROCESSW *buf = NULL;
    for (;;) {
        buf = (ENUM_SERVICE_STATUS_PROCESSW *)malloc(bytes);
        if (!buf) { inv->failed = 1; CloseServiceHandle(scm); return; }
        DWORD needed = 0, count = 0, resume = 0;
        if (EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32,
                                  SERVICE_STATE_ALL, (BYTE *)buf, bytes,
                                  &needed, &count, &resume, NULL)) {
            for (DWORD i = 0; i < count; ++i) {
                ENUM_SERVICE_STATUS_PROCESSW *s = &buf[i];
                DWORD type = s->ServiceStatusProcess.dwServiceType;
                if (!(type & (SERVICE_WIN32_OWN_PROCESS | SERVICE_WIN32_SHARE_PROCESS)))
                    continue;
                if (type & SERVICE_RUNS_IN_SYSTEM_PROCESS) continue;
                if (protected_service(s->lpServiceName) ||
                    protected_service(s->lpDisplayName)) continue;
                WCHAR key[512];
                if (_snwprintf_s(key, 512, _TRUNCATE,
                                 L"SYSTEM\\CurrentControlSet\\Services\\%ls",
                                 s->lpServiceName) < 0) continue;
                DWORD start = 4, start_cb = sizeof start;
                if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Start", RRF_RT_REG_DWORD,
                                 NULL, &start, &start_cb) != ERROR_SUCCESS) continue;
                if (start == SERVICE_BOOT_START || start == SERVICE_SYSTEM_START) continue;
                WCHAR image[4096];
                DWORD cb = sizeof image;
                LONG rc = RegGetValueW(HKEY_LOCAL_MACHINE, key, L"ImagePath",
                                       RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                                       NULL, image, &cb);
                if (rc == ERROR_ACCESS_DENIED) { inv->denied = 1; continue; }
                if (rc != ERROR_SUCCESS) continue;
                WCHAR exe[BLEEP_MAX_PATH], canonical[BLEEP_MAX_PATH];
                if (!exe_from_cmd(image, exe, BLEEP_MAX_PATH)) continue;
                if (!canonical_file_under(exe, inv->root, canonical, BLEEP_MAX_PATH))
                    continue;
                if (!ensure((void **)&inv->svcs, &inv->capsvcs, inv->nsvcs + 1,
                            sizeof *inv->svcs)) {
                    inv->failed = 1;
                    break;
                }
                SvcItem *item = &inv->svcs[inv->nsvcs++];
                wcsncpy_s(item->name, 256, s->lpServiceName, _TRUNCATE);
                wcsncpy_s(item->display, 256, s->lpDisplayName, _TRUNCATE);
                wcscpy_s(item->path, BLEEP_MAX_PATH, canonical);
            }
            free(buf);
            break;
        }
        if (GetLastError() != ERROR_MORE_DATA || bytes >= BLEEP_MAX_SERVICES * sizeof *buf) {
            inv->failed = 1;
            free(buf);
            break;
        }
        free(buf);
        bytes *= 2;
    }
    CloseServiceHandle(scm);
}

static VARIANT var_i4(LONG v) {
    VARIANT x;
    VariantInit(&x);
    x.vt = VT_I4;
    x.lVal = v;
    return x;
}

static void inspect_task(Inventory *inv, IRegisteredTask *reg, const WCHAR *folder) {
    BSTR name = NULL;
    if (FAILED(IRegisteredTask_get_Name(reg, &name)) || !name) return;
    ITaskDefinition *def = NULL;
    if (SUCCEEDED(IRegisteredTask_get_Definition(reg, &def)) && def) {
        IActionCollection *actions = NULL;
        if (SUCCEEDED(ITaskDefinition_get_Actions(def, &actions)) && actions) {
            LONG count = 0;
            if (SUCCEEDED(IActionCollection_get_Count(actions, &count))) {
                for (LONG i = 0; i < count && inv->ntasks < BLEEP_MAX_TASKS; ++i) {
                    IAction *action = NULL;
                    if (FAILED(IActionCollection_get_Item(actions, i + 1, &action)) ||
                        !action) continue;
                    IExecAction *exec = NULL;
                    if (SUCCEEDED(IAction_QueryInterface(action, &IID_IExecAction,
                                                         (void **)&exec)) && exec) {
                        BSTR path = NULL;
                        if (SUCCEEDED(IExecAction_get_Path(exec, &path)) && path) {
                            WCHAR canonical[BLEEP_MAX_PATH];
                            if (canonical_file_under(path, inv->root, canonical,
                                                     BLEEP_MAX_PATH)) {
                                if (ensure((void **)&inv->tasks, &inv->captasks,
                                           inv->ntasks + 1, sizeof *inv->tasks)) {
                                    TaskItem *t = &inv->tasks[inv->ntasks++];
                                    wcscpy_s(t->folder, 280, folder);
                                    wcsncpy_s(t->name, 280, name, _TRUNCATE);
                                    wcscpy_s(t->path, BLEEP_MAX_PATH, canonical);
                                } else inv->failed = 1;
                            }
                            SysFreeString(path);
                        }
                        IExecAction_Release(exec);
                    }
                    IAction_Release(action);
                }
            }
            IActionCollection_Release(actions);
        }
        ITaskDefinition_Release(def);
    }
    SysFreeString(name);
}

static void scan_task_folder(Inventory *inv, ITaskFolder *folder, int depth) {
    if (depth > BLEEP_MAX_DEPTH || inv->ntasks >= BLEEP_MAX_TASKS) return;
    BSTR fpath = NULL;
    if (FAILED(ITaskFolder_get_Path(folder, &fpath)) || !fpath) {
        inv->failed = 1;
        return;
    }
    WCHAR folder_name[280];
    if (SysStringLen(fpath) >= 280) { SysFreeString(fpath); return; }
    wcscpy_s(folder_name, 280, fpath);
    SysFreeString(fpath);

    IRegisteredTaskCollection *tasks = NULL;
    HRESULT hr = ITaskFolder_GetTasks(folder, TASK_ENUM_HIDDEN, &tasks);
    if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
        inv->denied = 1;
    } else if (SUCCEEDED(hr)) {
        LONG count = 0;
        if (SUCCEEDED(IRegisteredTaskCollection_get_Count(tasks, &count))) {
            for (LONG i = 0; i < count && inv->ntasks < BLEEP_MAX_TASKS; ++i) {
                IRegisteredTask *reg = NULL;
                if (SUCCEEDED(IRegisteredTaskCollection_get_Item(tasks, var_i4(i + 1), &reg)) && reg) {
                    inspect_task(inv, reg, folder_name);
                    IRegisteredTask_Release(reg);
                }
            }
        }
        IRegisteredTaskCollection_Release(tasks);
    }
    if (depth >= BLEEP_MAX_DEPTH || inv->ntasks >= BLEEP_MAX_TASKS) return;
    ITaskFolderCollection *subs = NULL;
    hr = ITaskFolder_GetFolders(folder, TASK_ENUM_HIDDEN, &subs);
    if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
        inv->denied = 1;
    } else if (SUCCEEDED(hr)) {
        LONG count = 0;
        if (SUCCEEDED(ITaskFolderCollection_get_Count(subs, &count))) {
            for (LONG i = 0; i < count && inv->ntasks < BLEEP_MAX_TASKS; ++i) {
                ITaskFolder *sub = NULL;
                if (SUCCEEDED(ITaskFolderCollection_get_Item(subs, var_i4(i + 1),
                                                             &sub)) && sub) {
                    scan_task_folder(inv, sub, depth + 1);
                    ITaskFolder_Release(sub);
                }
            }
        }
        ITaskFolderCollection_Release(subs);
    }
}

/* ---------- TaskCache registry fallback (report-only) ----------
 *
 * When Task Scheduler COM is unavailable (poisoned apartment, service
 * down, access denied), listing tasks must not poison the whole blocker
 * inventory: enumerate the TaskCache tree instead and match each task's
 * exec command from its task XML under %WINDIR%\System32\Tasks. The
 * fallback only lists; deletion stays gated on com_ok in bleep_blockers. */

#define TASKCACHE_TREE \
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Schedule\\TaskCache\\Tree"
#define TASKCACHE_MAX_SEEN 1024
#define TASKCACHE_MAX_DEPTH 8

static BOOL task_xml_command(const WCHAR *xml_path, WCHAR *out, DWORD cap) {
    HANDLE h = CreateFileW(xml_path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size > 512 * 1024) { CloseHandle(h); return FALSE; }
    BYTE *raw = (BYTE *)malloc(size ? size : 2);
    if (!raw) { CloseHandle(h); return FALSE; }
    DWORD got = 0;
    BOOL ok = ReadFile(h, raw, size, &got, NULL);
    CloseHandle(h);
    if (!ok || got < 4) { free(raw); return FALSE; }
    const WCHAR *text = (const WCHAR *)raw;
    size_t chars = got / sizeof(WCHAR);
    if (got >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) { text++; chars--; }
    /* Task XML is UTF-16LE; a narrow (ANSI) file simply yields no wide match. */
    const WCHAR *open = NULL, *endtag = NULL;
    for (size_t i = 0; i + 8 < chars; ++i) {
        if (!wcsncmp(text + i, L"<Command>", 9)) { open = text + i + 9; break; }
    }
    if (!open) { free(raw); return FALSE; }
    for (const WCHAR *p = open; p + 9 < text + chars; ++p) {
        if (!wcsncmp(p, L"</Command>", 10)) { endtag = p; break; }
    }
    if (!endtag || (size_t)(endtag - open) >= cap) { free(raw); return FALSE; }
    wcsncpy_s(out, cap, open, (size_t)(endtag - open));
    free(raw);
    /* Task XML sometimes quotes the whole command; COM get_Path does not. */
    {
        size_t n = wcslen(out);
        if (n >= 2 && out[0] == L'"' && out[n - 1] == L'"') {
            memmove(out, out + 1, (n - 2) * sizeof(WCHAR));
            out[n - 2] = 0;
        }
    }
    if (wcschr(out, L'%')) {
        WCHAR exp[BLEEP_MAX_PATH];
        DWORD n = ExpandEnvironmentStringsW(out, exp, BLEEP_MAX_PATH);
        if (!n || n >= BLEEP_MAX_PATH) return FALSE;
        wcscpy_s(out, cap, exp);
    }
    return out[0] != 0;
}

static void taskcache_walk(Inventory *inv, HKEY parent, const WCHAR *rel,
                           int depth, int *seen) {
    if (depth > TASKCACHE_MAX_DEPTH || *seen >= TASKCACHE_MAX_SEEN ||
        inv->ntasks >= BLEEP_MAX_TASKS) return;
    WCHAR name[256];
    for (DWORD i = 0;; ++i) {
        DWORD n = 256;
        LONG rc = RegEnumKeyExW(parent, i, name, &n, NULL, NULL, NULL, NULL);
        if (rc != ERROR_SUCCESS) break;
        if (++(*seen) > TASKCACHE_MAX_SEEN) break;
        HKEY child = NULL;
        if (RegOpenKeyExW(parent, name, 0, KEY_READ, &child) != ERROR_SUCCESS)
            continue;
        WCHAR child_rel[BLEEP_MAX_PATH];
        if (rel[0]) {
            if (wcslen(rel) + wcslen(name) + 2 >= BLEEP_MAX_PATH) { RegCloseKey(child); continue; }
            swprintf(child_rel, BLEEP_MAX_PATH, L"%ls\\%ls", rel, name);
        } else {
            if (wcslen(name) >= BLEEP_MAX_PATH) { RegCloseKey(child); continue; }
            wcscpy_s(child_rel, BLEEP_MAX_PATH, name);
        }
        /* Task leaves carry an "Id" value (REG_SZ GUID on current Windows,
           formerly REG_BINARY); folders do not. Size-only query because the
           GUID string exceeds any small fixed buffer. */
        DWORD idsz = 0;
        BOOL is_task = RegQueryValueExW(child, L"Id", NULL, NULL, NULL,
                                        &idsz) == ERROR_SUCCESS && idsz > 0;
        if (is_task) {
            WCHAR tasks_root[MAX_PATH];
            if (GetWindowsDirectoryW(tasks_root, MAX_PATH) &&
                wcslen(tasks_root) + wcslen(L"\\System32\\Tasks\\") +
                    wcslen(child_rel) + 1 < BLEEP_MAX_PATH) {
                WCHAR xml_path[BLEEP_MAX_PATH];
                swprintf(xml_path, BLEEP_MAX_PATH, L"%ls\\System32\\Tasks\\%ls",
                         tasks_root, child_rel);
                WCHAR cmd[BLEEP_MAX_PATH];
                if (task_xml_command(xml_path, cmd, BLEEP_MAX_PATH)) {
                    WCHAR canonical[BLEEP_MAX_PATH];
                    if (canonical_file_under(cmd, inv->root, canonical,
                                             BLEEP_MAX_PATH)) {
                        if (ensure((void **)&inv->tasks, &inv->captasks,
                                   inv->ntasks + 1, sizeof *inv->tasks)) {
                            TaskItem *t = &inv->tasks[inv->ntasks++];
                            WCHAR *slash = wcsrchr(child_rel, L'\\');
                            if (slash) {
                                *slash = 0;
                                swprintf(t->folder, 280, L"\\%ls", child_rel);
                                wcsncpy_s(t->name, 280, slash + 1, _TRUNCATE);
                                *slash = L'\\';
                            } else {
                                wcscpy_s(t->folder, 280, L"\\");
                                wcsncpy_s(t->name, 280, child_rel, _TRUNCATE);
                            }
                            wcscpy_s(t->path, BLEEP_MAX_PATH, canonical);
                        } else inv->failed = 1;
                    }
                }
            }
        } else {
            taskcache_walk(inv, child, child_rel, depth + 1, seen);
        }
        RegCloseKey(child);
        if (inv->ntasks >= BLEEP_MAX_TASKS) break;
    }
}

/* Report-only TaskCache listing. Returns FALSE only when the tree itself
   cannot be opened; individual unreadable tasks are skipped. */
static BOOL collect_tasks_registry(Inventory *inv) {
    HKEY tree = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, TASKCACHE_TREE, 0,
                      KEY_READ | KEY_WOW64_64KEY, &tree) != ERROR_SUCCESS)
        return FALSE;
    int seen = 0;
    taskcache_walk(inv, tree, L"", 0, &seen);
    RegCloseKey(tree);
    return TRUE;
}

static void collect_tasks(Inventory *inv, TaskCom *com) {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (hr == RPC_E_CHANGED_MODE) hr = S_OK;
    else if (SUCCEEDED(hr)) com->com_init = TRUE;
    ITaskFolder *root = NULL;
    if (!FAILED(hr)) {
        hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
                              &IID_ITaskService, (void **)&com->sched);
    }
    if (!FAILED(hr)) {
        VARIANT empty;
        VariantInit(&empty);
        hr = ITaskService_Connect(com->sched, empty, empty, empty, empty);
    }
    if (!FAILED(hr)) hr = ITaskService_GetFolder(com->sched, L"\\", &root);
    if (FAILED(hr)) {
        /* COM poison must not fail the whole listing: fall back to the
           report-only TaskCache walk and clear the failed-bit for the
           listing only. Deletion stays COM-gated via com_ok. */
        if (com->sched) { ITaskService_Release(com->sched); com->sched = NULL; }
        if (root) { ITaskFolder_Release(root); root = NULL; }
        com->com_ok = FALSE;
        if (!collect_tasks_registry(inv)) inv->failed = 1;
        return;
    }
    scan_task_folder(inv, root, 0);
    ITaskFolder_Release(root);
    com->com_ok = TRUE;
}

static void collect_all(Inventory *inv, TaskCom *com, const WCHAR *root) {
    memset(inv, 0, sizeof *inv);
    memset(com, 0, sizeof *com);
    /* Every matcher canonicalizes candidates under inv->root; without this
       the validated folder never reaches them and nothing ever matches. */
    wcscpy_s(inv->root, BLEEP_MAX_PATH, root);
    collect_windows(inv);
    collect_processes(inv);
    collect_services(inv);
    collect_tasks(inv, com);
}

static void free_inventory(Inventory *inv, TaskCom *com) {
    free(inv->wins);
    free(inv->procs);
    free(inv->svcs);
    free(inv->tasks);
    if (com->sched) ITaskService_Release(com->sched);
    if (com->com_init) CoUninitialize();
}

static int inventory_result(const Inventory *inv) {
    if (inv->denied) return -2;
    if (inv->failed) return -3;
    return inv->nwins + inv->nprocs + inv->nsvcs + inv->ntasks;
}

/* ---------- actions ---------- */

static int signal_windows(Inventory *inv, unsigned *flags) {
    int ok = 0;
    for (int i = 0; i < inv->nwins; ++i) {
        DWORD_PTR res = 0;
        DWORD rc = SendMessageTimeoutW(inv->wins[i].hwnd, WM_CLOSE, 0, 0,
                                       SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG,
                                       1000, &res);
        if (rc) { ++ok; *flags |= BLEEP_F_WINDOWS; }
        else if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
    }
    return ok;
}

static void stop_services(Inventory *inv, SC_HANDLE scm, unsigned *flags, int *ok) {
    for (int i = 0; i < inv->nsvcs; ++i) {
        DWORD access = SERVICE_STOP | SERVICE_QUERY_STATUS | (inv->apply_delete ? DELETE : 0);
        SC_HANDLE svc = OpenServiceW(scm, inv->svcs[i].name, access);
        if (!svc) {
            if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
            else inv->failed = 1;
            continue;
        }
        SERVICE_STATUS status;
        if (ControlService(svc, SERVICE_CONTROL_STOP, &status)) {
            ++*ok;
            *flags |= BLEEP_F_SERVICES;
        } else {
            DWORD err = GetLastError();
            if (err == ERROR_SERVICE_NOT_ACTIVE) {
                ++*ok;
                *flags |= BLEEP_F_SERVICES;
            } else if (err == ERROR_ACCESS_DENIED) inv->denied = 1;
            else inv->failed = 1;
        }
        if (inv->apply_delete) {
            for (int wait = 0; wait < 50; ++wait) {
                SERVICE_STATUS_PROCESS q;
                DWORD need = 0;
                if (!QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, (LPBYTE)&q, sizeof q, &need)) break;
                if (q.dwCurrentState == SERVICE_STOPPED) break;
                Sleep(100);
            }
            if (DeleteService(svc)) {
                ++*ok;
                *flags |= BLEEP_F_DEL_SVCS;
            } else if (GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST) {
                if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
                else inv->failed = 1;
            }
        }
        CloseServiceHandle(svc);
    }
}

static void terminate_processes(Inventory *inv, unsigned *flags, int *ok) {
    for (int i = 0; i < inv->nprocs; ++i) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, inv->procs[i].pid);
        if (!h) {
            if (GetLastError() == ERROR_INVALID_PARAMETER) continue; /* exited */
            if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
            else inv->failed = 1;
            continue;
        }
        DWORD code = 0;
        if (!GetExitCodeProcess(h, &code)) {
            if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
            else inv->failed = 1;
            CloseHandle(h);
            continue;
        }
        if (code != STILL_ACTIVE) { CloseHandle(h); continue; }
        if (TerminateProcess(h, 1)) {
            ++*ok;
            *flags |= BLEEP_F_PROCESSES;
        } else if (GetLastError() != ERROR_INVALID_HANDLE) {
            if (GetLastError() == ERROR_ACCESS_DENIED) inv->denied = 1;
            else inv->failed = 1;
        }
        CloseHandle(h);
    }
}

static void delete_tasks(Inventory *inv, TaskCom *com, unsigned *flags, int *ok) {
    for (int i = 0; i < inv->ntasks; ++i) {
        ITaskFolder *folder = NULL;
        HRESULT hr = ITaskService_GetFolder(com->sched, inv->tasks[i].folder, &folder);
        if (FAILED(hr)) {
            if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED))
                inv->denied = 1;
            else inv->failed = 1;
            continue;
        }
        hr = ITaskFolder_DeleteTask(folder, inv->tasks[i].name, 0);
        if (SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) {
            ++*ok;
            *flags |= BLEEP_F_DEL_TASKS;
        } else if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
            inv->denied = 1;
        } else inv->failed = 1;
        ITaskFolder_Release(folder);
    }
}

/* ---------- exported API ---------- */

int bleep_blockers(const wchar_t *folder, int apply) {
    WCHAR root[BLEEP_MAX_PATH];
    if (apply < 0 || apply > 3 || validate_folder(folder, root, BLEEP_MAX_PATH))
        return -1;
    Inventory inv;
    TaskCom com;
    collect_all(&inv, &com, root);
    if (apply == 0 || inv.denied || inv.failed) {
        int result = inventory_result(&inv);
        free_inventory(&inv, &com);
        return result;
    }
    unsigned flags = 0;
    int ok = 0;
    ok += signal_windows(&inv, &flags);
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL,
                                   SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (scm) {
        inv.apply_delete = (apply == 2 || apply == 3);
        stop_services(&inv, scm, &flags, &ok);
        CloseServiceHandle(scm);
    } else {
        if (GetLastError() == ERROR_ACCESS_DENIED) inv.denied = 1;
        else inv.failed = 1;
    }
    if (apply >= 2) {
        terminate_processes(&inv, &flags, &ok);
        /* Deletion stays COM-gated: registry-fallback listings (com_ok
           FALSE) are report-only and never reach delete_tasks. */
        if (com.com_ok && com.sched) delete_tasks(&inv, &com, &flags, &ok);
    }
    if (inv.denied) { free_inventory(&inv, &com); return -2; }
    if (inv.failed) { free_inventory(&inv, &com); return -3; }
    free_inventory(&inv, &com);
    return (ok << 8) | (int)flags;
}

static void tb_add(TextBuf *tb, const WCHAR *s) {
    if (!tb->buf || !tb->cap) return;
    while (*s && tb->len + 1 < tb->cap) tb->buf[tb->len++] = *s++;
    tb->buf[tb->len] = 0;
}

static void tb_num(TextBuf *tb, int n) {
    WCHAR tmp[32];
    _snwprintf_s(tmp, 32, _TRUNCATE, L"%d", n);
    tb_add(tb, tmp);
}

int bleep_blockers_report(const wchar_t *folder, wchar_t *out, DWORD cap) {
    WCHAR root[BLEEP_MAX_PATH];
    if (validate_folder(folder, root, BLEEP_MAX_PATH)) return -1;
    if (out && cap) out[0] = 0;
    Inventory inv;
    TaskCom com;
    collect_all(&inv, &com, root);
    int total = inventory_result(&inv);
    TextBuf tb = { out, cap, 0 };
    if (total >= 0 && out && cap) {
        tb_add(&tb, L"Windows: "); tb_num(&tb, inv.nwins); tb_add(&tb, L"\n");
        for (int i = 0; i < inv.nwins && tb.len + 1 < tb.cap; ++i) {
            tb_add(&tb, L"  "); tb_add(&tb, inv.wins[i].title);
            tb_add(&tb, L" (pid "); tb_num(&tb, (int)inv.wins[i].pid);
            tb_add(&tb, L")\n");
        }
        tb_add(&tb, L"Processes: "); tb_num(&tb, inv.nprocs); tb_add(&tb, L"\n");
        for (int i = 0; i < inv.nprocs && tb.len + 1 < tb.cap; ++i) {
            tb_add(&tb, L"  "); tb_add(&tb, inv.procs[i].path); tb_add(&tb, L"\n");
        }
        tb_add(&tb, L"Services: "); tb_num(&tb, inv.nsvcs); tb_add(&tb, L"\n");
        for (int i = 0; i < inv.nsvcs && tb.len + 1 < tb.cap; ++i) {
            tb_add(&tb, L"  "); tb_add(&tb, inv.svcs[i].name);
            tb_add(&tb, L" - "); tb_add(&tb, inv.svcs[i].path); tb_add(&tb, L"\n");
        }
        tb_add(&tb, L"Tasks: "); tb_num(&tb, inv.ntasks); tb_add(&tb, L"\n");
        for (int i = 0; i < inv.ntasks && tb.len + 1 < tb.cap; ++i) {
            tb_add(&tb, L"  "); tb_add(&tb, inv.tasks[i].folder);
            tb_add(&tb, L"\\"); tb_add(&tb, inv.tasks[i].name);
            tb_add(&tb, L" - "); tb_add(&tb, inv.tasks[i].path); tb_add(&tb, L"\n");
        }
    }
    free_inventory(&inv, &com);
    return total;
}