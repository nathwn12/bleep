#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <msi.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <process.h>
#include <stdlib.h>
#include <wchar.h>
#include <stdint.h>

#include "../generated/identity.h"

// Quarantine directory suffix (on-disk contract, derived from config name).
#define QUARANTINE_SUFFIX_FMT L"." BLEEP_NAME_W L"-%ls"
#define QUARANTINE_TAG_LEN 38
#define QUARANTINE_SUFFIX_LEN (2 + (sizeof(BLEEP_NAME) - 1) + QUARANTINE_TAG_LEN)

static BOOL removed(const wchar_t *source, const wchar_t *code) {
    if (wcsncmp(source,L"MSI\\",4) == 0)
        return wcslen(code) == 38 && MsiQueryProductStateW(code) == INSTALLSTATE_UNKNOWN;
    if (*code && MsiQueryProductStateW(code) != INSTALLSTATE_UNKNOWN) return FALSE;
    HKEY hive = !wcsncmp(source,L"HKLM\\",5) ? HKEY_LOCAL_MACHINE :
                !wcsncmp(source,L"HKCU\\",5) ? HKEY_CURRENT_USER : NULL;
    if (!hive || !wcsstr(source,L"\\CurrentVersion\\Uninstall\\")) return FALSE;
    HKEY key;
    LSTATUS rc = RegOpenKeyExW(hive, source+5, 0, KEY_READ | KEY_WOW64_64KEY, &key);
    if (rc == ERROR_SUCCESS) RegCloseKey(key);
    return rc == ERROR_FILE_NOT_FOUND;
}

// Schedule-delete records store the folder path as the source with an empty
// code; removed() only understands ARP/MSI sources, so a folder-path record
// is verified by the folder being gone after reboot instead.
static BOOL restart_gone(const wchar_t *source,const wchar_t *code) {
    if (!*code && wcslen(source)>3 && source[1]==L':' && source[2]==L'\\') {
        SetLastError(ERROR_SUCCESS);
        return GetFileAttributesW(source)==INVALID_FILE_ATTRIBUTES &&
            GetLastError()==ERROR_FILE_NOT_FOUND;
    }
    return removed(source,code);
}

// Reconcile only. No commands, deletion instructions or autorun entries are persisted.
typedef struct { GUID boot; wchar_t source[512],code[40]; } RestartCheck;
static const wchar_t restart_key[]=BLEEP_RESTART_KEY_W;
static BOOL boot_id(GUID *id) {
    typedef LONG (WINAPI *Query)(ULONG,PVOID,ULONG,PULONG);
    Query query=(Query)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQuerySystemInformation");
    struct { GUID id; DWORD firmware; ULONGLONG flags; } env={0};
    if (!query || query(90,&env,sizeof env,NULL)<0) return FALSE;
    *id=env.id;
    return TRUE;
}

// Delete a key only when it holds nothing (no subkeys, no values): an
// emptied bleep-owned parent must not linger, but a key still carrying
// records (other RestartChecks values, sibling recovery roots) is kept.
static void delete_key_if_empty(HKEY hive,const wchar_t *subkey) {
    HKEY key;
    if (RegOpenKeyExW(hive,subkey,0,KEY_READ,&key)) return;
    DWORD nsubs=0,nvalues=0;
    int empty=!RegQueryInfoKeyW(key,NULL,NULL,NULL,&nsubs,NULL,NULL,&nvalues,NULL,NULL,NULL,NULL) && !nsubs && !nvalues;
    RegCloseKey(key);
    if (empty) RegDeleteKeyW(hive,subkey);
}

// Empty-parent sweep (Law 9 creation policy): remove Software\Bleep
// parents left behind after the last record under them is gone.
static void sweep_bleep_parents(HKEY hive) {
    delete_key_if_empty(hive,BLEEP_RECOVERY_KEY_W);
    delete_key_if_empty(hive,BLEEP_REG_KEY_W);
}

int bleep_restart_record(const wchar_t *source,const wchar_t *code) {
    RestartCheck check={0};
    if (!*source || wcslen(source)>=512 || wcslen(code)>=40 || !boot_id(&check.boot)) return 0;
    wcscpy_s(check.source,512,source);
    wcscpy_s(check.code,40,code);
    return !RegSetKeyValueW(HKEY_CURRENT_USER,restart_key,source,REG_BINARY,&check,sizeof check);
}

static int reconcile_boot(GUID boot) {
    HKEY key;
    LONG rc=RegOpenKeyExW(HKEY_CURRENT_USER,restart_key,0,KEY_QUERY_VALUE|KEY_SET_VALUE,&key);
    if (rc==ERROR_FILE_NOT_FOUND) return 0;
    if (rc) return -1;
    DWORD pending=0,remaining=0,done=0;
    for (DWORD i=0;i<1024;) {
        RestartCheck check={0};
        DWORD bytes=sizeof check,type,len=512;
        wchar_t value[512];
        rc=RegEnumValueW(key,i,value,&len,NULL,&type,(BYTE*)&check,&bytes);
        if (rc==ERROR_NO_MORE_ITEMS) break;
        if (rc || type!=REG_BINARY || bytes!=sizeof check || check.source[511] || check.code[39] ||
            wcscmp(check.source,value)) { i++; continue; }
        if (IsEqualGUID(&boot,&check.boot)) { pending++; i++; continue; }
        if (restart_gone(check.source,check.code)) {
            done++;
            if (!RegDeleteValueW(key,value)) continue;
        } else remaining++;
        i++;
    }
    RegCloseKey(key);
    if (!remaining && !pending) {
        delete_key_if_empty(HKEY_CURRENT_USER,restart_key);
        sweep_bleep_parents(HKEY_CURRENT_USER);
    }
    return remaining ? 3 : pending ? 1 : done ? 2 : 0;
}

int bleep_restart_status(void) {
    GUID boot;
    return boot_id(&boot) ? reconcile_boot(boot) : -1;
}
static BOOL plain_dir(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
        !(attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_OFFLINE));
}

// Derive the permitted path independently of the scan report, and resolve it
// through an open handle so a junction swap cannot redirect the deletion.
static BOOL cache_path(const wchar_t *name, const wchar_t *path, wchar_t *out, size_t cap) {
    wchar_t root[MAX_PATH];
    size_t len = wcslen(name);
    if (len < 4 || len > 100 || wcspbrk(name,L"\\/:*?\"<>|\r\n\t") ||
        name[0] == L'.' || name[0] == L' ' || name[len-1] == L'.' || name[len-1] == L' ') return FALSE;
    if (!_wcsicmp(name,L"Microsoft") || !_wcsicmp(name,L"Windows") ||
        !_wcsicmp(name,L"Windows NT") || !_wcsicmp(name,L"Common Files")) return FALSE;
    if (FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,root)) ||
        wcslen(root)+len+20 >= MAX_PATH || root[1] != L':' || !plain_dir(root)) return FALSE;
    wchar_t volume[4] = {root[0], L':', L'\\', 0};
    if (GetDriveTypeW(volume) != DRIVE_FIXED) return FALSE;
    wcscat_s(root,MAX_PATH,L"\\");
    wcscat_s(root,MAX_PATH,name);
    if (!plain_dir(root)) return FALSE;
    wcscat_s(root,MAX_PATH,L"\\");
    size_t prefix = wcslen(root);
    if (_wcsnicmp(path,root,prefix)) return FALSE;
    const wchar_t *leaf = path+prefix;
    if (wcschr(leaf,L'\\') || (_wcsicmp(leaf,L"Cache") && _wcsicmp(leaf,L"Code Cache") &&
        _wcsicmp(leaf,L"GPUCache"))) return FALSE;
    if (!plain_dir(path)) return FALSE;
    HANDLE h = CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
                           OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    wchar_t final[MAX_PATH], expected[MAX_PATH];
    DWORD n = GetFinalPathNameByHandleW(h,final,MAX_PATH,FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n == 0 || n >= MAX_PATH) return FALSE;
    if (!wcsncmp(final,L"\\\\?\\",4)) memmove(final,final+4,(n-3)*sizeof(wchar_t));
    wcscpy_s(expected,MAX_PATH,root);
    wcscat_s(expected,MAX_PATH,leaf);
    if (_wcsicmp(final,expected) || !plain_dir(final)) return FALSE;
    if (wcslen(final) >= cap) return FALSE;
    wcscpy_s(out,cap,final);
    return TRUE;
}

extern int bleep_confirm(HWND owner,const wchar_t *title,const wchar_t *text);
extern int bleep_blockers(const wchar_t *folder,int apply);
extern int bleep_restore_point(const wchar_t *description);
extern int bleep_pref(const wchar_t *key,int value,int fallback);
static BOOL recycle_quarantine(const wchar_t *path,BOOL permanent);

int bleep_cache(uint64_t hwnd, const wchar_t *name, const wchar_t *path,
                const wchar_t *source, const wchar_t *code, int apply) {
    wchar_t canonical[MAX_PATH] = {0};
    if (!removed(source,code) || !cache_path(name,path,canonical,MAX_PATH)) return 0;
    if (!apply) return 1;
    HWND owner = (HWND)(uintptr_t)hwnd;
    if (!IsWindow(owner)) return 0;
    wchar_t msg[640];
    swprintf(msg,640,L"Move this cache folder and its contents to the Recycle Bin?\n\n%ls\n\nCheck the path before continuing.",canonical);
    if (!bleep_confirm(owner,L"Review cache",msg)) return -1;
    if (!removed(source,code) || !cache_path(name,canonical,canonical,MAX_PATH)) return 0;
    HRESULT init = CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    BOOL com_owned = init == S_OK;
    if (FAILED(init)) return 0;
    IShellItem *item = NULL;
    IFileOperation *op = NULL;
    BOOL aborted = TRUE;
    HRESULT hr = SHCreateItemFromParsingName(canonical,NULL,&IID_IShellItem,(void **)&item);
    if (SUCCEEDED(hr)) hr = CoCreateInstance(&CLSID_FileOperation,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOperation,(void **)&op);
    if (SUCCEEDED(hr)) hr = IFileOperation_SetOwnerWindow(op,owner);
    if (SUCCEEDED(hr)) hr = IFileOperation_SetOperationFlags(op,FOFX_RECYCLEONDELETE | FOFX_NOCOPYHOOKS | FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI);
    if (SUCCEEDED(hr)) hr = IFileOperation_DeleteItem(op,item,NULL);
    wchar_t confirm[MAX_PATH] = {0};
    if (SUCCEEDED(hr) && (!removed(source,code) || !cache_path(name,canonical,confirm,MAX_PATH))) hr = E_ABORT;
    if (SUCCEEDED(hr)) hr = IFileOperation_PerformOperations(op);
    if (SUCCEEDED(hr)) hr = IFileOperation_GetAnyOperationsAborted(op,&aborted);
    if (op) IFileOperation_Release(op);
    if (item) IShellItem_Release(item);
    if (com_owned) CoUninitialize();
    return SUCCEEDED(hr) && !aborted && GetFileAttributesW(canonical) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
}

#include <shellapi.h>
#include <shlwapi.h>

static HKEY registration(const wchar_t *src, const wchar_t *name, REGSAM access) {
    HKEY hive = !wcsncmp(src,L"HKLM\\",5) ? HKEY_LOCAL_MACHINE :
                !wcsncmp(src,L"HKCU\\",5) ? HKEY_CURRENT_USER : NULL;
    if (!hive) return NULL;
    const wchar_t *bases[] = {L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"};
    for (int i=0;i<2;i++) {
        size_t n=wcslen(bases[i]);
        if (_wcsnicmp(src+5,bases[i],n)) continue;
        const wchar_t *leaf=src+5+n;
        if (!*leaf || wcschr(leaf,L'\\')) return NULL;
        HKEY key;
        LONG opened=RegOpenKeyExW(hive,src+5,0,access|KEY_WOW64_64KEY,&key);
        if (opened) { SetLastError(opened); return NULL; }
        wchar_t actual[512];
        DWORD cb=sizeof actual;
        if (!RegGetValueW(key,NULL,L"DisplayName",RRF_RT_REG_SZ,NULL,actual,&cb) &&
            !wcscmp(name,actual)) return key;
        RegCloseKey(key);
    }
    return NULL;
}

static const wchar_t *field_value(HKEY key, const wchar_t *id) {
    static wchar_t buf[4096];
    DWORD cb=sizeof buf;
    if (RegGetValueW(key,NULL,id,RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ|RRF_NOEXPAND,NULL,buf,&cb)) return L"";
    return buf;
}

static BOOL field(HKEY key, const wchar_t *id, const wchar_t *expected) {
    wchar_t buf[4096];
    DWORD cb=sizeof buf;
    return !RegGetValueW(key,NULL,id,RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ|RRF_NOEXPAND,NULL,buf,&cb)
        && !wcscmp(buf,expected);
}

static BOOL under(const wchar_t *path,int folder,const wchar_t *suffix) {
    wchar_t base[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL,folder,NULL,0,base)) ||
        wcscat_s(base,MAX_PATH,suffix)) return FALSE;
    return !_wcsnicmp(path,base,wcslen(base)) && path[wcslen(base)]!=0;
}

static BOOL canonical_target(const wchar_t *p, BOOL dir) {
    if (!p || wcslen(p)>=MAX_PATH || wcslen(p)<3) return FALSE;
    if (wcspbrk(p,L"\"<>|\r\n") || wcsstr(p,L"..")) return FALSE;
    BOOL unc=p[0]==L'\\' && p[1]==L'\\';
    if (!unc && !(p[1]==L':' && p[2]==L'\\')) return FALSE;
    if (!unc && wcspbrk(p+3,L":/")) return FALSE;
    DWORD attr=GetFileAttributesW(p);
    if (attr==INVALID_FILE_ATTRIBUTES || (!(dir) && (attr & FILE_ATTRIBUTE_SYSTEM)) ||
        !!(attr & FILE_ATTRIBUTE_DIRECTORY)!=dir) return FALSE;
    HANDLE h=CreateFileW(p,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h==INVALID_HANDLE_VALUE) return FALSE;
    wchar_t buf[MAX_PATH+4];
    DWORD n=GetFinalPathNameByHandleW(h,buf,MAX_PATH+4,0);
    CloseHandle(h);
    if (!n || n>=MAX_PATH+4) return FALSE;
    // Junction/subst/8.3/UNC spellings resolve to a different final path than
    // the registered spelling (paths_equal already compares finals). Accept
    // when the FINAL target is a well-formed drive or UNC path of the right
    // type; protected-root checks re-run on the final path at call sites via
    // protected_install_dir.
    if (!wcsncmp(buf,L"\\\\?\\UNC\\",8)) {
        const wchar_t *rest=buf+8;
        const wchar_t *sep=wcschr(rest,L'\\');
        return sep && sep>rest && sep[1] && !wcspbrk(sep+1,L"/\"<>|\r\n");
    }
    const wchar_t *f=!wcsncmp(buf,L"\\\\?\\",4)?buf+4:buf;
    if (!(f[1]==L':' && f[2]==L'\\')) return FALSE;
    if (wcspbrk(f+3,L":/\"<>|\r\n") || wcsstr(f,L"..")) return FALSE;
    return wcslen(f)>=3;
}

// First boundary .exe end (next char NUL/space/tab) in an unquoted command
// or image path: folder segments like Foo.exe.dir are skipped, matching
// resolved_folder and the Blood-side uninstall_exe_path scan.
static const wchar_t *exe_token_end(const wchar_t *s) {
    const wchar_t *scan=s;
    for (;;) {
        const wchar_t *e=StrStrIW(scan,L".exe");
        if (!e) return NULL;
        const wchar_t *end=e+4;
        if (!*end || *end==L' ' || *end==L'\t') return end;
        scan=e+4;
    }
}

static BOOL executable(const wchar_t *cmd, wchar_t *exe, const wchar_t **args) {
    BOOL quoted=*cmd==L'"';
    const wchar_t *start=cmd+quoted;
    const wchar_t *end=quoted ? wcschr(start,L'"') : exe_token_end(start);
    if (!end) return FALSE;
    if (end-start<7 || end-start>=MAX_PATH || _wcsnicmp(end-4,L".exe",4)) return FALSE;
    *args=end+quoted;
    if (**args && **args!=L' ' && **args!=L'\t') return FALSE;
    while (**args==L' ' || **args==L'\t') ++*args;
    wcsncpy_s(exe,MAX_PATH,start,end-start);
    const wchar_t *base=PathFindFileNameW(exe);
    BOOL uninstall_arg=!_wcsicmp(*args,L"/uninstall") || !_wcsicmp(*args,L"-uninstall") ||
        !_wcsicmp(*args,L"--uninstall") || !_wcsicmp(*args,L"uninstall");
    if (_wcsnicmp(base,L"unins",5) &&
        !(StrStrIW(base,L"setup") && (uninstall_arg || !_wcsnicmp(*args,L"/uninstall ",11) ||
          !_wcsnicmp(*args,L"--uninstall ",12) || !_wcsnicmp(*args,L"/U {",4))) &&
        !(uninstall_arg && (StrStrIW(base,L"vc_redist.") || StrStrIW(base,L"windowsdesktop-runtime-"))) &&
        !(!_wcsicmp(base,L"Update.exe") && StrStrIW(*args,L"--uninstall")) &&
        !(!_wcsicmp(base,L"steam.exe") && !_wcsnicmp(*args,L"steam://uninstall/",18) &&
          (*args)[18] && wcsspn(*args+18,L"0123456789")==wcslen(*args+18))) return FALSE;
    return canonical_target(exe,FALSE);
}

