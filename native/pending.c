#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <taskschd.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../generated/identity.h"

#define BL_PENDING_FILE_RENAME 0x1
#define BL_PENDING_FILES_IN_USE 0x2
#define BL_PENDING_INSTALLER_IN_PROGRESS 0x4
#define BL_PENDING_RUNONCE 0x8

#define BL_MAX_TASKS 200
#define BL_MAX_DEPTH 3

int bleep_pending_reboot(void) {
    int mask = 0, opens = 0;
    HKEY key = NULL;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SYSTEM\\CurrentControlSet\\Control\\Session Manager",
                      0, KEY_READ, &key) == ERROR_SUCCESS) {
        opens++;
        DWORD type = 0, size = 0;
        if (RegQueryValueExW(key, L"PendingFileRenameOperations", NULL, &type, NULL, &size) == ERROR_SUCCESS &&
            size >= sizeof(wchar_t)) {
            wchar_t *buf = malloc(size);
            if (buf) {
                DWORD sz = size;
                if (RegQueryValueExW(key, L"PendingFileRenameOperations", NULL, &type,
                                     (BYTE *)buf, &sz) == ERROR_SUCCESS &&
                    (type == REG_MULTI_SZ || type == REG_SZ) && sz >= sizeof(wchar_t)) {
                    for (DWORD i = 0; i < sz / sizeof(wchar_t) && buf[i]; i++) {
                        if (buf[i] != L'\0') { mask |= BL_PENDING_FILE_RENAME; break; }
                    }
                }
                free(buf);
            }
        }
        RegCloseKey(key);
        key = NULL;
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Installer\\FilesInUse",
                      0, KEY_READ | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
        opens++;
        DWORD values = 0;
        if (RegQueryInfoKeyW(key, NULL, NULL, NULL, NULL, NULL, NULL,
                             &values, NULL, NULL, NULL, NULL) == ERROR_SUCCESS && values > 0)
            mask |= BL_PENDING_FILES_IN_USE;
        RegCloseKey(key);
        key = NULL;
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Installer\\InProgress",
                      0, KEY_READ | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
        opens++;
        mask |= BL_PENDING_INSTALLER_IN_PROGRESS;
        RegCloseKey(key);
        key = NULL;
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce",
                      0, KEY_READ | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
        opens++;
        wchar_t name[512];
        for (DWORD i = 0; ; i++) {
            DWORD len = 512;
            if (RegEnumValueW(key, i, name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (!_wcsnicmp(name, L"grpconv", 7) || !_wcsnicmp(name, L"ccleaner", 8) ||
                !_wcsnicmp(name, BLEEP_DISPLAY_W, (int)wcslen(BLEEP_DISPLAY_W))) {
                mask |= BL_PENDING_RUNONCE;
                break;
            }
        }
        RegCloseKey(key);
        key = NULL;
    }
    return opens ? mask : -1;
}

static int bl_valid_folder(const wchar_t *folder, wchar_t *norm, size_t cap) {
    if (!folder || !*folder || cap < 8) return 0;
    /* Drive-letter absolute paths only; reject UNC and relative paths. */
    if (folder[0] < L'A' || folder[1] != L':' || folder[2] != L'\\') return 0;
    if (wcslen(folder) >= cap) return 0;
    if (!GetFullPathNameW(folder, (DWORD)cap, norm, NULL)) return 0;
    size_t n = wcslen(norm);
    while (n > 3 && norm[n - 1] == L'\\') norm[--n] = 0;
    if (n < 6 || n >= cap - 2) return 0;

    wchar_t sys[MAX_PATH];
    if (!GetSystemDirectoryW(sys, MAX_PATH)) return 0;
    size_t sl = wcslen(sys);
    while (sl > 3 && sys[sl - 1] == L'\\') sys[--sl] = 0;
    if (!_wcsicmp(norm, sys) || !_wcsnicmp(norm, sys, sl + 1)) return 0;
    if (norm[3] == 0) return 0;

    wchar_t pfx[3][MAX_PATH];
    const wchar_t *vars[3] = {L"%ProgramFiles%", L"%ProgramFiles(x86)%", L"%ProgramData%"};
    for (size_t i = 0; i < 3; i++) {
        if (ExpandEnvironmentStringsW(vars[i], pfx[i], MAX_PATH) > 0) {
            size_t l = wcslen(pfx[i]);
            while (l > 3 && pfx[i][l - 1] == L'\\') pfx[i][--l] = 0;
            if (!_wcsicmp(norm, pfx[i]) || !_wcsnicmp(norm, pfx[i], l + 1)) return 0;
        }
    }
    return 1;
}

static void bl_extract_exe(const wchar_t *cmd, wchar_t *out, size_t cap) {
    wchar_t exp[4096];
    out[0] = 0;
    if (!cmd || !*cmd || cap < 8) return;
    DWORD n = ExpandEnvironmentStringsW(cmd, exp, 4096);
    if (n == 0 || n >= 4096) return;
    const wchar_t *p = exp;
    while (*p == L' ' || *p == L'\t') p++;
    wchar_t cand[4096];
    size_t len = 0;
    if (*p == L'"') {
        p++;
        while (*p && *p != L'"' && len < 4095) cand[len++] = *p++;
    } else {
        /* Unquoted command line: find the longest leading token that names an existing file. */
        const wchar_t *start = p;
        size_t best = 0;
        for (; *p && len < 4095; p++, len++) {
            if (*p == L' ' || *p == L'\t') {
                wchar_t probe[4096];
                wmemcpy(probe, cand, len);
                probe[len] = 0;
                if (GetFileAttributesW(probe) != INVALID_FILE_ATTRIBUTES) { best = len; break; }
                continue;
            }
            cand[len] = *p;
        }
        if (best) len = best;
        else {
            len = 0;
            for (p = start; *p && *p != L' ' && *p != L'\t' && len < 4095; p++) cand[len++] = *p;
        }
    }
    cand[len] = 0;
    if (!len || !GetFullPathNameW(cand, (DWORD)cap, out, NULL)) { out[0] = 0; return; }
    size_t ol = wcslen(out);
    while (ol > 3 && out[ol - 1] == L'\\') out[--ol] = 0;
}

static int bl_under_folder(const wchar_t *exe, const wchar_t *folder) {
    if (!exe || !*exe || !folder || !*folder) return 0;
    size_t fl = wcslen(folder);
    if (_wcsnicmp(exe, folder, fl)) return 0;
    return exe[fl] == L'\\' && exe[fl + 1] != 0;
}

static int bl_critical_service(const wchar_t *name) {
    static const wchar_t *const critical[] = {
        L"RpcSs", L"DcomLaunch", L"RpcEptMapper", L"Winmgmt", L"WinDefend",
        L"TrustedInstaller", L"PlugPlay", L"EventLog", L"Power", L"LSM",
        L"Services", L"MSIServer", L"CryptSvc", L"LanmanWorkstation", L"LanmanServer",
        L"Dhcp", L"DnsCache", L"Netlogon", L"SamSs", L"SecurityHealthService"
    };
    for (size_t i = 0; i < sizeof(critical) / sizeof(critical[0]); i++)
        if (!_wcsicmp(name, critical[i])) return 1;
    return 0;
}

int bleep_services_for(const wchar_t *folder, int apply) {
    wchar_t norm[MAX_PATH];
    if (!bl_valid_folder(folder, norm, MAX_PATH)) return 0;

    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) return -1;

    DWORD needed = 0, count = 0, resume = 0;
    EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                          NULL, 0, &needed, &count, &resume, NULL);
    if (GetLastError() != ERROR_MORE_DATA && needed == 0) { CloseServiceHandle(scm); return -1; }

    DWORD buf_bytes = needed + 8192;
    BYTE *buf = malloc(buf_bytes);
    if (!buf) { CloseServiceHandle(scm); return -1; }

    int matched = 0, denied = 0;
    resume = 0;
    for (;;) {
        DWORD got = 0;
        if (!EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
                                   buf, buf_bytes, &needed, &got, &resume, NULL)) {
            if (GetLastError() == ERROR_MORE_DATA && needed > buf_bytes) {
                BYTE *nb = realloc(buf, needed + 8192);
                if (!nb) break;
                buf = nb;
                buf_bytes = needed + 8192;
                continue;
            }
            break;
        }
        ENUM_SERVICE_STATUS_PROCESSW *svcs = (ENUM_SERVICE_STATUS_PROCESSW *)buf;
        for (DWORD i = 0; i < got; i++) {
            const wchar_t *name = svcs[i].lpServiceName;
            if (bl_critical_service(name)) continue;
            wchar_t subkey[512], image[4096], exe[MAX_PATH];
            if (swprintf(subkey, 512, L"SYSTEM\\CurrentControlSet\\Services\\%s", name) < 0) continue;
            HKEY k = NULL;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
                continue;
            DWORD sz = sizeof(image), type = 0;
            image[0] = 0;
            LONG rc = RegQueryValueExW(k, L"ImagePath", NULL, &type, (BYTE *)image, &sz);
            RegCloseKey(k);
            if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
            image[(sz / sizeof(wchar_t)) < 4096 ? (sz / sizeof(wchar_t)) : 4095] = 0;
            bl_extract_exe(image, exe, MAX_PATH);
            if (!bl_under_folder(exe, norm)) continue;
            matched++;
            if (!apply) continue;

            SC_HANDLE svc = OpenServiceW(scm, name, SERVICE_STOP | DELETE | SERVICE_QUERY_STATUS);
            if (!svc) {
                if (GetLastError() == ERROR_ACCESS_DENIED) denied = 1;
                continue;
            }
            SERVICE_STATUS st;
            if (!ControlService(svc, SERVICE_CONTROL_STOP, &st) &&
                GetLastError() == ERROR_ACCESS_DENIED) denied = 1;
            if (!DeleteService(svc) && GetLastError() == ERROR_ACCESS_DENIED) denied = 1;
            CloseServiceHandle(svc);
        }
        if (!resume) break;
    }
    free(buf);
    CloseServiceHandle(scm);
    return denied ? -2 : matched;
}