// Auto-scale inputs (owner P0): logical processors and physical RAM are the
// only machine facts the Blood layer derives worker counts, cache bounds and
// work chunks from. No host constants live here or in the derivations.
DWORD bleep_logical_processors(void) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors ? info.dwNumberOfProcessors : 1;
}

uint64_t bleep_total_phys_mb(void) {
    MEMORYSTATUSEX status;
    status.dwLength = sizeof status;
    if (!GlobalMemoryStatusEx(&status)) return 0;
    return (uint64_t)(status.ullTotalPhys / (1024ULL * 1024ULL));
}

int bleep_access(void) {
    DWORD enabled=0,size=sizeof enabled;
    LONG rc=RegGetValueW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System",
        L"EnableLUA",RRF_RT_REG_DWORD|RRF_SUBKEY_WOW6464KEY,NULL,&enabled,&size);
    int policy=rc ? 0 : enabled ? 2 : 4;
    return policy | (IsUserAnAdmin() ? 1 : 0);
}

// With UAC disabled there is no linked token. Restrict our own token only.
static HANDLE limited_token(HANDLE self) {
    BYTE admin[SECURITY_MAX_SID_SIZE],medium[SECURITY_MAX_SID_SIZE];
    DWORD n=sizeof admin;
    SID_AND_ATTRIBUTES deny={admin,0};
    TOKEN_MANDATORY_LABEL label={{medium,SE_GROUP_INTEGRITY}};
    HANDLE token=NULL;
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid,NULL,admin,&n)) return NULL;
    n=sizeof medium;
    if (!CreateWellKnownSid(WinMediumLabelSid,NULL,medium,&n) ||
        !CreateRestrictedToken(self,DISABLE_MAX_PRIVILEGE|LUA_TOKEN,1,&deny,0,NULL,0,NULL,&token))
        return NULL;
    if (!SetTokenInformation(token,TokenIntegrityLevel,&label,sizeof label+n)) {
        CloseHandle(token);
        return NULL;
    }
    return token;
}

// UAC links an elevated process to the same user's filtered token.
static HANDLE standard_token(void) {
    HANDLE self;
    TOKEN_LINKED_TOKEN pair;
    struct { TOKEN_MANDATORY_LABEL label; BYTE sid[SECURITY_MAX_SID_SIZE]; } info;
    DWORD size;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY|TOKEN_DUPLICATE|TOKEN_ADJUST_DEFAULT|TOKEN_ASSIGN_PRIMARY|TOKEN_IMPERSONATE,&self)) return NULL;
    BOOL ok=GetTokenInformation(self,TokenLinkedToken,&pair,sizeof pair,&size);
    if (!ok) pair.LinkedToken=limited_token(self);
    CloseHandle(self);
    if (!pair.LinkedToken) return NULL;
    if (!GetTokenInformation(pair.LinkedToken,TokenIntegrityLevel,&info,sizeof info,&size) ||
        *GetSidSubAuthority(info.label.Label.Sid,0)>SECURITY_MANDATORY_MEDIUM_RID) {
        CloseHandle(pair.LinkedToken);
        return NULL;
    }
    if (!ImpersonateLoggedOnUser(pair.LinkedToken)) {
        CloseHandle(pair.LinkedToken);
        return NULL;
    }
    BOOL admin=IsUserAnAdmin();
    if (!RevertToSelf()) RaiseFailFastException(NULL,NULL,0);
    if (admin) {
        CloseHandle(pair.LinkedToken);
        return NULL;
    }
    return pair.LinkedToken;
}

static HANDLE vendor_process;
static ULONGLONG vendor_spawn_tick;
static volatile LONG bl_launch_cancel = 0;
int bleep_vendor_state(int reset) {
    if (!vendor_process) return 0;
    if (!reset && WaitForSingleObject(vendor_process,0)==WAIT_TIMEOUT) return 1;
    DWORD code=0;
    GetExitCodeProcess(vendor_process,&code);
    /* A setup stub can exit within milliseconds while its child uninstaller
       keeps working. Report "no process" briefly (keeping the handle) so
       callers keep waiting on registration quiescence instead of declaring
       a final end state on the stub exit. */
    if (!reset && code==ERROR_SUCCESS && vendor_spawn_tick &&
        GetTickCount64()-vendor_spawn_tick < 4000) return 0;
    CloseHandle(vendor_process);
    vendor_process=NULL;
    vendor_spawn_tick=0;
    return reset ? 0 : (code==ERROR_SUCCESS_REBOOT_REQUIRED || code==ERROR_SUCCESS_REBOOT_INITIATED) ? 3 : 2;
}

// Bounded wait on the launched vendor uninstaller. Mirrors bleep_msi_result codes:
// 0 = no process, 3 = still running, 1 = exited, 2 = reboot-required exit.
int bleep_wait_vendor(DWORD ms) {
    if (!vendor_process) return 0;
    if (WaitForSingleObject(vendor_process,ms)==WAIT_TIMEOUT) return 3;
    DWORD code=0;
    GetExitCodeProcess(vendor_process,&code);
    CloseHandle(vendor_process);
    vendor_process=NULL;
    vendor_spawn_tick=0;
    return code==ERROR_SUCCESS_REBOOT_REQUIRED || code==ERROR_SUCCESS_REBOOT_INITIATED ? 2 : 1;
}

void bleep_sleep(DWORD ms) {
    Sleep(ms);
}

static int start_standard(const wchar_t *exe,const wchar_t *args) {
    HANDLE token=standard_token();
    if (!token) return -2;
    wchar_t line[2200],cwd[MAX_PATH];
    swprintf(line,2200,L"\"%ls\" %ls",exe,args);
    wcscpy_s(cwd,MAX_PATH,exe);
    PathRemoveFileSpecW(cwd);
    STARTUPINFOW si={sizeof si};
    PROCESS_INFORMATION pi={0};
    BOOL ok=CreateProcessAsUserW(token,exe,line,NULL,NULL,FALSE,CREATE_UNICODE_ENVIRONMENT,NULL,cwd,&si,&pi);
    if (!ok && GetLastError()==ERROR_PRIVILEGE_NOT_HELD) {
        swprintf(line,2200,L"\"%ls\" %ls",exe,args);
        ok=CreateProcessWithTokenW(token,0,exe,line,CREATE_UNICODE_ENVIRONMENT,NULL,cwd,&si,&pi);
    }
    DWORD error=GetLastError();
    CloseHandle(token);
    if (!ok) return error==ERROR_ELEVATION_REQUIRED ? -4 : -2;
    CloseHandle(pi.hThread);
    vendor_process=pi.hProcess;
    vendor_spawn_tick=GetTickCount64();
    return 1;
}

#include <wintrust.h>
#include <softpub.h>

static void normalize_loc(const wchar_t *in,wchar_t *out,DWORD cap);
static BOOL resolved_folder(HKEY key,const wchar_t *src,const wchar_t *name,wchar_t *out,DWORD cap,BOOL fallbacks);
static void deregister_msi_product(const wchar_t *guid);
static BOOL owned_folder(HKEY key,const wchar_t *path,const wchar_t *name,BOOL machine,const wchar_t *src,const wchar_t *known);

static void normalize_publisher(wchar_t *s) {
    wchar_t *out=s;
    for (;*s;s++) if (*s!=L' ' && *s!=L',' && *s!=L'.') *out++=*s;
    *out=0;
}

// A custom install root is not evidence of a per-user installation.
// Match the publisher of the signed binary to the machine registration.
static BOOL signed_uninstaller(HKEY key,const wchar_t *exe,const wchar_t *args,HANDLE file,BOOL explicit_admin,const wchar_t *expected_dir) {
    wchar_t publisher[512],signer[512],folder[MAX_PATH],parent[MAX_PATH];
    DWORD cb=sizeof folder;
    wchar_t norm[MAX_PATH];
    if (*args || _wcsnicmp(PathFindFileNameW(exe),L"unins",5) ||
        RegGetValueW(key,NULL,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ|RRF_NOEXPAND,NULL,folder,&cb)) return FALSE;
    normalize_loc(folder,norm,MAX_PATH);
    wcscpy_s(parent,MAX_PATH,exe);
    if (!PathRemoveFileSpecW(parent) || _wcsicmp(expected_dir?expected_dir:norm,parent)) return FALSE;
    cb=sizeof publisher;
    if (RegGetValueW(key,NULL,L"Publisher",RRF_RT_REG_SZ,NULL,publisher,&cb)) return FALSE;

    WINTRUST_FILE_INFO info={sizeof info};
    info.pcwszFilePath=exe;
    info.hFile=file;
    WINTRUST_DATA trust={sizeof trust};
    trust.dwUIChoice=WTD_UI_NONE;
    trust.dwUnionChoice=WTD_CHOICE_FILE;
    trust.pFile=&info;
    trust.dwStateAction=WTD_STATEACTION_VERIFY;
    trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID policy=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    BOOL matches=FALSE;
    if (WinVerifyTrust(NULL,&policy,&trust)==ERROR_SUCCESS) {
        CRYPT_PROVIDER_DATA *data=WTHelperProvDataFromStateData(trust.hWVTStateData);
        CRYPT_PROVIDER_SGNR *chain=data?WTHelperGetProvSignerFromChain(data,0,FALSE,0):NULL;
        CRYPT_PROVIDER_CERT *cert=chain?WTHelperGetProvCertFromChain(chain,0):NULL;
        if (cert && cert->pCert && CertGetNameStringW(cert->pCert,CERT_NAME_SIMPLE_DISPLAY_TYPE,0,NULL,signer,512)>1) {
            normalize_publisher(publisher);
            normalize_publisher(signer);
            matches=*signer && (explicit_admin || (*publisher && !_wcsicmp(publisher,signer)));
        }
    }
    trust.dwStateAction=WTD_STATEACTION_CLOSE;
    WinVerifyTrust(NULL,&policy,&trust);
    return matches;
}

static BOOL verified_renamed(const wchar_t *from,const wchar_t *to) {
    for (int attempt=0;attempt<=20;attempt++) {
        DWORD err=ERROR_SUCCESS;
        HANDLE h=CreateFileW(from,DELETE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
            OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        if (h==INVALID_HANDLE_VALUE) err=GetLastError();
        else {
            wchar_t final[MAX_PATH];
            DWORD n=GetFinalPathNameByHandleW(h,final,MAX_PATH,FILE_NAME_NORMALIZED);
            BOOL ok=n>4 && n<MAX_PATH && !wcsncmp(final,L"\\\\?\\",4) && !_wcsicmp(final+4,from);
            if (ok) {
                size_t bytes=wcslen(to)*sizeof(wchar_t);
                FILE_RENAME_INFO *info=calloc(1,sizeof(FILE_RENAME_INFO)+bytes+sizeof(wchar_t));
                if (info) {
                    info->ReplaceIfExists=FALSE;
                    info->RootDirectory=NULL;
                    info->FileNameLength=bytes;
                    memcpy(info->FileName,to,bytes+sizeof(wchar_t));
                    ok=SetFileInformationByHandle(h,FileRenameInfo,info,
                        (DWORD)(sizeof(FILE_RENAME_INFO)+bytes+sizeof(wchar_t)));
                    free(info);
                }
            }
            if (!ok) err=GetLastError();
            CloseHandle(h);
            if (ok) return TRUE;
        }
        if (err!=ERROR_ACCESS_DENIED && err!=ERROR_SHARING_VIOLATION) return FALSE;
        if (attempt<20) Sleep(100);
    }
    return FALSE;
}

static BYTE lower_ascii(BYTE c) { return c>='A' && c<='Z' ? (BYTE)(c+32) : c; }

// Nullsoft (NSIS) uninstallers take /S; Inno Setup takes /VERYSILENT etc.
static BOOL nsis_uninstaller(const wchar_t *exe) {
    HANDLE h=CreateFileW(exe,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
        OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (h==INVALID_HANDLE_VALUE) return FALSE;
    const DWORD cap=1<<20;
    BYTE *buf=malloc(cap);
    if (!buf) { CloseHandle(h); return FALSE; }
    DWORD n=0;
    BOOL ok=ReadFile(h,buf,cap,&n,NULL);
    CloseHandle(h);
    BOOL nsis=FALSE;
    static const char tag[]="Nullsoft";
    if (ok && n>=16) {
        for (DWORD i=0;i+16<=n && !nsis;i++) {
            BOOL ascii=TRUE,wide=TRUE;
            for (int j=0;j<8;j++) {
                if (lower_ascii(buf[i+j])!=(BYTE)tag[j]) ascii=FALSE;
                if (lower_ascii(buf[i+2*j])!=(BYTE)tag[j] || buf[i+2*j+1]!=0) wide=FALSE;
            }
            if (ascii || wide) nsis=TRUE;
        }
    }
    free(buf);
    return nsis;
}

static int launch_registered(HWND owner,const wchar_t *src,const wchar_t *name,const wchar_t *cmd,int launch,BOOL silent,BOOL use_quiet) {
    wchar_t exe[MAX_PATH];
    const wchar_t *args;
    if (!*cmd) return -21;
    if (wcslen(name)>500 || wcslen(cmd)>1800 || wcspbrk(cmd,L"\r\n") || !executable(cmd,exe,&args)) return -22;
    BOOL machine=!wcsncmp(src,L"HKLM\\",5);
    BOOL custom=!(under(exe,CSIDL_PROGRAM_FILES,L"\\") || under(exe,CSIDL_PROGRAM_FILESX86,L"\\"));

    wchar_t drive[]={exe[0],L':',L'\\',0};
    if (GetDriveTypeW(drive)!=DRIVE_FIXED) return 0;
    HKEY key=registration(src,name,KEY_READ);
    if (!key) return 0;
    BOOL ok=field(key,L"UninstallString",cmd);
    if (!ok || !launch) { RegCloseKey(key); return ok; }

    wchar_t folder[MAX_PATH];
    normalize_loc(field_value(key,L"InstallLocation"),folder,MAX_PATH);
    if (!*folder) {
        wchar_t resolved[MAX_PATH];
        // No service/process fallbacks on the launch path: folder evidence
        // for spawning comes from ARP stages only (owned gate below still
        // applies); full enumeration here froze launches for blank-loc apps.
        if (resolved_folder(key,src,name,resolved,MAX_PATH,FALSE)) wcscpy_s(folder,MAX_PATH,resolved);
    }
    if (!*folder || !owned_folder(key,folder,name,machine,src,NULL)) { RegCloseKey(key); return 0; }

    // Explicit quiet mode (--silent batch): prefer the registered
    // QuietUninstallString over the UninstallString heuristic. The swap
    // happens before the signing gate below, so the quiet executable
    // faces the same `custom` trust check as the interactive one.
    wchar_t qcmd[2048]={0};
    const wchar_t *qargs=NULL;
    BOOL have_quiet=FALSE;
    if (silent && use_quiet) {
        const wchar_t *qv=field_value(key,L"QuietUninstallString");
        if (*qv && wcslen(qv)<2048 && !wcspbrk(qv,L"\r\n")) {
            wcscpy_s(qcmd,2048,qv);
            wchar_t qexe[MAX_PATH];
            if (executable(qcmd,qexe,&qargs)) {
                wcscpy_s(exe,MAX_PATH,qexe);
                args=qargs;
                have_quiet=TRUE;
                // The signing gate below keys off `custom`: re-derive it
                // for the swapped quiet executable, not the original one.
                custom=!(under(exe,CSIDL_PROGRAM_FILES,L"\\") || under(exe,CSIDL_PROGRAM_FILESX86,L"\\"));
            }
        }
    }

    HANDLE file=INVALID_HANDLE_VALUE;
    BOOL trusted=machine && !custom;
    if (custom || launch==2) {
        file=CreateFileW(exe,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        if (file==INVALID_HANDLE_VALUE) { RegCloseKey(key); return 0; }
        trusted=signed_uninstaller(key,exe,args,file,launch==2,NULL);
        CloseHandle(file);
        file=INVALID_HANDLE_VALUE;
    }
    RegCloseKey(key);
    if (launch==2 && !trusted) { CloseHandle(file); return -26; }
    /* Never spawn a second vendor while a previously launched one is still
       tracked (e.g. dialog closed mid-uninstall, handle kept): -999 tells
       the caller to retry once the prior vendor exits. Peek instead of
       probing the handle directly: during the 4s fast-stub grace
       bleep_vendor_state(0) still reports the tracked process (a setup
       stub exits in milliseconds while its child uninstaller works), so
       the grace window must not fall through and spawn a second vendor.
       vendor_process stays set through the grace; the peek clears it
       only once the grace has passed and the process has exited. */
    if (bleep_vendor_state(0)==1 || vendor_process) return -999;
    bleep_vendor_state(1);
    if (InterlockedCompareExchange(&bl_launch_cancel,0,0)) return -991;
    if (launch==3) {
        if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);
        return start_standard(exe,args);
    }
    const wchar_t *base=PathFindFileNameW(exe);
    // A registered quiet string already carries its silent switches: run
    // it hidden as-is and never stack the Inno/NSIS heuristic on top.
    BOOL can_silent=silent && !have_quiet && !_wcsnicmp(base,L"unins",5) && !*args;
    const wchar_t *silent_args=can_silent ?
        (nsis_uninstaller(exe) ? L"/S" : L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART") : NULL;
    SHELLEXECUTEINFOW run={sizeof run};
    run.hwnd=owner;
    run.fMask=SEE_MASK_FLAG_NO_UI|SEE_MASK_NOASYNC|SEE_MASK_NOCLOSEPROCESS;
    run.lpFile=exe;
    run.lpParameters=can_silent ? silent_args : args;
    run.nShow=(can_silent || have_quiet) ? SW_HIDE : SW_SHOWNORMAL;
    if (trusted && (custom || launch==2) && !IsUserAnAdmin()) run.lpVerb=L"runas";
    if (InterlockedCompareExchange(&bl_launch_cancel,0,0)) return -991;
    BOOL started=ShellExecuteExW(&run);
    DWORD error=GetLastError();
    if (!started || !run.hProcess) return error==ERROR_CANCELLED ? -1 : -28;
    vendor_process=run.hProcess;
    vendor_spawn_tick=GetTickCount64();
    return 1;
}

int bleep_uninstall(uint64_t hwnd,const wchar_t *src,const wchar_t *name,const wchar_t *cmd,int launch) {
    HWND owner=IsWindow((HWND)(uintptr_t)hwnd) ? (HWND)(uintptr_t)hwnd : NULL;
    return launch_registered(owner,src,name,cmd,launch,FALSE,FALSE);
}

int bleep_uninstall_silent(uint64_t hwnd,const wchar_t *src,const wchar_t *name,const wchar_t *cmd,int launch) {
    HWND owner=IsWindow((HWND)(uintptr_t)hwnd) ? (HWND)(uintptr_t)hwnd : NULL;
    return launch_registered(owner,src,name,cmd,launch,TRUE,FALSE);
}

// Explicit --silent batch: prefer QuietUninstallString, else the same
// Inno/NSIS heuristic as bleep_uninstall_silent. Unknown vendors stay
// interactive (no silent switches are invented for them).
int bleep_uninstall_quiet(uint64_t hwnd,const wchar_t *src,const wchar_t *name,const wchar_t *cmd,int launch) {
    HWND owner=IsWindow((HWND)(uintptr_t)hwnd) ? (HWND)(uintptr_t)hwnd : NULL;
    return launch_registered(owner,src,name,cmd,launch,TRUE,TRUE);
}

// Asynchronous standard-uninstaller launch on a worker thread (mirrors the
// force/purge workers below): the optional restore point
// (SRSetRestorePointW is seconds-slow) and the launch gates run off the UI
// thread, and the GUI polls bleep_uninstall_status. Status 3 = still
// running (own worker); start returns -999 while a previous launch
// worker is alive (Blood retries next tick, never polls busy). -991 =
// cancelled before launch (bleep_uninstall_cancel). Any other status
// value is the bleep_uninstall return code (never 3 by construction:
// launch_registered returns 1, 0, or a negative emit). The worker is
// uninterruptible until it returns: closing the depth window stops
// polling; bleep_uninstall_cancel (set on close/cancel) aborts the
// launch if it has not spawned yet.
typedef struct {
    uint64_t hwnd;
    wchar_t src[512], name[512], cmd[2048], restore_desc[256];
    int launch;
} BlLaunchJob;

static HANDLE bl_launch_worker = NULL;
static int bl_launch_result = 0;

int bleep_uninstall_cancel(void) {
    InterlockedExchange(&bl_launch_cancel, 1);
    return 1;
}

static unsigned __stdcall bl_restore_thread_fn(void *arg) {
    wchar_t *desc = (wchar_t *)arg;
    (void)bleep_restore_point(desc);
    free(desc);
    return 0;
}

static unsigned __stdcall bl_launch_worker_fn(void *arg) {
    BlLaunchJob *job = (BlLaunchJob *)arg;
    if (InterlockedCompareExchange(&bl_launch_cancel, 0, 0)) { free(job); return (unsigned)-991; }
    HWND owner = IsWindow((HWND)(uintptr_t)job->hwnd) ? (HWND)(uintptr_t)job->hwnd : NULL;
    int rc = launch_registered(owner, job->src, job->name, job->cmd, job->launch, FALSE, FALSE);
    // Restore point AFTER the vendor launch is already running, on a
    // detached thread: it must never occupy the launch worker (the next
    // app's launch would spin on -999 behind a minutes-long VSS call).
    // A failed restore here cannot un-launch anything; result ignored.
    if (rc == 1 && job->restore_desc[0]) {
        wchar_t *desc = _wcsdup(job->restore_desc);
        if (desc) {
            uintptr_t rh = _beginthreadex(NULL, 0, bl_restore_thread_fn, desc, 0, NULL);
            if (rh) CloseHandle((HANDLE)rh); else free(desc);
        }
    }
    free(job);
    return (unsigned)rc;
}

int bleep_uninstall_start(uint64_t hwnd, const wchar_t *src, const wchar_t *name, const wchar_t *cmd, int launch, const wchar_t *restore_desc) {
    if (bl_launch_worker) {
        if (WaitForSingleObject(bl_launch_worker, 0) == WAIT_TIMEOUT) return -999;
        CloseHandle(bl_launch_worker);
        bl_launch_worker = NULL;
        bl_launch_result = 0;
    }
    BlLaunchJob *job = (BlLaunchJob *)malloc(sizeof(*job));
    if (!job) return 0;
    job->hwnd = hwnd;
    job->launch = launch;
    wcsncpy_s(job->src, 512, src ? src : L"", 511);
    wcsncpy_s(job->name, 512, name ? name : L"", 511);
    wcsncpy_s(job->cmd, 2048, cmd ? cmd : L"", 2047);
    wcsncpy_s(job->restore_desc, 256, restore_desc ? restore_desc : L"", 255);
    InterlockedExchange(&bl_launch_cancel, 0);
    uintptr_t h = _beginthreadex(NULL, 0, bl_launch_worker_fn, job, 0, NULL);
    if (!h) { free(job); return 0; }
    bl_launch_worker = (HANDLE)h;
    return 3;
}

int bleep_uninstall_status(void) {
    if (!bl_launch_worker) return bl_launch_result;
    if (WaitForSingleObject(bl_launch_worker, 0) == WAIT_TIMEOUT) return 3;
    DWORD code = 0;
    int rc = GetExitCodeThread(bl_launch_worker, &code) ? (int)code : -1;
    CloseHandle(bl_launch_worker);
    bl_launch_worker = NULL;
    bl_launch_result = rc;
    return rc;
}

int bleep_removed(const wchar_t *source,const wchar_t *code) {
    return removed(source,code);
}
static void normalize_loc(const wchar_t *in,wchar_t *out,DWORD cap) {
    const wchar_t *src=in?in:L"";
    wchar_t raw[4096];
    DWORD n=ExpandEnvironmentStringsW(src,raw,4096);
    if (!n || n>4096 || n>cap) {
        if (src!=out) wcsncpy_s(out,cap,src,cap-1);
    } else wcscpy_s(out,cap,raw);
    for (wchar_t *p=out;*p;p++) if (*p==L'/') *p=L'\\';
    wchar_t *s=out;
    while (*s==L' '||*s==L'"'||*s==L'\t'||*s==L'\r'||*s==L'\n') s++;
    wchar_t *e=s+wcslen(s);
    while (e>s && (e[-1]==L' '||e[-1]==L'"'||e[-1]==L'\\'||e[-1]==L'\t'||e[-1]==L'\r'||e[-1]==L'\n')) *--e=0;
    if (s!=out) memmove(out,s,(wcslen(s)+1)*sizeof *out);
}

#define INITGUID
#include <initguid.h>
#include <knownfolders.h>

static BOOL kf_path(wchar_t *out, const GUID *id) {
    PWSTR p=NULL;
    if (FAILED(SHGetKnownFolderPath(id,0,NULL,&p)) || !p) return FALSE;
    wcsncpy_s(out,MAX_PATH,p,MAX_PATH-1);
    CoTaskMemFree(p);
    return TRUE;
}

static BOOL tail_after(const wchar_t *full,const wchar_t *base,wchar_t *out,DWORD cap) {
    size_t n=wcslen(base);
    if (_wcsnicmp(full,base,n) || full[n]!=L'\\') return FALSE;
    wcsncpy_s(out,cap,full+n+1,cap-1);
    return TRUE;
}

static BOOL prefix_any_user(const wchar_t *p,const wchar_t *users_root,const wchar_t *tail) {
    size_t n=wcslen(users_root);
    if (_wcsnicmp(p,users_root,n) || p[n]!=L'\\') return FALSE;
    const wchar_t *rest=p+n+1;
    const wchar_t *sep=wcschr(rest,L'\\');
    if (!sep) return FALSE;
    const wchar_t *sub=sep+1;
    size_t t=wcslen(tail);
    return !_wcsnicmp(sub,tail,t) && (!sub[t] || sub[t]==L'\\');
}

static BOOL exact_any_user(const wchar_t *p,const wchar_t *users_root,const wchar_t *tail) {
    size_t n=wcslen(users_root);
    if (_wcsnicmp(p,users_root,n) || p[n]!=L'\\') return FALSE;
    const wchar_t *rest=p+n+1;
    const wchar_t *sep=wcschr(rest,L'\\');
    if (!sep || sep==rest) return FALSE;
    return !_wcsicmp(sep+1,tail);
}

static BOOL final_path_of(const wchar_t *p,wchar_t *out,DWORD cap);
static BOOL protected_install_dir(const wchar_t *p) {
    if (!p || !*p) return TRUE;
    if (p[0]==L'\\' && p[1]==L'\\') {
        wchar_t fin[MAX_PATH];
        if (final_path_of(p,fin,MAX_PATH) && fin[1]==L':' && fin[2]==L'\\') return protected_install_dir(fin);
        // Non-local UNC targets are never force-eligible: renaming or
        // scheduling deletion over SMB must not happen from ARP data.
        return TRUE;
    }
    if (wcslen(p)<5 || p[1]!=L':' || p[2]!=L'\\') return TRUE;
    {
        wchar_t fin[MAX_PATH];
        if (final_path_of(p,fin,MAX_PATH) && _wcsicmp(fin,p) && fin[1]==L':' && fin[2]==L'\\' &&
            protected_install_dir(fin)) return TRUE;
    }
    wchar_t drive[4]={p[0],L':',L'\\',0};
    if (!_wcsicmp(p,drive)) return TRUE;
    wchar_t win[MAX_PATH],pf[MAX_PATH],pf86[MAX_PATH],common[MAX_PATH],common86[MAX_PATH],
        pd[MAX_PATH],la[MAX_PATH],ap[MAX_PATH],prof[MAX_PATH],pub[MAX_PATH];
    if (!GetSystemWindowsDirectoryW(win,MAX_PATH) ||
        !kf_path(pf,&FOLDERID_ProgramFiles) || !kf_path(pf86,&FOLDERID_ProgramFilesX86) ||
        !kf_path(common,&FOLDERID_ProgramFilesCommon) || !kf_path(common86,&FOLDERID_ProgramFilesCommonX86) ||
        !kf_path(pd,&FOLDERID_ProgramData) || !kf_path(la,&FOLDERID_LocalAppData) ||
        !kf_path(ap,&FOLDERID_RoamingAppData) || !kf_path(prof,&FOLDERID_Profile) ||
        !kf_path(pub,&FOLDERID_Public)) return TRUE;
    const wchar_t *exact[]={win,pf,pf86,common,common86,pd,la,ap,prof,pub};
    for (int i=0;i<10;i++) if (!_wcsicmp(p,exact[i])) return TRUE;
    wchar_t blocked[16][MAX_PATH];
    int count=0;
    const wchar_t *prefix[]={win,common,common86};
    for (int i=0;i<3;i++) {
        size_t n=wcslen(prefix[i]);
        if (!_wcsnicmp(p,prefix[i],n) && p[n]==L'\\') return TRUE;
    }
    swprintf(blocked[count++],MAX_PATH,L"%ls\\Microsoft",pd);
    swprintf(blocked[count++],MAX_PATH,L"%ls\\Microsoft",la);
    swprintf(blocked[count++],MAX_PATH,L"%ls\\Microsoft",ap);
    for (int i=0;i<count;i++) {
        size_t n=wcslen(blocked[i]);
        if (!_wcsicmp(p,blocked[i]) || (!_wcsnicmp(p,blocked[i],n) && p[n]==L'\\')) return TRUE;
    }
    // Generalize profile-relative protected folders to every user account on this machine.
    wchar_t users_root[MAX_PATH];
    wcscpy_s(users_root,MAX_PATH,prof);
    if (!PathRemoveFileSpecW(users_root)) return TRUE;
    const GUID *sensitive[]={&FOLDERID_Documents,&FOLDERID_Desktop,&FOLDERID_Pictures,&FOLDERID_Videos,&FOLDERID_Music,&FOLDERID_Downloads};
    for (int i=0;i<6;i++) {
        wchar_t folder[MAX_PATH],rel[MAX_PATH];
        if (kf_path(folder,sensitive[i]) && tail_after(folder,prof,rel,MAX_PATH))
            if (prefix_any_user(p,users_root,rel)) return TRUE;
    }
    wchar_t rel_la[MAX_PATH],rel_ap[MAX_PATH],tmp[MAX_PATH];
    if (exact_any_user(p,users_root,L"") || exact_any_user(p,users_root,L"AppData")) return TRUE;
    if (tail_after(la,prof,rel_la,MAX_PATH) && tail_after(ap,prof,rel_ap,MAX_PATH)) {
        swprintf(tmp,MAX_PATH,L"%ls\\Microsoft",rel_la);
        if (prefix_any_user(p,users_root,tmp)) return TRUE;
        swprintf(tmp,MAX_PATH,L"%ls\\Microsoft",rel_ap);
        if (prefix_any_user(p,users_root,tmp)) return TRUE;
    }
    const wchar_t *profile_rel[]={L".config",L".local\\share",L"scoop"};
    for (int i=0;i<3;i++) if (prefix_any_user(p,users_root,profile_rel[i])) return TRUE;
    // Default relative profile names stay protected even when this user redirected their known folders.
    const wchar_t *defaults[]={L"Documents",L"Desktop",L"Pictures",L"Videos",L"Music",L"Downloads",
        L"AppData\\Local\\Microsoft",L"AppData\\Roaming\\Microsoft"};
    for (int i=0;i<8;i++) if (prefix_any_user(p,users_root,defaults[i])) return TRUE;
    // WindowsApps subfolders are OS-managed package roots, never force targets.
    swprintf(tmp,MAX_PATH,L"%ls\\WindowsApps",pf);
    { size_t n=wcslen(tmp); if (!_wcsnicmp(p,tmp,n) && (p[n]==0 || p[n]==L'\\')) return TRUE; }
    swprintf(tmp,MAX_PATH,L"%ls\\WindowsApps",pf86);
    { size_t n=wcslen(tmp); if (!_wcsnicmp(p,tmp,n) && (p[n]==0 || p[n]==L'\\')) return TRUE; }
    return FALSE;
}
static BOOL deep_folder(const wchar_t *path) {
    size_t n=wcslen(path);
    if (n<5 || path[1]!=L':' || path[2]!=L'\\') return FALSE;
    int levels=0;
    for (size_t i=3;i<n;i++) if (path[i]==L'\\') levels++;
    return levels>=3;
}

static size_t norm_key(const wchar_t *s,wchar_t *out,size_t cap) {
    size_t n=0;
    for (;*s && n+1<cap;s++) {
        wchar_t c=*s;
        if ((c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||(c>=L'0'&&c<=L'9')) out[n++]=c;
    }
    out[n]=0;
    return n;
}

static BOOL stem_matches(const wchar_t *stem,const wchar_t *nk,const wchar_t *lk) {
    wchar_t sk[260];
    size_t sn=norm_key(stem,sk,260),nn=wcslen(nk),ln=wcslen(lk);
    if (sn<5) return FALSE;
    if (nn>=5 && (!_wcsicmp(sk,nk) || (sn>=6 && StrStrIW(nk,sk)) || (nn>=6 && StrStrIW(sk,nk)))) return TRUE;
    if (ln>=5 && (!_wcsicmp(sk,lk) || (sn>=6 && StrStrIW(lk,sk)) || (ln>=6 && StrStrIW(sk,lk)))) return TRUE;
    return FALSE;
}

static BOOL loose_match(const wchar_t *a,const wchar_t *b) {
    wchar_t x[512],y[512];
    size_t i=0,j=0;
    for (const wchar_t *p=a;*p && i<511;p++) if (*p!=L' ' && *p!=L'_' && *p!=L'-') x[i++]=*p;
    for (const wchar_t *p=b;*p && j<511;p++) if (*p!=L' ' && *p!=L'_' && *p!=L'-') y[j++]=*p;
    x[i]=y[j]=0;
    return i>=8 && !_wcsicmp(x,y);
}

// Canonicalize a registered path for comparison: expand env vars, unify
// separators, trim quotes/space/trailing slash, resolve . and .. segments.
static void canon_path(const wchar_t *in,wchar_t *out,DWORD cap) {
    wchar_t raw[4096];
    const wchar_t *src=in?in:L"";
    DWORD n=ExpandEnvironmentStringsW(src,raw,4096);
    if (!n || n>4096) wcsncpy_s(raw,4096,src,4095);
    raw[4095]=0;
    if (cap) out[0]=0;
    wcsncpy_s(out,cap,raw,cap?cap-1:0);
    for (wchar_t *p=out;*p;p++) if (*p==L'/') *p=L'\\';
    wchar_t *s=out;
    while (*s==L' '||*s==L'"'||*s==L'\t'||*s==L'\r'||*s==L'\n') s++;
    if (s!=out) memmove(out,s,(wcslen(s)+1)*sizeof *out);
    size_t len=wcslen(out);
    while (len>3 && (out[len-1]==L'\\'||out[len-1]==L' '||out[len-1]==L'"')) out[--len]=0;
    wchar_t full[4096];
    DWORD m=len?GetFullPathNameW(out,4096,full,NULL):0;
    if (m && m<4096) {
        wcsncpy_s(out,cap,full,cap?cap-1:0);
        for (wchar_t *p=out;*p;p++) if (*p==L'/') *p=L'\\';
        len=wcslen(out);
        while (len>3 && out[len-1]==L'\\') out[--len]=0;
    }
}

static BOOL final_path_of(const wchar_t *p,wchar_t *out,DWORD cap) {
    HANDLE h=CreateFileW(p,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
        OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h==INVALID_HANDLE_VALUE) return FALSE;
    wchar_t buf[MAX_PATH+4];
    DWORD n=GetFinalPathNameByHandleW(h,buf,MAX_PATH+4,0);
    CloseHandle(h);
    if (!n || n>=MAX_PATH+4) return FALSE;
    if (!wcsncmp(buf,L"\\\\?\\UNC\\",8)) { swprintf(out,cap,L"\\\\%ls",buf+8); return TRUE; }
    wcsncpy_s(out,cap,!wcsncmp(buf,L"\\\\?\\",4)?buf+4:buf,cap-1);
    return TRUE;
}

// Canonical equality; falls back to final targets so short-name and
// long-name spellings of an existing path still compare equal.
static BOOL paths_equal(const wchar_t *a,const wchar_t *b) {
    wchar_t ca[1024],cb[1024];
    canon_path(a,ca,1024);
    canon_path(b,cb,1024);
    if (!*ca || !*cb) return FALSE;
    if (!_wcsicmp(ca,cb)) return TRUE;
    wchar_t fa[MAX_PATH],fb[MAX_PATH];
    return final_path_of(ca,fa,MAX_PATH) && final_path_of(cb,fb,MAX_PATH) && !_wcsicmp(fa,fb);
}

// Canonical syntax check: path equals folder or lies under it.
static BOOL canon_under(const wchar_t *path,const wchar_t *folder) {
    wchar_t cp[1024],cf[1024];
    canon_path(path,cp,1024);
    canon_path(folder,cf,1024);
    size_t n=wcslen(cf);
    if (!n) return FALSE;
    return !_wcsnicmp(cp,cf,n) && (cp[n]==0 || cp[n]==L'\\');
}

static BOOL guid_shape_ok(const wchar_t *g) {
    if (!g || wcslen(g)!=38 || g[0]!=L'{' || g[37]!=L'}') return FALSE;
    for (int i=1;i<37;i++) {
        wchar_t c=g[i];
        if (i==9 || i==14 || i==19 || i==24) { if (c!=L'-') return FALSE; }
        else if (!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')||(c>=L'A'&&c<=L'F'))) return FALSE;
    }
    GUID id;
    return SUCCEEDED(CLSIDFromString(g,&id));
}

static BOOL guid_in_text(const wchar_t *s,wchar_t *out,DWORD cap) {
    if (!s) return FALSE;
    for (const wchar_t *p=s;*p;p++) {
        if (*p!=L'{') continue;
        if (wcslen(p)<38) return FALSE;
        wchar_t cand[40];
        wcsncpy_s(cand,40,p,38);
        if (guid_shape_ok(cand)) { wcsncpy_s(out,cap,cand,cap-1); return TRUE; }
    }
    return FALSE;
}

// MSI product GUID from the ARP subkey leaf, else UninstallString/ModifyPath,
// else the recovery record's original source.
static BOOL product_guid_of(HKEY key,const wchar_t *src,wchar_t *out,DWORD cap) {
    wchar_t buf[4096];
    if (src) {
        const wchar_t *leaf=src;
        for (const wchar_t *p=src;*p;p++) if (*p==L'\\') leaf=p+1;
        if (guid_shape_ok(leaf)) { wcsncpy_s(out,cap,leaf,cap-1); return TRUE; }
    }
    DWORD cb=sizeof buf;
    if (key && !RegGetValueW(key,NULL,L"UninstallString",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb) &&
        guid_in_text(buf,out,cap)) return TRUE;
    cb=sizeof buf;
    if (key && !RegGetValueW(key,NULL,L"ModifyPath",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb) &&
        guid_in_text(buf,out,cap)) return TRUE;
    if (src && guid_in_text(src,out,cap)) return TRUE;
    cb=sizeof buf;
    if (key && !RegGetValueW(key,NULL,L"BleepOriginalSource",RRF_RT_REG_SZ,NULL,buf,&cb)) {
        const wchar_t *leaf=buf;
        for (const wchar_t *p=buf;*p;p++) if (*p==L'\\') leaf=p+1;
        if (guid_shape_ok(leaf)) { wcsncpy_s(out,cap,leaf,cap-1); return TRUE; }
        if (guid_in_text(buf,out,cap)) return TRUE;
    }
    return FALSE;
}

// A candidate only counts when it is an existing, non-protected directory.
static BOOL try_candidate(const wchar_t *cand,wchar_t *out,DWORD cap) {
    wchar_t c[MAX_PATH];
    canon_path(cand,c,MAX_PATH);
    BOOL unc=c[0]==L'\\' && c[1]==L'\\';
    if (wcslen(c)<4 || (!unc && (c[1]!=L':' || c[2]!=L'\\'))) return FALSE;
    if (!canonical_target(c,TRUE) || protected_install_dir(c)) return FALSE;
    wcsncpy_s(out,cap,c,cap-1);
    return TRUE;
}

static BOOL command_exe(const wchar_t *cmd,wchar_t *exe,const wchar_t **args) {
    BOOL quoted=*cmd==L'"';
    const wchar_t *start=cmd+quoted;
    const wchar_t *end=quoted ? wcschr(start,L'"') : exe_token_end(start);
    if (!end) return FALSE;
    if (end-start<7 || end-start>=MAX_PATH || _wcsnicmp(end-4,L".exe",4)) return FALSE;
    *args=end+quoted;
    if (**args && **args!=L' ' && **args!=L'\t') return FALSE;
    wcsncpy_s(exe,MAX_PATH,start,end-start);
    wchar_t canon[MAX_PATH];
    canon_path(exe,canon,MAX_PATH);
    wcscpy_s(exe,MAX_PATH,canon);
    return canonical_target(exe,FALSE);
}

// Executable leaf stem matches the registered app name (same evidence
// classes as the folder *.exe scan in owned_folder_ev).
static BOOL exe_stem_matches(const wchar_t *exe,const wchar_t *name) {
    if (!exe || !name) return FALSE;
    const wchar_t *leaf=PathFindFileNameW(exe);
    const wchar_t *dot=wcschr(leaf,L'.');
    size_t fl=dot?(size_t)(dot-leaf):wcslen(leaf);
    if (fl<3 || fl>=MAX_PATH) return FALSE;
    wchar_t stem[MAX_PATH];
    wcsncpy_s(stem,MAX_PATH,leaf,fl);
    if (!_wcsnicmp(leaf,name,fl)) return TRUE;
    size_t ml=wcslen(name);
    if (ml>=fl+9 && !_wcsnicmp(leaf,name+ml-fl-9,fl)) return TRUE;
    wchar_t nk[520];
    size_t nn=norm_key(name,nk,520);
    return stem_matches(stem,nn?nk:L"",L"");
}

// Known self-uninstaller leaf shapes (Inno/NSIS): the exe carries its own
// identity as the folder's uninstaller even when its stem matches no app name.
static BOOL uninstaller_shaped(const wchar_t *exe) {
    if (!exe) return FALSE;
    const wchar_t *leaf=PathFindFileNameW(exe);
    return !_wcsnicmp(leaf,L"unins",5) || !_wcsnicmp(leaf,L"uninstall",9);
}

static BOOL parse_image_exe(const wchar_t *img,wchar_t *exe,DWORD cap) {
    if (!img || !*img) return FALSE;
    if (img[0]==L'"') {
        const wchar_t *e=wcschr(img+1,L'"');
        if (!e || (size_t)(e-(img+1))>=cap) return FALSE;
        wcsncpy_s(exe,cap,img+1,(size_t)(e-(img+1)));
        return TRUE;
    }
    const wchar_t *e=exe_token_end(img);
    if (!e || (size_t)(e-img)>=cap) return FALSE;
    wcsncpy_s(exe,cap,img,(size_t)(e-img));
    return TRUE;
}

// Last-resort folder evidence: a service whose binary leaf matches the app
// name. Covers MSI products that leave InstallLocation empty everywhere
// (e.g. voidtools Everything) while still registering a service in-folder.
static BOOL service_folder_candidate(const wchar_t *name,wchar_t *out,DWORD cap) {
    SC_HANDLE scm=OpenSCManagerW(NULL,NULL,SC_MANAGER_ENUMERATE_SERVICE);
    if (!scm) return FALSE;
    DWORD bytes=64*1024;
    BOOL found=FALSE;
    for (;;) {
        ENUM_SERVICE_STATUS_PROCESSW *st=malloc(bytes);
        if (!st) break;
        DWORD needed=0,count=0,resume=0;
        if (EnumServicesStatusExW(scm,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,(LPBYTE)st,bytes,&needed,&count,&resume,NULL)) {
            for (DWORD i=0;i<count && !found;i++) {
                wchar_t sub[512];
                if (_snwprintf_s(sub,512,_TRUNCATE,L"SYSTEM\\CurrentControlSet\\Services\\%ls",st[i].lpServiceName)<0) continue;
                wchar_t img[4096];
                DWORD icb=sizeof img;
                if (RegGetValueW(HKEY_LOCAL_MACHINE,sub,L"ImagePath",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,img,&icb)) continue;
                wchar_t exe[MAX_PATH];
                if (parse_image_exe(img,exe,MAX_PATH) && exe_stem_matches(exe,name)) {
                    wchar_t parent[MAX_PATH];
                    wcscpy_s(parent,MAX_PATH,exe);
                    if (PathRemoveFileSpecW(parent) && try_candidate(parent,out,cap)) found=TRUE;
                }
            }
            free(st);
            break;
        }
        free(st);
        if (GetLastError()!=ERROR_MORE_DATA || bytes>=16*1024*1024) break;
        bytes*=2;
    }
    CloseServiceHandle(scm);
    return found;
}

static BOOL process_folder_candidate(const wchar_t *name,wchar_t *out,DWORD cap) {
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (snap==INVALID_HANDLE_VALUE) return FALSE;
    PROCESSENTRY32W entry={sizeof entry};
    BOOL found=FALSE;
    for (BOOL next=Process32FirstW(snap,&entry);next && !found;next=Process32NextW(snap,&entry)) {
        if (entry.th32ProcessID==GetCurrentProcessId()) continue;
        HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);
        if (!proc) continue;
        wchar_t exe[MAX_PATH];
        DWORD n=MAX_PATH;
        BOOL ok=QueryFullProcessImageNameW(proc,0,exe,&n);
        CloseHandle(proc);
        if (!ok || !exe_stem_matches(exe,name)) continue;
        wchar_t parent[MAX_PATH];
        wcscpy_s(parent,MAX_PATH,exe);
        if (PathRemoveFileSpecW(parent) && try_candidate(parent,out,cap)) found=TRUE;
    }
    CloseHandle(snap);
    return found;
}

// Install-folder resolution, in order: ARP InstallLocation, MSI product
// InstallLocation, DisplayIcon parent (icon file must exist), Inno App Path,
// InstallDir, UninstallString exe parent quoted or unquoted (never msiexec;
// the exe file itself must exist), then service/process binary evidence
// (fallbacks, gated to apply paths by callers). Every candidate must be an
// existing non-protected directory.
static BOOL resolved_folder(HKEY key,const wchar_t *src,const wchar_t *name,wchar_t *out,DWORD cap,BOOL fallbacks) {
    wchar_t buf[4096];
    DWORD cb=sizeof buf;
    if (!RegGetValueW(key,NULL,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb) &&
        try_candidate(buf,out,cap)) return TRUE;
    wchar_t guid[40];
    if (product_guid_of(key,src,guid,40)) {
        DWORD n=(DWORD)(sizeof buf/sizeof buf[0]);
        if (MsiGetProductInfoW(guid,L"InstallLocation",buf,&n)==ERROR_SUCCESS &&
            try_candidate(buf,out,cap)) return TRUE;
    }
    cb=sizeof buf;
    if (!RegGetValueW(key,NULL,L"DisplayIcon",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb)) {
        wchar_t *q=buf;
        if (*q==L'"') { q++; wchar_t *e=wcschr(q,L'"'); if (e) *e=0; }
        else { wchar_t *comma=wcschr(q,L','); if (comma) *comma=0; }
        if (wcslen(q)>=7 && wcslen(q)<MAX_PATH && GetFileAttributesW(q)!=INVALID_FILE_ATTRIBUTES) {
            wchar_t parent[MAX_PATH];
            wcscpy_s(parent,MAX_PATH,q);
            if (PathRemoveFileSpecW(parent) && try_candidate(parent,out,cap)) return TRUE;
        }
    }
    cb=sizeof buf;
    if (!RegGetValueW(key,NULL,L"Inno Setup: App Path",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb) &&
        try_candidate(buf,out,cap)) return TRUE;
    cb=sizeof buf;
    if (!RegGetValueW(key,NULL,L"InstallDir",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb) &&
        try_candidate(buf,out,cap)) return TRUE;
    cb=sizeof buf;
    if (!RegGetValueW(key,NULL,L"UninstallString",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,buf,&cb) && *buf) {
        wchar_t exe[MAX_PATH];
        BOOL have=FALSE;
        if (buf[0]==L'"') {
            wchar_t *e=wcschr(buf+1,L'"');
            if (e && e-(buf+1)>0 && (size_t)(e-(buf+1))<MAX_PATH) {
                wcsncpy_s(exe,MAX_PATH,buf+1,(size_t)(e-(buf+1)));
                have=TRUE;
            }
        } else {
            // Unquoted: exe token ends at the first .exe whose next char is
            // space/tab/end (a folder segment like Foo.exe.dir is skipped).
            const wchar_t *scan=buf;
            while (!have) {
                const wchar_t *e=StrStrIW(scan,L".exe");
                if (!e) break;
                const wchar_t *end=e+4;
                if ((*end==0 || *end==L' ' || *end==L'\t') && (size_t)(end-buf)>=7 && (size_t)(end-buf)<MAX_PATH) {
                    wcsncpy_s(exe,MAX_PATH,buf,(size_t)(end-buf));
                    have=TRUE;
                } else scan=e+4;
            }
        }
        if (have && _wcsicmp(PathFindFileNameW(exe),L"msiexec.exe") && canonical_target(exe,FALSE)) {
            wchar_t parent[MAX_PATH];
            wcscpy_s(parent,MAX_PATH,exe);
            if (PathRemoveFileSpecW(parent) && try_candidate(parent,out,cap)) return TRUE;
        }
    }
    if (!fallbacks) return FALSE;
    if (service_folder_candidate(name,out,cap)) return TRUE;
    if (process_folder_candidate(name,out,cap)) return TRUE;
    return FALSE;
}

int bleep_resolve_folder(const wchar_t *src,const wchar_t *name,const wchar_t *location,wchar_t *out,DWORD cap) {
    if (!src || !name || !out || cap<MAX_PATH) return 0;
    if (location && *location && try_candidate(location,out,cap)) return 1;
    HKEY key=registration(src,name,KEY_READ);
    if (!key) return 0;
    // No service/process fallbacks: this resolver feeds trace/UI folder
    // evidence per app; enumerating all services+processes per blank-loc
    // app was the multi-second per-app dry-run cost.
    BOOL ok=resolved_folder(key,src,name,out,cap,FALSE);
    RegCloseKey(key);
    return ok;
}

static BOOL signed_uninstaller_proof(HKEY key,const wchar_t *path,const wchar_t *folder) {
    wchar_t cmd[2048],mapped[2048],exe[MAX_PATH];
    const wchar_t *args;
    DWORD cb=sizeof cmd;
    if (RegGetValueW(key,NULL,L"UninstallString",RRF_RT_REG_SZ,NULL,cmd,&cb)) return FALSE;
    size_t plen=wcslen(path),flen=wcslen(folder),clen=wcslen(cmd);
    BOOL quoted=*cmd==L'"';
    if (plen && clen>plen+(quoted?2:1) && !_wcsnicmp(cmd+quoted,path,plen) &&
        cmd[quoted+plen]==(quoted?L'"':L'\\') && flen+clen-plen-(quoted?1:0)<2048)
        swprintf(mapped,2048,L"%ls%ls%ls",folder,quoted?L"\"":L"",cmd+quoted+plen+(quoted?1:0));
    else wcscpy_s(mapped,2048,cmd);
    if (!executable(mapped,exe,&args)) return FALSE;
    HANDLE file=CreateFileW(exe,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
        OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok=signed_uninstaller(key,exe,args,file,FALSE,folder==path?NULL:folder);
    CloseHandle(file);
    return ok;
}

static BOOL owned_folder_ev(HKEY key,const wchar_t *path,const wchar_t *name,BOOL machine,const wchar_t *folder,const wchar_t *src,const wchar_t *known) {
    if (wcslen(name)<2 || wcslen(name)>120 || wcspbrk(name,L"\r\n\t") ||
        name[0]==L'.' || name[0]==L' ') return FALSE;
    const wchar_t *bad[]={L"Windows",L"Windows NT",L"Microsoft",L"Common Files",L"Program Files",L"Programs",
        L"Internet Explorer",L"ModifiableWindowsApps",L"System32",L"ProgramData"};
    for (int i=0;i<sizeof bad/sizeof *bad;i++) if (!_wcsicmp(name,bad[i])) return FALSE;
    wchar_t publisher[512];
    DWORD cb=sizeof publisher;
    if (!RegGetValueW(key,NULL,L"Publisher",RRF_RT_REG_SZ,NULL,publisher,&cb) &&
        (StrStrIW(publisher,L"Microsoft") || !_wcsicmp(publisher,L"Microsoft Corporation"))) return FALSE;
    wchar_t folder_c[MAX_PATH],path_c[MAX_PATH];
    canon_path(folder,folder_c,MAX_PATH);
    canon_path(path,path_c,MAX_PATH);
    if (!*folder_c || !*path_c) return FALSE;
    BOOL deep=deep_folder(folder_c);
    if (!canonical_target(folder_c,TRUE) || protected_install_dir(folder_c)) return FALSE;
    if (!machine && (under(folder_c,CSIDL_PROGRAM_FILES,L"\\") || under(folder_c,CSIDL_PROGRAM_FILESX86,L"\\")) &&
        !signed_uninstaller_proof(key,path_c,folder_c)) return FALSE;
    wchar_t loc[MAX_PATH];
    cb=sizeof loc;
    BOOL loc_ok=FALSE;
    if (!RegGetValueW(key,NULL,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,loc,&cb) && *loc) {
        canon_path(loc,loc,MAX_PATH);
        loc_ok=paths_equal(loc,path_c);
    }
    if (!loc_ok) {
        // Blank/unusable InstallLocation: the resolved folder (MSI product
        // info, icon, uninstaller, service/process evidence) must match, or
        // a folder already verified earlier in this same operation (known).
        if (known && *known && paths_equal(known,path_c)) {
            loc_ok=TRUE;
        } else {
            wchar_t resolved[MAX_PATH];
            if (!resolved_folder(key,src,name,resolved,MAX_PATH,TRUE) || !paths_equal(resolved,path_c)) return FALSE;
        }
    }
    // Positive ownership evidence: a registered executable, icon, Inno path or named binary inside the folder.
    wchar_t cmd[2048],exe[MAX_PATH],icon[MAX_PATH],inno[MAX_PATH];
    const wchar_t *args;
    size_t plen=wcslen(path_c);
    (void)plen;
    cb=sizeof cmd;
    if (!RegGetValueW(key,NULL,L"UninstallString",RRF_RT_REG_SZ,NULL,cmd,&cb)) {
        wchar_t mapped[2048],*p=cmd;
        BOOL quoted=*cmd==L'"';
        if (_wcsicmp(folder_c,path_c) && cmd[quoted] && !_wcsnicmp(cmd+quoted,path_c,plen) &&
            cmd[quoted+plen]==(quoted?L'"':L'\\')) {
            swprintf(mapped,2048,L"%ls%ls%ls",folder_c,quoted?L"\"":L"",cmd+quoted+plen+(quoted?1:0));
            p=mapped;
        }
        if (command_exe(p,exe,&args)) {
            size_t efl=wcslen(folder_c);
            /* Self-asserted ARP alone must not prove ownership: the exe under
               the folder must belong to this app (stem match) or be a known
               self-uninstaller shape. */
            if (!_wcsnicmp(exe,folder_c,efl) && exe[efl]==L'\\' &&
                (exe_stem_matches(exe,name) ||
                 exe_stem_matches(exe,PathFindFileNameW(path_c)) ||
                 uninstaller_shaped(exe))) return TRUE;
        }
        const wchar_t *leaf=PathFindFileNameW(path_c);
        if (!deep && !_wcsnicmp(cmd,L"winget uninstall --product-code ",32)) {
            const wchar_t *code=cmd+32;
            if (*code && !wcspbrk(code,L" \\\"\r\n\t") && !_wcsicmp(code,leaf)) {
                wchar_t probe[MAX_PATH];
                swprintf(probe,MAX_PATH,L"%ls\\%ls.db",folder_c,code);
                if (GetFileAttributesW(probe)!=INVALID_FILE_ATTRIBUTES) return TRUE;
            }
        }
    }
    cb=sizeof icon;
    if (!RegGetValueW(key,NULL,L"DisplayIcon",RRF_RT_REG_SZ,NULL,icon,&cb)) {
        wchar_t *q=icon;
        if (*q==L'"') { q++; wchar_t *e=wcschr(q,L'"'); if (e) *e=0; }
        else { wchar_t *comma=wcschr(q,L','); if (comma) *comma=0; }
        wchar_t qc[MAX_PATH];
        canon_path(q,qc,MAX_PATH);
        /* An existing icon file under the folder is not ownership evidence on
           its own (any ARP entry can point at one): the icon stem must match
           the app name or the folder leaf. */
        if (GetFileAttributesW(qc)!=INVALID_FILE_ATTRIBUTES && canon_under(qc,folder_c) &&
            !paths_equal(qc,folder_c) &&
            (exe_stem_matches(qc,name) ||
             exe_stem_matches(qc,PathFindFileNameW(path_c)))) return TRUE;
    }
    cb=sizeof inno;
    if (!RegGetValueW(key,NULL,L"Inno Setup: App Path",RRF_RT_REG_SZ,NULL,inno,&cb)) {
        wchar_t norm[MAX_PATH];
        canon_path(inno,norm,MAX_PATH);
        if (paths_equal(norm,path_c)) return TRUE;
    }
    // A dedicated folder with an executable matching the registration or folder leaf.
    const wchar_t *hint=NULL;
    size_t hintlen=0;
    wchar_t token[64];
    cb=sizeof cmd;
    if (!deep && !RegGetValueW(key,NULL,L"UninstallString",RRF_RT_REG_SZ,NULL,cmd,&cb)) {
        const wchar_t *prod=wcsstr(cmd,L"--uninstall-product=");
        if (prod) {
            prod+=20;
            size_t tl=0;
            while (prod[tl] && !wcschr(L" \t\"\r\n",prod[tl])) tl++;
            if (tl>0 && tl<64) {
                wcsncpy_s(token,64,prod,tl);
                for (size_t i=0;i<tl;i++) if (token[i]==L'_') { hintlen=i; break; }
                if (hintlen<5 || !(StrStrIW(name,token) || loose_match(token,PathFindFileNameW(path_c)))) hint=NULL;
                else hint=token;
            }
        }
    }
    wchar_t pattern[MAX_PATH];
    swprintf(pattern,MAX_PATH,L"%ls\\*.exe",folder_c);
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pattern,&fd);
    if (h!=INVALID_HANDLE_VALUE) {
        const wchar_t *leaf=PathFindFileNameW(path_c);
        size_t nlen=wcslen(leaf),mlen=wcslen(name);
        wchar_t nk[520],lk[520],stem[MAX_PATH];
        size_t nn=norm_key(name,nk,520),ln=norm_key(leaf,lk,520);
        BOOL match=FALSE;
        do {
            wchar_t *dot=wcschr(fd.cFileName,L'.');
            if (!dot) continue;
            size_t fl=(size_t)(dot-fd.cFileName);
            if (fl<3) continue;
            wcsncpy_s(stem,MAX_PATH,fd.cFileName,fl);
            if ((hint && !_wcsnicmp(fd.cFileName,hint,hintlen)) ||
                (mlen>=fl && !_wcsnicmp(fd.cFileName,name,fl)) ||
                (nlen>=fl && !_wcsnicmp(fd.cFileName,leaf,fl)) ||
                (mlen>=fl+9 && !_wcsnicmp(fd.cFileName,name+mlen-fl-9,fl)) ||
                stem_matches(stem,nn?nk:L"",ln?lk:L"")) { match=TRUE; break; }
        } while (FindNextFileW(h,&fd));
        FindClose(h);
        if (match) return TRUE;
    }
    return FALSE;
}

static BOOL owned_folder(HKEY key,const wchar_t *path,const wchar_t *name,BOOL machine,const wchar_t *src,const wchar_t *known) {
    return owned_folder_ev(key,path,name,machine,path,src,known);
}

static BOOL under_dir(const wchar_t *a,const wchar_t *b) {
    if (!a || !b || !*b) return FALSE;
    size_t n=wcslen(b);
    return !_wcsnicmp(a,b,n) && (a[n]==0 || a[n]==L'\\');
}

static BOOL shared_install(const wchar_t *src,const wchar_t *path) {
    HKEY hives[]={HKEY_LOCAL_MACHINE,HKEY_CURRENT_USER};
    const wchar_t *roots[]={L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"};
    for (int i=0;i<2;i++) for (int j=0;j<2;j++) {
        HKEY root;
        if (RegOpenKeyExW(hives[i],roots[j],0,KEY_READ|KEY_WOW64_64KEY,&root)) continue;
        wchar_t loc[4096],source[512];
        DWORD leafcap=256;
        BOOL self_seen=FALSE;
        wchar_t *leaf=malloc(leafcap*sizeof *leaf);
        if (!leaf) { RegCloseKey(root); continue; }
        for (DWORD k=0;;k++) {
            DWORD needed=leafcap;
            LONG rc=RegEnumKeyExW(root,k,leaf,&needed,NULL,NULL,NULL,NULL);
            if (rc==ERROR_MORE_DATA) {
                leafcap=needed+1;
                wchar_t *bigger=realloc(leaf,leafcap*sizeof *leaf);
                if (!bigger) break;
                leaf=bigger;
                k--;
                continue;
            }
            if (rc!=ERROR_SUCCESS) break;
            swprintf(source,512,L"%ls\\%ls\\%ls",i?L"HKCU":L"HKLM",roots[j],leaf);
            if (src && *src && !_wcsicmp(source,src)) continue;
            DWORD cb=sizeof loc;
            BOOL have_loc=!RegGetValueW(root,leaf,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,loc,&cb) && *loc;
            if (!have_loc) {
                // Blank-location co-tenant: resolve its folder (MSI/icon/
                // uninstaller/service/process) instead of skipping it, so a
                // co-tenant that resolves onto the target still blocks below.
                // A co-tenant with no resolvable folder carries no evidence
                // of sharing this folder and is skipped, matching the orphan
                // and owned-path scans; failing closed on every unverifiable
                // stub entry (Steam/VS stubs are common) would block all
                // force removals on a typical machine.
                HKEY ck;
                if (RegOpenKeyExW(root,leaf,0,KEY_READ|KEY_WOW64_64KEY,&ck)) { free(leaf); RegCloseKey(root); return TRUE; }
                wchar_t nm[512];
                DWORD ncb=sizeof nm;
                if (RegGetValueW(ck,NULL,L"DisplayName",RRF_RT_REG_SZ,NULL,nm,&ncb) || !*nm) wcscpy_s(nm,512,leaf);
                BOOL ok=resolved_folder(ck,source,nm,loc,(DWORD)(sizeof loc/sizeof loc[0]),FALSE);
                RegCloseKey(ck);
                if (!ok) continue;
            }
            normalize_loc(loc,loc,sizeof loc/sizeof *loc);
            if (!*loc) continue;
            // With no source key supplied, treat one exact-path registration as self;
            // any additional registration on that path is still shared.
            if (!src || !*src) {
                if (paths_equal(loc,path)) {
                    if (self_seen) { free(leaf); RegCloseKey(root); return TRUE; }
                    self_seen=TRUE;
                    continue;
                }
                if (canon_under(loc,path)) { free(leaf); RegCloseKey(root); return TRUE; }
            }
            if (canon_under(loc,path)) { free(leaf); RegCloseKey(root); return TRUE; }
            if (canon_under(path,loc)) { free(leaf); RegCloseKey(root); return TRUE; }
        }
        free(leaf);
        RegCloseKey(root);
    }
    return FALSE;
}
#include <tlhelp32.h>
static BOOL running_in(const wchar_t *folder) {
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (snapshot==INVALID_HANDLE_VALUE) return FALSE;
    PROCESSENTRY32W entry={sizeof entry};
    BOOL found=FALSE;
    for (BOOL next=Process32FirstW(snapshot,&entry);next;next=Process32NextW(snapshot,&entry)) {
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);
        if (!process) continue;
        wchar_t file[MAX_PATH];
        DWORD n=MAX_PATH;
        found=QueryFullProcessImageNameW(process,0,file,&n) && under_dir(file,folder);
        CloseHandle(process);
        if (found) break;
    }
    CloseHandle(snapshot);
    return found;
}
typedef struct { const wchar_t *path; BOOL found; BOOL close; } AppWindows;
static BOOL CALLBACK app_window(HWND window,LPARAM param) {
    AppWindows *app=(AppWindows*)param;
    DWORD pid=0,n=MAX_PATH;
    GetWindowThreadProcessId(window,&pid);
    if (!IsWindowVisible(window) || !pid || pid==GetCurrentProcessId()) return TRUE;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!process) return TRUE;
    wchar_t file[MAX_PATH];
    if (QueryFullProcessImageNameW(process,0,file,&n) && PathRemoveFileSpecW(file) && !_wcsicmp(file,app->path)) {
        app->found=TRUE;
        if (app->close) PostMessageW(window,WM_CLOSE,0,0);
    }
    CloseHandle(process);
    return TRUE;
}

// Only leaf registrations are eligible. Preserve value type and raw bytes.
static BOOL copy_values(HKEY from,HKEY to,BOOL restore) {
    DWORD count,maxName,maxData;
    if (RegQueryInfoKeyW(from,NULL,NULL,NULL,NULL,NULL,NULL,&count,&maxName,&maxData,NULL,NULL) ||
        maxName>16383 || maxData>16777216) return FALSE;
    wchar_t *name=calloc(maxName+2,sizeof(wchar_t));
    BYTE *data=malloc(maxData+1);
    BOOL ok=name && data;
    for (DWORD i=0;ok && i<count;i++) {
        DWORD len=maxName+2,bytes=maxData+1,type;
        if (RegEnumValueW(from,i,name,&len,NULL,&type,data,&bytes)) { ok=FALSE; break; }
        if (!_wcsicmp(name,L"BleepOriginalSource") || !_wcsicmp(name,L"BleepQuarantinePath")) {
            if (!restore) ok=FALSE;
            continue;
        }
        ok=!RegSetValueExW(to,name,0,type,data,bytes);
    }
    free(name);
    free(data);
    return ok;
}
static wchar_t last_tag[40];

static BOOL valid_tag_guid(const wchar_t *tag,GUID *id) {
    if (!tag || wcslen(tag)!=38 || tag[0]!=L'{' || tag[37]!=L'}') return FALSE;
    for (int i=1;i<37;i++) {
        wchar_t c=tag[i];
        if (i==9 || i==14 || i==19 || i==24) { if (c!=L'-') return FALSE; }
        else if (!((c>=L'0' && c<=L'9') || (c>=L'a' && c<=L'f') || (c>=L'A' && c<=L'F'))) return FALSE;
    }
    GUID parsed;
    if (FAILED(CLSIDFromString(tag,&parsed))) return FALSE;
    if (id) *id=parsed;
    return TRUE;
}

// Delete only Bleep's own recovery key subtree (values plus Trace manifest).
static BOOL delete_key_tree(HKEY hive,const wchar_t *subkey,int depth) {
    if (depth>8) return FALSE;
    HKEY key;
    LONG rc=RegOpenKeyExW(hive,subkey,0,KEY_READ,&key);
    if (rc==ERROR_FILE_NOT_FOUND) return TRUE;
    if (rc) return FALSE;
    wchar_t child[256],path[512];
    for (DWORD i=0;i<256;i++) {
        DWORD n=256;
        rc=RegEnumKeyExW(key,i,child,&n,NULL,NULL,NULL,NULL);
        if (rc==ERROR_NO_MORE_ITEMS) break;
        if (rc) { RegCloseKey(key); return FALSE; }
        if (wcslen(subkey)+n+2>=512) { RegCloseKey(key); return FALSE; }
        swprintf(path,512,L"%ls\\%ls",subkey,child);
        if (!delete_key_tree(hive,path,depth+1)) { RegCloseKey(key); return FALSE; }
        i--;
    }
    RegCloseKey(key);
    rc=RegDeleteKeyW(hive,subkey);
    return rc==ERROR_SUCCESS || rc==ERROR_FILE_NOT_FOUND;
}

static BOOL delete_recovery_tag(const wchar_t *tag) {
    wchar_t backup[128];
    swprintf(backup,128,BLEEP_RECOVERY_KEY_W L"\\%ls",tag);
    // One retry: a purge that already recycled the folder must not strand
    // the orphan recovery key (purge -2) on a transient delete failure.
    for (int attempt=0;attempt<2;attempt++) {
        BOOL user=delete_key_tree(HKEY_CURRENT_USER,backup,0);
        BOOL machine=delete_key_tree(HKEY_LOCAL_MACHINE,backup,0);
        if (user && machine) {
            sweep_bleep_parents(HKEY_CURRENT_USER);
            sweep_bleep_parents(HKEY_LOCAL_MACHINE);
            return TRUE;
        }
    }
    return FALSE;
}

// Recovery records live in the hive of the original registration (HKCU or HKLM).
// Prefer HKCU, then HKLM; a trace-only stub without the recovery values is skipped.
static HKEY open_recovery(const wchar_t *tag,REGSAM access,HKEY *hive_out,
                          const wchar_t *want_src,const wchar_t *want_name,
                          const wchar_t *want_loc,const wchar_t *want_dest) {
    const HKEY hives[2]={HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE};
    wchar_t backup[128];
    swprintf(backup,128,BLEEP_RECOVERY_KEY_W L"\\%ls",tag);
    for (int i=0;i<2;i++) {
        HKEY key;
        if (RegOpenKeyExW(hives[i],backup,0,access,&key)) continue;
        DWORD cb=0;
        if (RegQueryValueExW(key,L"BleepOriginalSource",NULL,NULL,NULL,&cb) ||
            RegQueryValueExW(key,L"BleepQuarantinePath",NULL,NULL,NULL,&cb)) {
            RegCloseKey(key);
            continue;
        }
        if (want_src) {
            wchar_t loc[MAX_PATH];
            normalize_loc(field_value(key,L"InstallLocation"),loc,MAX_PATH);
            if (!field(key,L"BleepOriginalSource",want_src) || !field(key,L"DisplayName",want_name) ||
                _wcsicmp(loc,want_loc) || !field(key,L"BleepQuarantinePath",want_dest)) {
                RegCloseKey(key);
                continue;
            }
        }
        *hive_out=hives[i];
        return key;
    }
    return NULL;
}

static int restore_folder(const wchar_t *src,const wchar_t *name,const wchar_t *location,const wchar_t *tag) {
    GUID id;
    wchar_t path[MAX_PATH],dest[MAX_PATH];
    BOOL machine=!wcsncmp(src,L"HKLM\\",5);
    HKEY hive=machine?HKEY_LOCAL_MACHINE:HKEY_CURRENT_USER;
    if ((!machine && wcsncmp(src,L"HKCU\\",5)) || !valid_tag_guid(tag,&id) ||
        wcslen(location)+48>=MAX_PATH || !removed(src,L"")) return 0;
    wchar_t loc[MAX_PATH];
    normalize_loc(location,loc,MAX_PATH);
    wcscpy_s(path,MAX_PATH,loc);
    PathRemoveBackslashW(path);
    swprintf(dest,MAX_PATH,L"%ls" QUARANTINE_SUFFIX_FMT,path,tag);
    if (!canonical_target(dest,TRUE) || GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES ||
        GetLastError()!=ERROR_FILE_NOT_FOUND || shared_install(src,path)) return 0;
    HKEY found_hive=NULL,key;
    HKEY saved=open_recovery(tag,KEY_READ,&found_hive,src,name,loc,dest);
    if (!saved) return 0;
    DWORD disposition;
    if (RegCreateKeyExW(hive,src+5,0,NULL,0,KEY_WRITE|KEY_WOW64_64KEY,NULL,&key,&disposition)) {
        RegCloseKey(saved);
        return 0;
    }
    BOOL fresh=disposition==REG_CREATED_NEW_KEY;
    BOOL restored=fresh && copy_values(saved,key,TRUE) && MoveFileW(dest,path);
    RegCloseKey(key);
    RegCloseKey(saved);
    if (restored) delete_recovery_tag(tag);
    else if (fresh) RegDeleteKeyExW(hive,src+5,KEY_WOW64_64KEY,0);
    return restored;
}

int bleep_undo(const wchar_t *src,const wchar_t *name,const wchar_t *location) {
    if (!*last_tag) return 0;
    int ok=restore_folder(src,name,location,last_tag);
    if (ok) *last_tag=0;
    return ok;
}
// Stranded quarantine from the old -3 path: the folder was renamed to
// <path>.bleep-{GUID} and a recovery record saved, but deleting the ARP
// entry failed and renaming back also failed. The ARP entry still points at
// the missing original path, so owned_folder fails and a plain retry dies
// -12. Verify the stranded folder against its recovery record instead:
// preflight reports eligible, apply finishes the ARP delete (or -3 again).
static int stranded_quarantine(const wchar_t *src,const wchar_t *name,const wchar_t *path,HKEY hive,BOOL machine,int apply) {
    const wchar_t *root=BLEEP_RECOVERY_KEY_W;
    HKEY keys;
    if (RegOpenKeyExW(hive,root,0,KEY_READ|KEY_WOW64_64KEY,&keys)) return 0;
    wchar_t leaf[64];
    int result=0;
    for (DWORD i=0;i<1024 && !result;i++) {
        DWORD n=64;
        if (RegEnumKeyExW(keys,i,leaf,&n,NULL,NULL,NULL,NULL)) break;
        if (wcslen(leaf)!=38 || !valid_tag_guid(leaf,NULL)) continue;
        wchar_t sub[256],orig[512],dest[MAX_PATH],expected[MAX_PATH];
        swprintf(sub,256,L"%ls\\%ls",root,leaf);
        HKEY saved;
        if (RegOpenKeyExW(hive,sub,0,KEY_READ,&saved)) continue;
        DWORD cb=sizeof orig;
        BOOL match=!RegGetValueW(saved,NULL,L"BleepOriginalSource",RRF_RT_REG_SZ,NULL,orig,&cb) &&
            !_wcsicmp(orig,src);
        cb=sizeof dest;
        match=match && !RegGetValueW(saved,NULL,L"BleepQuarantinePath",RRF_RT_REG_SZ,NULL,dest,&cb);
        if (match) {
            swprintf(expected,MAX_PATH,L"%ls" QUARANTINE_SUFFIX_FMT,path,leaf);
            SetLastError(ERROR_SUCCESS);
            match=!_wcsicmp(dest,expected) &&
                GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES &&
                GetLastError()==ERROR_FILE_NOT_FOUND &&
                canonical_target(dest,TRUE) && !shared_install(src,path) &&
                owned_folder_ev(saved,path,name,machine,dest,src,path);
        }
        if (match) {
            if (!apply) result=1;
            else if (!RegDeleteKeyExW(hive,src+5,KEY_WOW64_64KEY,0)) {
                wchar_t pguid[40];
                if (product_guid_of(saved,src,pguid,40)) deregister_msi_product(pguid);
                wcscpy_s(last_tag,40,leaf);
                result=1;
            } else result=-3;
        }
        RegCloseKey(saved);
    }
    RegCloseKey(keys);
    return result;
}

// Windows Installer packed-GUID encoding: reverse byte order in the first
// three GUID fields and swap nibbles in every byte.
static BOOL packed_guid(const wchar_t *guid,wchar_t *out,DWORD cap) {
    if (!guid_shape_ok(guid) || cap<33) return FALSE;
    unsigned char bytes[16];
    int h=0;
    for (int i=1;i<37;i++) {
        wchar_t c=guid[i];
        if (c==L'-') continue;
        int v=(c>=L'0'&&c<=L'9')?c-L'0':(c>=L'A'&&c<=L'F')?c-L'A'+10:(c>=L'a'&&c<=L'f')?c-L'a'+10:-1;
        if (v<0 || h>=32) return FALSE;
        if (h%2==0) bytes[h/2]=(unsigned char)(v<<4);
        else bytes[h/2]|=(unsigned char)v;
        h++;
    }
    if (h!=32) return FALSE;
    unsigned char t[16];
    int o=0;
    for (int i=3;i>=0;i--) t[o++]=bytes[i];
    for (int i=5;i>=4;i--) t[o++]=bytes[i];
    for (int i=7;i>=6;i--) t[o++]=bytes[i];
    for (int i=8;i<16;i++) t[o++]=bytes[i];
    static const wchar_t hexd[] = L"0123456789ABCDEF";
    for (int i=0;i<16;i++) {
        unsigned char b=(unsigned char)(((t[i]&0x0F)<<4)|((t[i]&0xF0)>>4));
        out[2*i]=hexd[b>>4];
        out[2*i+1]=hexd[b&0x0F];
    }
    out[32]=0;
    return TRUE;
}

// Best-effort Windows Installer deregistration without running the vendor
// uninstaller: delete the per-user Products records and the advertised
// Classes record for this product. Component bookkeeping is left alone
// (shared components may serve other products).
static void deregister_msi_product(const wchar_t *guid) {
    wchar_t packed[40];
    if (!packed_guid(guid,packed,40)) return;
    // Scope to the current user's SID only: force-removing one user's
    // per-user MSI registration must not deregister the product (and
    // break repair/uninstall) for every other user on the machine.
    wchar_t sid[256]={0};
    HANDLE token=NULL;
    if (OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) {
        DWORD need=0;
        if (GetTokenInformation(token,TokenUser,NULL,0,&need) && need) {
            TOKEN_USER *user=(TOKEN_USER*)malloc(need);
            if (user && GetTokenInformation(token,TokenUser,user,need,&need)) {
                LPWSTR text=NULL;
                if (ConvertSidToStringSidW(user->User.Sid,&text)) {
                    wcsncpy_s(sid,256,text,255);
                    LocalFree(text);
                }
            }
            free(user);
        }
        CloseHandle(token);
    }
    if (sid[0]) {
        wchar_t sub[512];
        if (_snwprintf_s(sub,512,_TRUNCATE,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Installer\\UserData\\%ls\\Products\\%ls",sid,packed)>=0)
            delete_key_tree(HKEY_LOCAL_MACHINE,sub,0);
    }
    wchar_t cls[256];
    if (_snwprintf_s(cls,256,_TRUNCATE,L"SOFTWARE\\Classes\\Installer\\Products\\%ls",packed)>=0)
        delete_key_tree(HKEY_LOCAL_MACHINE,cls,0);
}

// Stop+delete every service whose binary lives in folder. Targeted on
// purpose: the full blocker inventory (windows/tasks/COM) must not be able
// to poison service clearing, and plain processes stay untouched (-27).
static void stop_services_in_folder(const wchar_t *folder) {
    SC_HANDLE scm=OpenSCManagerW(NULL,NULL,SC_MANAGER_ENUMERATE_SERVICE|SC_MANAGER_CONNECT);
    if (!scm) return;
    DWORD bytes=64*1024;
    for (;;) {
        ENUM_SERVICE_STATUS_PROCESSW *st=malloc(bytes);
        if (!st) break;
        DWORD needed=0,count=0,resume=0;
        if (EnumServicesStatusExW(scm,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,(LPBYTE)st,bytes,&needed,&count,&resume,NULL)) {
            for (DWORD i=0;i<count;i++) {
                wchar_t sub[512];
                if (_snwprintf_s(sub,512,_TRUNCATE,L"SYSTEM\\CurrentControlSet\\Services\\%ls",st[i].lpServiceName)<0) continue;
                wchar_t img[4096];
                DWORD icb=sizeof img;
                if (RegGetValueW(HKEY_LOCAL_MACHINE,sub,L"ImagePath",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,img,&icb)) continue;
                wchar_t exe[MAX_PATH];
                if (!parse_image_exe(img,exe,MAX_PATH)) continue;
                if (!canon_under(exe,folder) || paths_equal(exe,folder)) continue;
                SC_HANDLE svc=OpenServiceW(scm,st[i].lpServiceName,SERVICE_STOP|SERVICE_QUERY_STATUS|DELETE);
                if (!svc) continue;
                SERVICE_STATUS status;
                if (!ControlService(svc,SERVICE_CONTROL_STOP,&status) && GetLastError()!=ERROR_SERVICE_NOT_ACTIVE) {
                    CloseServiceHandle(svc);
                    continue;
                }
                for (int w=0;w<50;w++) {
                    SERVICE_STATUS_PROCESS q;
                    DWORD need=0;
                    if (!QueryServiceStatusEx(svc,SC_STATUS_PROCESS_INFO,(LPBYTE)&q,sizeof q,&need)) break;
                    if (q.dwCurrentState==SERVICE_STOPPED) break;
                    Sleep(100);
                }
                DeleteService(svc);
                CloseServiceHandle(svc);
            }
            free(st);
            break;
        }
        free(st);
        if (GetLastError()!=ERROR_MORE_DATA || bytes>=16*1024*1024) break;
        bytes*=2;
    }
    CloseServiceHandle(scm);
}

static int quarantine_ex(const wchar_t *src,const wchar_t *name,const wchar_t *location,int apply,BOOL machine,const wchar_t *known) {
    if (wcslen(src)>400 || wcslen(location)>=MAX_PATH) return 0;
    wchar_t loc[MAX_PATH]={0};
    BOOL have_loc=location&&*location;
    if (have_loc) canon_path(location,loc,MAX_PATH);
    HKEY hive=machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    wchar_t path[MAX_PATH];
    SetLastError(ERROR_SUCCESS);
    HKEY key=registration(src,name,apply ? KEY_READ|DELETE : KEY_READ);
    if (!key) return GetLastError()==ERROR_ACCESS_DENIED ? -13 : -14;
    wchar_t resolved[MAX_PATH]={0};
    // Speed gate: when the caller location matches the registered
    // InstallLocation, skip the full resolution walk (MSI query + fallbacks);
    // `valid` below re-checks the registered location. Service/process
    // fallbacks run only on apply=1.
    BOOL have_resolved=FALSE;
    {
        BOOL skip_resolve=FALSE;
        if (have_loc) {
            wchar_t regloc[MAX_PATH];
            normalize_loc(field_value(key,L"InstallLocation"),regloc,MAX_PATH);
            canon_path(regloc,regloc,MAX_PATH);
            if (*regloc && paths_equal(regloc,loc)) skip_resolve=TRUE;
        }
        if (!skip_resolve) have_resolved=resolved_folder(key,src,name,resolved,MAX_PATH,apply==1);
    }
    if (!have_loc) {
        if (!have_resolved) { RegCloseKey(key); return -11; }
        wcscpy_s(loc,MAX_PATH,resolved);
    }
    wcscpy_s(path,MAX_PATH,loc);
    PathRemoveBackslashW(path);
    if (wcslen(path)<4 || wcslen(path)+48>=MAX_PATH) { RegCloseKey(key); return -12; }
    if (!owned_folder(key,path,name,machine,src,known)) {
        RegCloseKey(key);
        int stranded=stranded_quarantine(src,name,path,hive,machine,apply==1);
        return stranded ? stranded : -12;
    }
    DWORD sub=0;
    BOOL valid=(have_resolved&&paths_equal(resolved,path))||(known&&*known&&paths_equal(known,path));
    if (!valid) {
        wchar_t regloc[MAX_PATH];
        normalize_loc(field_value(key,L"InstallLocation"),regloc,MAX_PATH);
        canon_path(regloc,regloc,MAX_PATH);
        valid=*regloc&&paths_equal(regloc,path);
    }
    valid=valid&&!RegQueryInfoKeyW(key,NULL,NULL,NULL,&sub,NULL,NULL,NULL,NULL,NULL,NULL,NULL)&&!sub;
    // WindowsInstaller/SystemComponent/NoRemove are publisher hints, not
    // ownership proof: explicit force + verified owned folder + protected-dir
    // rejection above is the gate, so there is no categorical flag refusal.
    if (!valid) { RegCloseKey(key); return -15; }
    AppWindows windows={path,FALSE,FALSE};
    if (shared_install(src,path)) { RegCloseKey(key); return -24; }
    EnumWindows(app_window,(LPARAM)&windows);
    if (windows.found && apply==2) {
        windows.close=TRUE;
        EnumWindows(app_window,(LPARAM)&windows);
    }
    if (apply!=2 && !windows.found && running_in(path)) { RegCloseKey(key); return -27; }
    if (!apply || windows.found || apply==2) {
        RegCloseKey(key);
        return windows.found ? -25 : 1;
    }
    // Gates passed: recheck windows/running BEFORE any mutation, then
    // stop+delete services rooted in this folder. A refusal arriving in
    // this window must leave services intact (folder+ARP untouched too).
    if (apply==1) {
        windows.found=FALSE;
        EnumWindows(app_window,(LPARAM)&windows);
        if (windows.found) { RegCloseKey(key); return -25; }
        if (running_in(path)) { RegCloseKey(key); return -27; }
        // Safety net for direct deletion (no quarantine stage): when the
        // RestorePoint preference is on, a Windows restore point must
        // exist before any mutation. Pref off = delete immediately.
        if (bleep_pref(L"RestorePoint",-1,0)==1 && bleep_restore_point(BLEEP_DISPLAY_W L" force removal")!=1) {
            RegCloseKey(key); return -30;
        }
        stop_services_in_folder(path);
    }
    // No quarantine stage: the verified folder goes straight to the
    // Recycle Bin (user recovery), then the registration is deleted.
    // Outer validation passed in this same call; re-check running only.
    if (running_in(path)) { RegCloseKey(key); return -27; }
    if (!recycle_quarantine(path,FALSE)) { RegCloseKey(key); return -19; }
    int result=-3;
    if (!RegDeleteKeyExW(hive,src+5,KEY_WOW64_64KEY,0)) {
        wchar_t pguid[40];
        if (product_guid_of(key,src,pguid,40)) deregister_msi_product(pguid);
        result=1;
    }
    RegCloseKey(key);
    return result;
}
static int quarantine(const wchar_t *src,const wchar_t *name,const wchar_t *location,int apply,BOOL machine) {
    return quarantine_ex(src,name,location,apply,machine,NULL);
}
int bleep_force(uint64_t hwnd,const wchar_t *src,const wchar_t *name,const wchar_t *location,int apply) {
    BOOL machine=!wcsncmp(src,L"HKLM\\",5);
    if (!machine && wcsncmp(src,L"HKCU\\",5)) return 0;
    if (apply!=1) return quarantine(src,name,location,apply,machine);
    // The CLI has no COM apartment. Initialize before any service changes
    // and keep the GUI worker's existing MTA for IFileOperation.
    HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    if (FAILED(init) && init!=RPC_E_CHANGED_MODE) return -19;
    int result=quarantine(src,name,location,apply,machine);
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}

// Asynchronous force removal on a worker thread (mirrors the store.c
// bleep_store_* pattern): the GUI polls bleep_force_status and never
// blocks its UI thread on the quarantine. Status 3 = still running;
// any other value is the bleep_force return code (which never returns
// 3). The native call itself is uninterruptible until it returns, so
// a cancel only stops polling — the worker may still finish.
typedef struct {
    uint64_t hwnd;
    wchar_t src[512], name[512], loc[MAX_PATH];
    int apply;
} BlForceJob;

static HANDLE bl_force_worker = NULL;
static int bl_force_result = 0;

static unsigned __stdcall bl_force_worker_fn(void *arg) {
    BlForceJob *job = (BlForceJob *)arg;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int rc = bleep_force(job->hwnd, job->src, job->name, job->loc, job->apply);
    if (SUCCEEDED(hr)) CoUninitialize();
    free(job);
    return (unsigned)rc;
}

int bleep_force_start(uint64_t hwnd, const wchar_t *src, const wchar_t *name, const wchar_t *loc, int apply) {
    if (bl_force_worker) {
        if (WaitForSingleObject(bl_force_worker, 0) == WAIT_TIMEOUT) return -999;
        CloseHandle(bl_force_worker);
        bl_force_worker = NULL;
        bl_force_result = 0;
    }
    BlForceJob *job = (BlForceJob *)malloc(sizeof(*job));
    if (!job) return 0;
    job->hwnd = hwnd;
    job->apply = apply;
    wcsncpy_s(job->src, 512, src ? src : L"", 511);
    wcsncpy_s(job->name, 512, name ? name : L"", 511);
    wcsncpy_s(job->loc, MAX_PATH, loc ? loc : L"", MAX_PATH - 1);
    uintptr_t h = _beginthreadex(NULL, 0, bl_force_worker_fn, job, 0, NULL);
    if (!h) { free(job); return 0; }
    bl_force_worker = (HANDLE)h;
    return 3;
}

int bleep_force_status(void) {
    if (!bl_force_worker) return bl_force_result;
    if (WaitForSingleObject(bl_force_worker, 0) == WAIT_TIMEOUT) return 3;
    DWORD code = 0;
    int rc = GetExitCodeThread(bl_force_worker, &code) ? (int)code : -1;
    CloseHandle(bl_force_worker);
    bl_force_worker = NULL;
    bl_force_result = rc;
    return rc;
}

// Asynchronous depth scan in a child copy of this process (the scan is
// Blood code and cannot run on a native thread; the GUI passes a
// request file and polls for the result file, like bleep_store_*).
// Status 3 = still running; otherwise the child exit code
// (0 = result file written). Starting a new job terminates a stale
// one from a closed depth window so the shared files stay single-owner.
static HANDLE bl_dscan_process = NULL;
static int bl_dscan_result = 0;

int bleep_dscan_start(const wchar_t *req, const wchar_t *out) {
    if (bl_dscan_process) {
        if (WaitForSingleObject(bl_dscan_process, 0) == WAIT_TIMEOUT) {
            TerminateProcess(bl_dscan_process, 1);
            WaitForSingleObject(bl_dscan_process, 5000);
        }
        CloseHandle(bl_dscan_process);
        bl_dscan_process = NULL;
        bl_dscan_result = 0;
    }
    if (!req || !out) return 0;
    wchar_t self[MAX_PATH];
    if (!GetModuleFileNameW(NULL, self, MAX_PATH)) return 0;
    wchar_t line[4096];
    if (wcslen(self) + wcslen(req) + wcslen(out) + 40 >= 4096) return 0;
    swprintf(line, 4096, L"\"%ls\" --bleep-depth-scan \"%ls\" \"%ls\"", self, req, out);
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return 0;
    CloseHandle(pi.hThread);
    bl_dscan_process = pi.hProcess;
    return 3;
}

// Cancel an in-flight depth scan: terminate bleep's own scan child and
// reap it so the caller can delete the temp req/out files without the
// child recreating them after the dialog closes.
int bleep_dscan_cancel(void) {
    if (!bl_dscan_process) return bl_dscan_result;
    if (WaitForSingleObject(bl_dscan_process, 0) == WAIT_TIMEOUT) {
        TerminateProcess(bl_dscan_process, 1);
        WaitForSingleObject(bl_dscan_process, 5000);
    }
    CloseHandle(bl_dscan_process);
    bl_dscan_process = NULL;
    bl_dscan_result = 0;
    return 0;
}

int bleep_dscan_status(void) {
    if (!bl_dscan_process) return bl_dscan_result;
    if (WaitForSingleObject(bl_dscan_process, 0) == WAIT_TIMEOUT) return 3;
    DWORD code = 0;
    int rc = GetExitCodeProcess(bl_dscan_process, &code) ? (int)code : -1;
    CloseHandle(bl_dscan_process);
    bl_dscan_process = NULL;
    bl_dscan_result = rc;
    return rc;
}

static BOOL recycle_quarantine_once(const wchar_t *path,BOOL permanent) {
    IFileOperation *op=NULL;
    IShellItem *item=NULL;
    HRESULT hr=CoCreateInstance(&CLSID_FileOperation,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOperation,(void**)&op);
    if (FAILED(hr)) return FALSE;
    DWORD flags=FOF_NOCONFIRMATION|FOF_SILENT|FOF_NOERRORUI|FOFX_NOCOPYHOOKS;
    if (!permanent) flags|=FOF_ALLOWUNDO;
    hr=op->lpVtbl->SetOperationFlags(op,flags);
    if (SUCCEEDED(hr)) hr=SHCreateItemFromParsingName(path,NULL,&IID_IShellItem,(void**)&item);
    if (SUCCEEDED(hr)) hr=op->lpVtbl->DeleteItem(op,item,NULL);
    if (SUCCEEDED(hr)) hr=op->lpVtbl->PerformOperations(op);
    if (item) item->lpVtbl->Release(item);
    if (op) op->lpVtbl->Release(op);
    return SUCCEEDED(hr) && GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES &&
        GetLastError()==ERROR_FILE_NOT_FOUND;
}

static void clear_readonly_tree(const wchar_t *path,int depth) {
    if (depth>32) return;
    DWORD attr=GetFileAttributesW(path);
    if (attr!=INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(path,attr & ~FILE_ATTRIBUTE_READONLY);
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    wchar_t pattern[MAX_PATH];
    if (wcslen(path)+3>=MAX_PATH) return;
    swprintf(pattern,MAX_PATH,L"%ls\\*",path);
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pattern,&fd);
    if (h==INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName,L".") || !wcscmp(fd.cFileName,L"..")) continue;
        wchar_t child[MAX_PATH];
        if (wcslen(path)+wcslen(fd.cFileName)+2>=MAX_PATH) continue;
        swprintf(child,MAX_PATH,L"%ls\\%ls",path,fd.cFileName);
        clear_readonly_tree(child,depth+1);
    } while (FindNextFileW(h,&fd));
    FindClose(h);
}

static BOOL recycle_quarantine(const wchar_t *path,BOOL permanent) {
    if (recycle_quarantine_once(path,permanent)) return TRUE;
    // Read-only files inside the quarantined folder can fail the first
    // recycle; clear the attribute inside Bleep's own quarantine and retry once.
    clear_readonly_tree(path,0);
    return recycle_quarantine_once(path,permanent);
}

static void join_path(wchar_t *out,size_t cap,const wchar_t *dir,const wchar_t *name) {
    size_t n=wcslen(dir);
    if (n && dir[n-1]==L'\\') swprintf(out,cap,L"%ls%ls",dir,name);
    else swprintf(out,cap,L"%ls\\%ls",dir,name);
}

typedef struct { wchar_t roots[128][MAX_PATH]; int count; } OrphanRoots;

static void orphan_add_root(OrphanRoots *roots,const wchar_t *path) {
    if (!path || !*path || roots->count>=128) return;
    wchar_t norm[MAX_PATH];
    if (wcslen(path)>=MAX_PATH) return;
    wcscpy_s(norm,MAX_PATH,path);
    size_t n=wcslen(norm);
    while (n>3 && norm[n-1]==L'\\') norm[--n]=0;
    if (n<3 || norm[1]!=L':' || norm[2]!=L'\\') return;
    for (int i=0;i<roots->count;i++) if (!_wcsicmp(roots->roots[i],norm)) return;
    wcscpy_s(roots->roots[roots->count++],MAX_PATH,norm);
}

static void collect_orphan_roots(OrphanRoots *roots) {
    const GUID *known[]={&FOLDERID_ProgramFiles,&FOLDERID_ProgramFilesX86,
        &FOLDERID_UserProgramFiles,&FOLDERID_LocalAppData,&FOLDERID_ProgramData,
        &FOLDERID_RoamingAppData,&FOLDERID_Public,&FOLDERID_Profile};
    wchar_t path[MAX_PATH];
    for (int i=0;i<(int)(sizeof known/sizeof *known);i++)
        if (kf_path(path,known[i])) orphan_add_root(roots,path);
    const HKEY hives[2]={HKEY_LOCAL_MACHINE,HKEY_CURRENT_USER};
    const wchar_t *uninst[2]={
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
    };
    for (int i=0;i<2;i++) for (int j=0;j<2;j++) {
        HKEY root;
        if (RegOpenKeyExW(hives[i],uninst[j],0,KEY_READ|KEY_WOW64_64KEY,&root)) continue;
        wchar_t leaf[256],raw[4096],loc[MAX_PATH];
        for (DWORD k=0;;k++) {
            DWORD n=256;
            if (RegEnumKeyExW(root,k,leaf,&n,NULL,NULL,NULL,NULL)) break;
            DWORD cb=sizeof raw;
            if (RegGetValueW(root,leaf,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,raw,&cb) || !*raw) {
                // Blank-location registration: resolve its folder so its
                // parent root is still probed for orphan quarantines.
                HKEY ck;
                if (RegOpenKeyExW(root,leaf,0,KEY_READ|KEY_WOW64_64KEY,&ck)) continue;
                wchar_t nm[512],source[512];
                DWORD ncb=sizeof nm;
                if (RegGetValueW(ck,NULL,L"DisplayName",RRF_RT_REG_SZ,NULL,nm,&ncb) || !*nm) wcscpy_s(nm,512,leaf);
                swprintf(source,512,L"%ls\\%ls\\%ls",i?L"HKCU":L"HKLM",uninst[j],leaf);
                // No service/process fallbacks here: enumerating both per
                // blank-location entry made bogus-tag purge refusal cost
                // ~15 s (parity with bleep_resolve_folder).
                BOOL ok=resolved_folder(ck,source,nm,loc,MAX_PATH,FALSE);
                RegCloseKey(ck);
                if (!ok) continue;
            } else {
                normalize_loc(raw,loc,MAX_PATH);
            }
            wchar_t *end=loc+wcslen(loc);
            while (end>loc && end[-1]==L'\\') *--end=0;
            if (wcslen(loc)<4 || loc[1]!=L':' || loc[2]!=L'\\') continue;
            if (!PathRemoveFileSpecW(loc)) continue;
            if (canonical_target(loc,TRUE)) orphan_add_root(roots,loc);
        }
        RegCloseKey(root);
    }
    DWORD mask=GetLogicalDrives();
    for (int d=0;d<26;d++) {
        if (!(mask & (1u<<d))) continue;
        wchar_t drive[4]={(wchar_t)(L'A'+d),L':',L'\\',0};
        if (GetDriveTypeW(drive)==DRIVE_FIXED) orphan_add_root(roots,drive);
    }
}

static BOOL orphan_candidate_ok(const wchar_t *full,const wchar_t *original) {
    if (wcslen(original)<4 || wcslen(original)>=MAX_PATH || wcslen(full)>=MAX_PATH) return FALSE;
    if (original[1]!=L':' || original[2]!=L'\\' || wcsstr(original,L"..")) return FALSE;
    if (protected_install_dir(original) || protected_install_dir(full)) return FALSE;
    SetLastError(ERROR_SUCCESS);
    if (GetFileAttributesW(original)!=INVALID_FILE_ATTRIBUTES || GetLastError()!=ERROR_FILE_NOT_FOUND) return FALSE;
    if (!canonical_target(full,TRUE)) return FALSE;
    if (shared_install(L"",original)) return FALSE;
    return TRUE;
}

typedef struct {
    const wchar_t *suffix;
    size_t suffix_len;
    wchar_t found[MAX_PATH];
    int count;
    int visited;
} OrphanScan;

static void scan_orphan_dir(OrphanScan *scan,const wchar_t *dir,int level) {
    if (scan->count>1 || scan->visited>=4096) return;
    scan->visited++;
    wchar_t pattern[MAX_PATH];
    if (wcslen(dir)+3>=MAX_PATH) return;
    join_path(pattern,MAX_PATH,dir,L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pattern,&fd);
    if (h==INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName,L".") || !wcscmp(fd.cFileName,L"..")) continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_OFFLINE)) continue;
        if (wcslen(dir)+wcslen(fd.cFileName)+2>=MAX_PATH) continue;
        wchar_t full[MAX_PATH];
        join_path(full,MAX_PATH,dir,fd.cFileName);
        size_t n=wcslen(fd.cFileName);
        if (n>scan->suffix_len && !_wcsicmp(fd.cFileName+n-scan->suffix_len,scan->suffix)) {
            wchar_t original[MAX_PATH];
            wcscpy_s(original,MAX_PATH,full);
            original[wcslen(original)-scan->suffix_len]=0;
            if (orphan_candidate_ok(full,original)) {
                if (scan->count==0) wcscpy_s(scan->found,MAX_PATH,full);
                scan->count++;
                continue;
            }
        }
        if (level<1 && scan->count<=1 && scan->visited<4096 && !protected_install_dir(full))
            scan_orphan_dir(scan,full,level+1);
    } while (FindNextFileW(h,&fd) && scan->count<=1 && scan->visited<4096);
    FindClose(h);
}