#define BL_RELEASE(p) do { \
    if (p) { void **vt = *(void ***)(p); \
        ((ULONG (STDMETHODCALLTYPE *)(void *))vt[2])(p); (p) = NULL; } \
} while (0)

typedef struct {
    ITaskFolder *folder;
    wchar_t *names[BL_MAX_TASKS];
    size_t count;
} BlDeletes;

static int bl_action_matches(IAction *action, const wchar_t *folder) {
    TASK_ACTION_TYPE type = TASK_ACTION_EXEC;
    if (FAILED(IAction_get_Type(action, &type)) || type != TASK_ACTION_EXEC) return 0;
    IExecAction *exec = NULL;
    if (FAILED(IAction_QueryInterface(action, &IID_IExecAction, (void **)&exec)) || !exec) return 0;
    int ok = 0;
    BSTR path = NULL;
    if (SUCCEEDED(IExecAction_get_Path(exec, &path)) && path) {
        wchar_t exe[MAX_PATH];
        bl_extract_exe(path, exe, MAX_PATH);
        ok = bl_under_folder(exe, folder);
        SysFreeString(path);
    }
    BL_RELEASE(exec);
    return ok;
}

static void bl_tasks_walk(ITaskFolder *folder, int depth, const wchar_t *target,
                          int apply, int *count, int *examined, int *denied, BlDeletes *dels) {
    if (*examined >= BL_MAX_TASKS || depth > BL_MAX_DEPTH) return;

    IRegisteredTaskCollection *tasks = NULL;
    HRESULT hr = ITaskFolder_GetTasks(folder, TASK_ENUM_HIDDEN, &tasks);
    if (FAILED(hr)) {
        if (hr == E_ACCESSDENIED) *denied = 1;
        return;
    }
    LONG n = 0;
    if (SUCCEEDED(IRegisteredTaskCollection_get_Count(tasks, &n))) {
        for (LONG i = 0; i < n && *examined < BL_MAX_TASKS; i++) {
            VARIANT idx;
            VariantInit(&idx);
            idx.vt = VT_I4;
            idx.lVal = i + 1;
            IRegisteredTask *task = NULL;
            if (FAILED(IRegisteredTaskCollection_get_Item(tasks, idx, &task)) || !task) continue;
            (*examined)++;
            ITaskDefinition *def = NULL;
            IActionCollection *actions = NULL;
            if (SUCCEEDED(IRegisteredTask_get_Definition(task, &def)) && def &&
                SUCCEEDED(ITaskDefinition_get_Actions(def, &actions)) && actions) {
                LONG ac = 0;
                if (SUCCEEDED(IActionCollection_get_Count(actions, &ac))) {
                    for (LONG j = 0; j < ac; j++) {
                        IAction *action = NULL;
                        if (SUCCEEDED(IActionCollection_get_Item(actions, j, &action)) && action) {
                            int hit = bl_action_matches(action, target);
                            BL_RELEASE(action);
                            if (hit) {
                                (*count)++;
                                if (apply && dels && dels->count < BL_MAX_TASKS) {
                                    BSTR name = NULL;
                                    if (SUCCEEDED(IRegisteredTask_get_Name(task, &name)) && name) {
                                        size_t len = wcslen(name);
                                        wchar_t *copy = malloc((len + 1) * sizeof(wchar_t));
                                        if (copy) {
                                            memcpy(copy, name, (len + 1) * sizeof(wchar_t));
                                            dels->names[dels->count++] = copy;
                                        }
                                        SysFreeString(name);
                                    }
                                }
                                break;
                            }
                        }
                    }
                }
            }
            BL_RELEASE(actions);
            BL_RELEASE(def);
            BL_RELEASE(task);
        }
    }
    BL_RELEASE(tasks);

    if (apply && dels) {
        for (size_t i = 0; i < dels->count; i++) {
            hr = ITaskFolder_DeleteTask(folder, dels->names[i], 0);
            if (FAILED(hr) && hr == E_ACCESSDENIED) *denied = 1;
            free(dels->names[i]);
            dels->names[i] = NULL;
        }
        dels->count = 0;
    }

    if (depth < BL_MAX_DEPTH && *examined < BL_MAX_TASKS) {
        ITaskFolderCollection *sub = NULL;
        if (SUCCEEDED(ITaskFolder_GetFolders(folder, TASK_ENUM_HIDDEN, &sub)) && sub) {
            LONG sc = 0;
            if (SUCCEEDED(ITaskFolderCollection_get_Count(sub, &sc))) {
                for (LONG i = 0; i < sc && i < 100 && *examined < BL_MAX_TASKS; i++) {
                    VARIANT idx;
                    VariantInit(&idx);
                    idx.vt = VT_I4;
                    idx.lVal = i + 1;
                    ITaskFolder *child = NULL;
                    if (SUCCEEDED(ITaskFolderCollection_get_Item(sub, idx, &child)) && child) {
                        bl_tasks_walk(child, depth + 1, target, apply, count, examined, denied, dels);
                        BL_RELEASE(child);
                    }
                    VariantClear(&idx);
                }
            }
            BL_RELEASE(sub);
        }
    }
}

int bleep_tasks_for(const wchar_t *folder, int apply) {
    wchar_t norm[MAX_PATH];
    if (!bl_valid_folder(folder, norm, MAX_PATH)) return 0;

    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return -1;
    int initialized = SUCCEEDED(hr);

    ITaskService *svc = NULL;
    ITaskFolder *root = NULL;
    int count = 0, examined = 0, denied = 0, rc = -1;
    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER,
                          &IID_ITaskService, (void **)&svc);
    if (FAILED(hr)) goto done;
    VARIANT empty;
    VariantInit(&empty);
    hr = ITaskService_Connect(svc, empty, empty, empty, empty);
    if (FAILED(hr)) { if (hr == E_ACCESSDENIED) rc = -2; goto done; }
    hr = ITaskService_GetFolder(svc, L"\\", &root);
    if (FAILED(hr)) goto done;

    BlDeletes dels = {0};
    bl_tasks_walk(root, 0, norm, apply, &count, &examined, &denied, &dels);
    rc = denied ? -2 : count;

done:
    BL_RELEASE(root);
    BL_RELEASE(svc);
    if (initialized) CoUninitialize();
    return rc;
}