static int find_orphan_quarantine(const wchar_t *tag,wchar_t *out,size_t cap) {
    wchar_t suffix[64];
    if (swprintf(suffix,64,QUARANTINE_SUFFIX_FMT,tag)<0 || wcslen(suffix)!=QUARANTINE_SUFFIX_LEN) return 0;
    OrphanRoots roots;
    roots.count=0;
    collect_orphan_roots(&roots);
    OrphanScan scan;
    scan.suffix=suffix; scan.suffix_len=QUARANTINE_SUFFIX_LEN; scan.found[0]=0; scan.count=0; scan.visited=0;
    for (int i=0;i<roots.count && scan.count<=1 && scan.visited<4096;i++)
        scan_orphan_dir(&scan,roots.roots[i],0);
    if (scan.count!=1 || wcslen(scan.found)>=cap) return 0;
    wcscpy_s(out,cap,scan.found);
    return 1;
}

int bleep_purge(const wchar_t *tag,int apply) {
    GUID id;
    if (!valid_tag_guid(tag,&id)) return 0;
    wchar_t quarantine[MAX_PATH],src[512],loc[MAX_PATH],expected[MAX_PATH],name[512];
    HKEY found_hive=NULL;
    HKEY key=open_recovery(tag,KEY_READ,&found_hive,NULL,NULL,NULL,NULL);
    if (!key) {
        // No recovery record in HKCU or HKLM. Only a unique, exact-shape
        // <install>.bleep-{GUID} folder in known/registered install roots is
        // eligible; its original path must be absent, unprotected and unshared.
        wchar_t orphan[MAX_PATH];
        if (find_orphan_quarantine(tag,orphan,MAX_PATH)!=1) return 0;
        if (!apply) return 1;
        HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
        BOOL owned=SUCCEEDED(init);
        if (init==RPC_E_CHANGED_MODE) {
            init=CoInitializeEx(NULL,COINIT_MULTITHREADED);
            owned=SUCCEEDED(init);
        }
        BOOL gone=FAILED(init) ? FALSE : recycle_quarantine(orphan,apply==2);
        if (owned) CoUninitialize();
        if (!gone) return -1;
        if (!_wcsicmp(last_tag,tag)) *last_tag=0;
        if (!delete_recovery_tag(tag)) return -2;
        return 1;
    }
    DWORD cb=sizeof src;
    BOOL ok=!RegGetValueW(key,NULL,L"BleepOriginalSource",RRF_RT_REG_SZ,NULL,src,&cb) &&
        *src && wcslen(src)<=400 &&
        (!wcsncmp(src,L"HKLM\\",5) || !wcsncmp(src,L"HKCU\\",5)) &&
        wcsstr(src,L"\\CurrentVersion\\Uninstall\\");
    cb=sizeof quarantine;
    ok=ok && !RegGetValueW(key,NULL,L"BleepQuarantinePath",RRF_RT_REG_SZ,NULL,quarantine,&cb) &&
        *quarantine && !wcsstr(quarantine,L"..");
    cb=sizeof name;
    ok=ok && !RegGetValueW(key,NULL,L"DisplayName",RRF_RT_REG_SZ,NULL,name,&cb) && *name;
    if (!ok) { RegCloseKey(key); return 0; }
    cb=sizeof loc;
    if (RegGetValueW(key,NULL,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,loc,&cb) || !*loc) {
        if (!resolved_folder(key,src,name,loc,MAX_PATH,TRUE)) {
            // Post-quarantine the service/process evidence may be gone;
            // the original folder is the quarantine path minus its suffix.
            wchar_t suffix[64];
            swprintf(suffix,64,QUARANTINE_SUFFIX_FMT,tag);
            size_t qlen=wcslen(quarantine),slen=wcslen(suffix);
            if (qlen<=slen || _wcsicmp(quarantine+qlen-slen,suffix)) { RegCloseKey(key); return 0; }
            wcsncpy_s(loc,MAX_PATH,quarantine,qlen-slen);
            if (!*loc) { RegCloseKey(key); return 0; }
        }
    }
    if (wcslen(loc)+48>=MAX_PATH) { RegCloseKey(key); return 0; }
    normalize_loc(loc,loc,MAX_PATH);
    canon_path(loc,loc,MAX_PATH);
    wchar_t *end=loc+wcslen(loc);
    while (end>loc && end[-1]==L'\\') *--end=0;
    swprintf(expected,MAX_PATH,L"%ls" QUARANTINE_SUFFIX_FMT,loc,tag);
    BOOL machine=!wcsncmp(src,L"HKLM\\",5);
    // A missing quarantine folder (already recycled, or left by a purge that
    // failed only while deleting this recovery key) must not make the entry
    // permanently ineligible: apply cleans up the key, dry-run reports eligible.
    SetLastError(ERROR_SUCCESS);
    BOOL missing=GetFileAttributesW(quarantine)==INVALID_FILE_ATTRIBUTES &&
        GetLastError()==ERROR_FILE_NOT_FOUND;
    ok=!_wcsicmp(quarantine,expected) && !shared_install(src,loc) &&
        !protected_install_dir(loc) &&
        wcslen(quarantine)>3 && quarantine[1]==L':' && !wcspbrk(quarantine+3,L"/\"<>|\r\n") &&
        quarantine[2]==L'\\' && !wcsstr(quarantine,L"..") &&
        (missing || (canonical_target(quarantine,TRUE) &&
            owned_folder_ev(key,loc,name,machine,quarantine,src,loc)));
    RegCloseKey(key);
    if (!ok) return 0;
    if (!apply) return 1;
    if (missing) {
        if (!delete_recovery_tag(tag)) return -2;
        if (!_wcsicmp(last_tag,tag)) *last_tag=0;
        return 1;
    }
    HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    BOOL owned=SUCCEEDED(init);
    if (init==RPC_E_CHANGED_MODE) {
        // Thread already has COM in another apartment model (e.g. the UI
        // thread); retry so a mode mismatch cannot fail every purge.
        init=CoInitializeEx(NULL,COINIT_MULTITHREADED);
        owned=SUCCEEDED(init);
    }
    BOOL gone=FAILED(init) ? FALSE : recycle_quarantine(quarantine,apply==2);
    if (owned) CoUninitialize();
    if (!gone) return -1;
    if (!_wcsicmp(last_tag,tag)) *last_tag=0;
    if (!delete_recovery_tag(tag)) return -2;
    return 1;
}

// Asynchronous purge on a worker thread (mirrors the force worker
// above): recycling a large quarantined folder takes seconds and must
// not block the UI thread. Status 3 = still running; any other value
// is the bleep_purge return code (1, 0, -1, -2 — never 3).
// bleep_purge initializes COM itself on the worker thread.
typedef struct { wchar_t tag[64]; int apply; } BlPurgeJob;

static HANDLE bl_purge_worker = NULL;
static int bl_purge_result = 0;

static unsigned __stdcall bl_purge_worker_fn(void *arg) {
    BlPurgeJob *job = (BlPurgeJob *)arg;
    int rc = bleep_purge(job->tag, job->apply);
    free(job);
    return (unsigned)rc;
}

int bleep_purge_start(const wchar_t *tag, int apply) {
    if (bl_purge_worker) {
        if (WaitForSingleObject(bl_purge_worker, 0) == WAIT_TIMEOUT) return -999;
        CloseHandle(bl_purge_worker);
        bl_purge_worker = NULL;
        bl_purge_result = 0;
    }
    BlPurgeJob *job = (BlPurgeJob *)malloc(sizeof(*job));
    if (!job) return 0;
    job->apply = apply;
    wcsncpy_s(job->tag, 64, tag ? tag : L"", 63);
    uintptr_t h = _beginthreadex(NULL, 0, bl_purge_worker_fn, job, 0, NULL);
    if (!h) { free(job); return 0; }
    bl_purge_worker = (HANDLE)h;
    return 3;
}

int bleep_purge_status(void) {
    if (!bl_purge_worker) return bl_purge_result;
    if (WaitForSingleObject(bl_purge_worker, 0) == WAIT_TIMEOUT) return 3;
    DWORD code = 0;
    int rc = GetExitCodeThread(bl_purge_worker, &code) ? (int)code : -1;
    CloseHandle(bl_purge_worker);
    bl_purge_worker = NULL;
    bl_purge_result = rc;
    return rc;
}

// Explicit opt-in only: never called by the scan or force paths.
static BOOL owned_path(const wchar_t *path) {
    HKEY hives[]={HKEY_LOCAL_MACHINE,HKEY_CURRENT_USER};
    const wchar_t *roots[]={L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"};
    for (int i=0;i<2;i++) for (int j=0;j<2;j++) {
        HKEY root;
        if (RegOpenKeyExW(hives[i],roots[j],0,KEY_READ|KEY_WOW64_64KEY,&root)) continue;
        wchar_t leaf[256],loc[4096],name[512],source[512];
        BOOL match=FALSE;
        for (DWORD k=0;!RegEnumKeyW(root,k,leaf,256);k++) {
            swprintf(source,512,L"%ls\\%ls\\%ls",i?L"HKCU":L"HKLM",roots[j],leaf);
            HKEY key;
            if (RegOpenKeyExW(root,leaf,0,KEY_READ,&key)) continue;
            DWORD cb=sizeof name;
            if (RegGetValueW(key,NULL,L"DisplayName",RRF_RT_REG_SZ,NULL,name,&cb) || !*name) { RegCloseKey(key); continue; }
            DWORD cb2=sizeof loc;
            BOOL have_loc=!RegGetValueW(key,NULL,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,loc,&cb2) && *loc;
            if (!have_loc) {
                // Blank-location registration: align with the UI gate by
                // resolving the folder natively instead of skipping it.
                wchar_t resolved[MAX_PATH];
                if (!resolved_folder(key,source,name,resolved,MAX_PATH,TRUE)) { RegCloseKey(key); continue; }
                wcscpy_s(loc,MAX_PATH,resolved);
            }
            normalize_loc(loc,loc,sizeof loc/sizeof *loc);
            wchar_t *end=loc+wcslen(loc);
            while (end>loc && end[-1]==L'\\') *--end=0;
            if (!paths_equal(loc,path)) { RegCloseKey(key); continue; }
            match=owned_folder(key,path,name,!i,source,NULL);
            RegCloseKey(key);
            if (match) break;
        }
        RegCloseKey(root);
        if (match) return TRUE;
    }
    return FALSE;
}

int bleep_schedule_delete(const wchar_t *path,int apply) {
    if (!path || !canonical_target(path,TRUE) || protected_install_dir(path) ||
        shared_install(L"",path) || !owned_path(path)) return 0;
    if (!apply) return 1;
    // Record first: a crash between scheduling and recording must never
    // leave a pending delete with no restart record. On schedule failure
    // the record is removed again so no phantom pending delete remains.
    if (!bleep_restart_record(path,L"")) return -2;
    if (!MoveFileExW(path,NULL,MOVEFILE_DELAY_UNTIL_REBOOT)) {
        DWORD err=GetLastError();
        HKEY rec;
        if (!RegOpenKeyExW(HKEY_CURRENT_USER,restart_key,0,KEY_SET_VALUE,&rec)) {
            RegDeleteValueW(rec,path);
            RegCloseKey(rec);
            delete_key_if_empty(HKEY_CURRENT_USER,restart_key);
            sweep_bleep_parents(HKEY_CURRENT_USER);
        }
        return err==ERROR_ACCESS_DENIED || err==ERROR_PRIVILEGE_NOT_HELD ? -13 : -1;
    }
    return 1;
}

// W2 audit log: best-effort append-only JSONL at
// %LOCALAPPDATA%\Bleep\logs\bleep-audit.jsonl. A failed append never
// changes the operation result; --purge-tag remains the only eraser of
// recovery records, and the log is local-only (never uploaded).
static void audit_append(const wchar_t *action,const wchar_t *target,int rc) {
    wchar_t dir[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,0,dir))) return;
    if (wcslen(dir)+32>=MAX_PATH) return;
    wcscat_s(dir,MAX_PATH,L"\\" BLEEP_DISPLAY_W);
    CreateDirectoryW(dir,NULL);
    wcscat_s(dir,MAX_PATH,L"\\logs");
    CreateDirectoryW(dir,NULL);
    wchar_t path[MAX_PATH];
    swprintf(path,MAX_PATH,L"%ls\\" BLEEP_NAME_W L"-audit.jsonl",dir);
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t line[4096];
    int n=swprintf(line,4096,
        L"{\"ts\":\"%04u-%02u-%02uT%02u:%02u:%02u\",\"action\":\"%ls\",\"target\":\"",
        st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,action);
    if (n<0) return;
    size_t len=(size_t)n;
    for (const wchar_t *p=target;*p && len+4<4096;p++) {
        if (*p==L'"' || *p==L'\\') line[len++]=L'\\';
        line[len++]=(*p<L' ') ? L'?' : *p;
    }
    int tail=swprintf(line+len,4096-len,L"\",\"rc\":%d}\r\n",rc);
    if (tail<0) return;
    len+=(size_t)tail;
    char utf8[8192];
    int bytes=WideCharToMultiByte(CP_UTF8,0,line,(int)len,NULL,0,NULL,NULL);
    if (bytes<=0 || bytes>=(int)sizeof utf8) return;
    if (!WideCharToMultiByte(CP_UTF8,0,line,(int)len,utf8,bytes,NULL,NULL)) return;
    HANDLE h=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,
        OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if (h==INVALID_HANDLE_VALUE) return;
    DWORD written=0;
    WriteFile(h,utf8,(DWORD)bytes,&written,NULL);
    CloseHandle(h);
}

// W2 portable-at-path: remove an explicit user-pointed folder that has
// no registration. Gates mirror bleep_schedule_delete (canonical,
// unprotected, unshared) plus a top-level executable requirement, so a
// mis-pointed data folder is refused. Apply recycles via the same
// Recycle-Bin-first path as force removal; nothing is permanent.
int bleep_portable_remove(const wchar_t *path,int apply) {
    if (!path || !canonical_target(path,TRUE) || protected_install_dir(path) ||
        shared_install(L"",path)) return 0;
    wchar_t pat[MAX_PATH];
    if (swprintf(pat,MAX_PATH,L"%ls\\*.exe",path)<0) return 0;
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pat,&fd);
    if (h==INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    if (!apply) return 1;
    HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    BOOL owned=SUCCEEDED(init);
    if (init==RPC_E_CHANGED_MODE) {
        init=CoInitializeEx(NULL,COINIT_MULTITHREADED);
        owned=SUCCEEDED(init);
    }
    BOOL gone=FAILED(init) ? FALSE : recycle_quarantine(path,FALSE);
    if (owned) CoUninitialize();
    int rc=gone ? 1 : -1;
    audit_append(L"portable-remove",path,rc);
    return rc;
}

// W2 thin winget: absolute System32 resolution (never PATH lookup),
// exact-id uninstall only. apply=0 is the preflight (winget present and
// id well-formed); the Blood CLI prints the `winget list` preview text.
int bleep_winget_uninstall(const wchar_t *id,int apply) {
    if (!id || !*id || wcslen(id)>=256 || id[0]==L'-' || wcscmp(id,L".")==0) return -22;
    for (const wchar_t *p=id; *p; ++p) {
        wchar_t c=*p;
        int ok=(c>=L'0'&&c<=L'9')||(c>=L'A'&&c<=L'Z')||(c>=L'a'&&c<=L'z')||c==L'.'||c==L'-'||c==L'_';
        if (!ok) return -22;
    }
    if (wcsstr(id,L"..")) return -22;
    wchar_t exe[MAX_PATH];
    UINT n=GetSystemDirectoryW(exe,MAX_PATH);
    if (!n || n+16>=MAX_PATH) return -21;
    wcscat_s(exe,MAX_PATH,L"\\winget.exe");
    if (GetFileAttributesW(exe)==INVALID_FILE_ATTRIBUTES) return -21;
    if (!apply) return 1;
    wchar_t cmd[1024];
    if (swprintf(cmd,1024,L"\"%ls\" uninstall --id \"%ls\" --exact --silent",exe,id)<0) return -23;
    STARTUPINFOW si={sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(NULL,cmd,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)) return -23;
    DWORD wait=WaitForSingleObject(pi.hProcess,180000);
    DWORD code=0;
    int rc;
    if (wait==WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess,1);
        rc=-24;
    } else if (GetExitCodeProcess(pi.hProcess,&code) && code==0) rc=1;
    else rc=-23;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    audit_append(L"winget-uninstall",id,rc);
    return rc;
}

// W2 cross-session undo: restore a quarantined folder by recovery tag
// (the in-memory bleep_undo only works in the session that quarantined).
// Reads src/name/location from the retained Recovery record and reuses
// restore_folder, which re-validates removed(shared/protected) state.
// apply=0 is the preview: record present, quarantine folder canonical,
// original path currently absent.
int bleep_undo_tag(const wchar_t *tag,int apply) {
    GUID id;
    if (!valid_tag_guid(tag,&id)) return 0;
    wchar_t quarantine[MAX_PATH],src[512],loc[MAX_PATH],name[512];
    HKEY found_hive=NULL;
    HKEY key=open_recovery(tag,KEY_READ,&found_hive,NULL,NULL,NULL,NULL);
    if (!key) return 0;
    DWORD cb=sizeof src;
    BOOL ok=!RegGetValueW(key,NULL,L"BleepOriginalSource",RRF_RT_REG_SZ,NULL,src,&cb) &&
        *src && wcslen(src)<=400 &&
        (!wcsncmp(src,L"HKLM\\",5) || !wcsncmp(src,L"HKCU\\",5)) &&
        wcsstr(src,L"\\CurrentVersion\\Uninstall\\");
    cb=sizeof quarantine;
    ok=ok && !RegGetValueW(key,NULL,L"BleepQuarantinePath",RRF_RT_REG_SZ,NULL,quarantine,&cb) &&
        *quarantine && !wcsstr(quarantine,L"..");
    cb=sizeof name;
    ok=ok && !RegGetValueW(key,NULL,L"DisplayName",RRF_RT_REG_SZ,NULL,name,&cb) && *name;
    if (ok) {
        cb=sizeof loc;
        if (RegGetValueW(key,NULL,L"InstallLocation",RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,NULL,loc,&cb) || !*loc) {
            wchar_t suffix[64];
            swprintf(suffix,64,QUARANTINE_SUFFIX_FMT,tag);
            size_t qlen=wcslen(quarantine),slen=wcslen(suffix);
            if (qlen<=slen || _wcsicmp(quarantine+qlen-slen,suffix)) ok=FALSE;
            else {
                wcsncpy_s(loc,MAX_PATH,quarantine,qlen-slen);
                if (!*loc) ok=FALSE;
            }
        }
    }
    RegCloseKey(key);
    if (!ok || wcslen(loc)+48>=MAX_PATH) return 0;
    normalize_loc(loc,loc,MAX_PATH);
    wchar_t *end=loc+wcslen(loc);
    while (end>loc && end[-1]==L'\\') *--end=0;
    if (!apply) {
        SetLastError(ERROR_SUCCESS);
        BOOL absent=GetFileAttributesW(loc)==INVALID_FILE_ATTRIBUTES &&
            GetLastError()==ERROR_FILE_NOT_FOUND;
        return absent && canonical_target(quarantine,TRUE) &&
            !shared_install(src,loc) && !protected_install_dir(loc) ? 1 : 0;
    }
    int rc=restore_folder(src,name,loc,tag) ? 1 : 0;
    if (rc) {
        if (!_wcsicmp(last_tag,tag)) *last_tag=0;
        audit_append(L"undo-tag",tag,1);
    }
    return rc;
}
