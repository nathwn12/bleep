#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#include <roapi.h>
#include <winstring.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../generated/identity.h"

/* Minimal WinRT ABI declarations (no C++/WinRT or third-party headers).
 * Interface vtables are exact prefixes of the Windows SDK WinRT ABI. */
#define BL_INSPECTABLE_VTBL \
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *, REFIID, void **); \
    ULONG (STDMETHODCALLTYPE *AddRef)(void *); \
    ULONG (STDMETHODCALLTYPE *Release)(void *); \
    HRESULT (STDMETHODCALLTYPE *GetIids)(void *, ULONG *, IID **); \
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void *, HSTRING *); \
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void *, TrustLevel *)

typedef struct BlInspectableVtbl { BL_INSPECTABLE_VTBL; } BlInspectableVtbl;
typedef struct BlInspectable { const BlInspectableVtbl *vtbl; } BlInspectable;

static void bl_release(void *p) {
    if (p) ((BlInspectable *)p)->vtbl->Release(p);
}

typedef struct BlIterableVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *First)(void *, void **);
} BlIterableVtbl;

typedef struct BlIteratorVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Current)(void *, void **);
    HRESULT (STDMETHODCALLTYPE *get_HasCurrent)(void *, boolean *);
    HRESULT (STDMETHODCALLTYPE *MoveNext)(void *, boolean *);
    HRESULT (STDMETHODCALLTYPE *GetMany)(void *, unsigned, void **, unsigned *);
} BlIteratorVtbl;

typedef struct BlVectorViewVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *GetAt)(void *, unsigned, void **);
    HRESULT (STDMETHODCALLTYPE *get_Size)(void *, unsigned *);
} BlVectorViewVtbl;

typedef struct BlAsyncInfoVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Id)(void *, unsigned *);
    HRESULT (STDMETHODCALLTYPE *get_Status)(void *, int *);
    HRESULT (STDMETHODCALLTYPE *get_ErrorCode)(void *, HRESULT *);
    HRESULT (STDMETHODCALLTYPE *Cancel)(void *);
    HRESULT (STDMETHODCALLTYPE *Close)(void *);
} BlAsyncInfoVtbl;
typedef struct BlAsyncInfo { const BlAsyncInfoVtbl *vtbl; } BlAsyncInfo;

enum { BL_ASYNC_STARTED = 0, BL_ASYNC_COMPLETED = 1, BL_ASYNC_CANCELED = 2, BL_ASYNC_ERROR = 3 };

typedef struct BlStorageItemVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *RenameAsyncOverloadDefaultOptions)(void *, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *RenameAsync)(void *, HSTRING, int, void **);
    HRESULT (STDMETHODCALLTYPE *DeleteAsyncOverloadDefaultOptions)(void *, void **);
    HRESULT (STDMETHODCALLTYPE *DeleteAsync)(void *, int, void **);
    HRESULT (STDMETHODCALLTYPE *GetBasicPropertiesAsync)(void *, void **);
    HRESULT (STDMETHODCALLTYPE *get_Name)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_Path)(void *, HSTRING *);
} BlStorageItemVtbl;
typedef struct BlStorageItem { const BlStorageItemVtbl *vtbl; } BlStorageItem;

typedef struct BlPackageVersion { uint16_t Major, Minor, Build, Revision; } BlPackageVersion;

typedef struct BlPackageIdVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Name)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_Version)(void *, BlPackageVersion *);
    HRESULT (STDMETHODCALLTYPE *get_Architecture)(void *, int *);
    HRESULT (STDMETHODCALLTYPE *get_ResourceId)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_Publisher)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_PublisherId)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_FullName)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_FamilyName)(void *, HSTRING *);
} BlPackageIdVtbl;
typedef struct BlPackageId { const BlPackageIdVtbl *vtbl; } BlPackageId;

typedef struct BlPackageVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Id)(void *, BlPackageId **);
    HRESULT (STDMETHODCALLTYPE *get_InstalledLocation)(void *, BlStorageItem **);
    HRESULT (STDMETHODCALLTYPE *get_IsFramework)(void *, boolean *);
    HRESULT (STDMETHODCALLTYPE *get_Dependencies)(void *, void **);
} BlPackageVtbl;
typedef struct BlPackage { const BlPackageVtbl *vtbl; } BlPackage;

typedef struct BlPackage2Vtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_DisplayName)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_PublisherDisplayName)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_Description)(void *, HSTRING *);
    HRESULT (STDMETHODCALLTYPE *get_Logo)(void *, void **);
    HRESULT (STDMETHODCALLTYPE *get_IsResourcePackage)(void *, boolean *);
    HRESULT (STDMETHODCALLTYPE *get_IsBundle)(void *, boolean *);
    HRESULT (STDMETHODCALLTYPE *get_IsDevelopmentMode)(void *, boolean *);
} BlPackage2Vtbl;
typedef struct BlPackage2 { const BlPackage2Vtbl *vtbl; } BlPackage2;

typedef struct BlPackage3Vtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Status)(void *, void **);
    HRESULT (STDMETHODCALLTYPE *get_InstalledDate)(void *, INT64 *);
} BlPackage3Vtbl;
typedef struct BlPackage3 { const BlPackage3Vtbl *vtbl; } BlPackage3;

typedef struct BlPackage4Vtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_SignatureKind)(void *, int *);
    HRESULT (STDMETHODCALLTYPE *get_IsOptional)(void *, boolean *);
    HRESULT (STDMETHODCALLTYPE *VerifyContentIntegrityAsync)(void *, void **);
} BlPackage4Vtbl;
typedef struct BlPackage4 { const BlPackage4Vtbl *vtbl; } BlPackage4;

typedef struct BlPackageManagerVtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *AddPackageAsync)(void *, void *, void *, int, void **);
    HRESULT (STDMETHODCALLTYPE *UpdatePackageAsync)(void *, void *, void *, int, void **);
    HRESULT (STDMETHODCALLTYPE *RemovePackageAsync)(void *, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *StagePackageAsync)(void *, void *, void *, void **);
    HRESULT (STDMETHODCALLTYPE *RegisterPackageAsync)(void *, void *, void *, int, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackages)(void *, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackagesByUserSecurityId)(void *, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackagesByNamePublisher)(void *, HSTRING, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackagesByUserSecurityIdNamePublisher)(void *, HSTRING, HSTRING, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *FindUsers)(void *, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *SetPackageState)(void *, HSTRING, int);
    HRESULT (STDMETHODCALLTYPE *FindPackageByPackageFullName)(void *, HSTRING, BlPackage **);
    HRESULT (STDMETHODCALLTYPE *CleanupPackageForUserAsync)(void *, HSTRING, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackagesByPackageFamilyName)(void *, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackagesByUserSecurityIdPackageFamilyName)(void *, HSTRING, HSTRING, void **);
    HRESULT (STDMETHODCALLTYPE *FindPackageByUserSecurityIdPackageFullName)(void *, HSTRING, HSTRING, BlPackage **);
} BlPackageManagerVtbl;
typedef struct BlPackageManager { const BlPackageManagerVtbl *vtbl; } BlPackageManager;

typedef struct BlPackageManager9Vtbl {
    BL_INSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *FindProvisionedPackages)(void *, void **);
} BlPackageManager9Vtbl;
typedef struct BlPackageManager9 { const BlPackageManager9Vtbl *vtbl; } BlPackageManager9;

/* Interface identifiers from windows.management.deployment.idl / windows.applicationmodel.idl */
static const IID BL_IID_ACTIVATION_FACTORY =
    {0x00000035,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const IID BL_IID_PACKAGE_MANAGER =
    {0x9a7d4b65,0x5e8f,0x4fc7,{0xa2,0xe5,0x7f,0x69,0x25,0xcb,0x8b,0x53}};
static const IID BL_IID_PACKAGE_MANAGER9 =
    {0x1aa79035,0xcc71,0x4b2e,{0x80,0xa6,0xc7,0x04,0x1d,0x85,0x79,0xa7}};
static const IID BL_IID_PACKAGE2 = {0xa6612fb6,0x7688,0x4ace,{0x95,0xfb,0x35,0x95,0x38,0xe7,0xaa,0x01}};
static const IID BL_IID_PACKAGE3 = {0x5f738b61,0xf86a,0x4917,{0x93,0xd1,0xf1,0xee,0x9d,0x3b,0x35,0xd9}};
static const IID BL_IID_ASYNC_INFO = {0x00000036,0,0,{0xc0,0,0,0,0,0,0,0x46}};
static const IID BL_IID_PACKAGE4 = {0x65aed1ae,0xb95b,0x450c,{0x88,0x2b,0x62,0x55,0x18,0x7f,0x39,0x7e}};
static const IID BL_IID_STORAGE_ITEM = {0x4207a996,0xca2f,0x42f7,{0xbd,0xe8,0x8b,0x10,0x45,0x7a,0x7f,0x30}};

static const wchar_t BL_PACKAGE_MANAGER_CLASS[] = L"Windows.Management.Deployment.PackageManager";

typedef struct {
    wchar_t full[512], family[256], display[512], publisher[256], version[64], location[1024];
    wchar_t installed[11], bytes[24], installed_ticks[24];
    /* Relative main executable from AppxManifest.xml (<Application
     * Executable="...">), or "" when the manifest has none. Joined with
     * the install location by the UI for icon extraction. */
    wchar_t app_exec[512];
    int is_user, is_machine;
    const wchar_t *type;
} BlPkg;

typedef struct { BlPkg *items; size_t count, cap; } BlPkgList;

typedef struct { wchar_t *data; size_t len, cap; } BlText;

static int bl_text_add(BlText *t, const wchar_t *s) {
    size_t n = wcslen(s);
    if (t->len + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap * 2 : 8192;
        while (cap < t->len + n + 1) cap *= 2;
        wchar_t *p = realloc(t->data, cap * sizeof(wchar_t));
        if (!p) return 0;
        t->data = p;
        t->cap = cap;
    }
    memcpy(t->data + t->len, s, (n + 1) * sizeof(wchar_t));
    t->len += n;
    return 1;
}

static void bl_hstr_get(HSTRING h, wchar_t *dst, size_t cap) {
    dst[0] = 0;
    if (!h || cap < 2) return;
    uint32_t n = 0;
    const wchar_t *p = WindowsGetStringRawBuffer(h, &n);
    if (!p) return;
    if (n >= cap) n = (uint32_t)(cap - 1);
    wmemcpy(dst, p, n);
    dst[n] = 0;
}

static void bl_clean_field(wchar_t *s) {
    for (; *s; s++) if (*s == L'\t' || *s == L'\r' || *s == L'\n') *s = L' ';
}

static int bl_list_add(BlPkgList *list, const BlPkg *pkg) {
    for (size_t i = 0; i < list->count; i++) {
        if (!_wcsicmp(list->items[i].full, pkg->full)) {
            list->items[i].is_user |= pkg->is_user;
            list->items[i].is_machine |= pkg->is_machine;
            return 1;
        }
    }
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 64;
        BlPkg *p = realloc(list->items, cap * sizeof(BlPkg));
        if (!p) return 0;
        list->items = p;
        list->cap = cap;
    }
    list->items[list->count++] = *pkg;
    return 1;
}

static HRESULT bl_activate(void **out, int *initialized) {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    *initialized = SUCCEEDED(hr);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return hr;
    *out = NULL;
    HSTRING cls = NULL;
    hr = WindowsCreateString(BL_PACKAGE_MANAGER_CLASS,
                             (uint32_t)(sizeof(BL_PACKAGE_MANAGER_CLASS) / sizeof(wchar_t) - 1), &cls);
    if (SUCCEEDED(hr)) {
        void *factory = NULL;
        hr = RoGetActivationFactory(cls, &BL_IID_ACTIVATION_FACTORY, &factory);
        WindowsDeleteString(cls);
        if (SUCCEEDED(hr)) {
            BlInspectable *af = factory;
            IInspectable *inst = NULL;
            HRESULT (STDMETHODCALLTYPE *ActivateInstance)(void *, IInspectable **) =
                (void *)(((void **)af->vtbl)[6]);
            hr = ActivateInstance(factory, &inst);
            if (SUCCEEDED(hr)) {
                hr = ((BlInspectable *)inst)->vtbl->QueryInterface(inst, &BL_IID_PACKAGE_MANAGER, out);
                bl_release(inst);
            }
            bl_release(factory);
        }
    }
    if (FAILED(hr) && *initialized) RoUninitialize();
    return hr;
}

static void bl_deactivate(int initialized) {
    if (initialized) RoUninitialize();
}

static const wchar_t *bl_package_type(BlPackage *pkg) {
    BlPackage2 *p2 = NULL;
    BlPackage4 *p4 = NULL;
    boolean flag = 0;
    const wchar_t *type = L"Main";
    if (SUCCEEDED(pkg->vtbl->get_IsFramework(pkg, &flag)) && flag) return L"Framework";
    if (SUCCEEDED(((BlInspectable *)pkg)->vtbl->QueryInterface(pkg, &BL_IID_PACKAGE2, (void **)&p2))) {
        if (SUCCEEDED(p2->vtbl->get_IsResourcePackage(p2, &flag)) && flag) type = L"Resource";
        else if (SUCCEEDED(p2->vtbl->get_IsBundle(p2, &flag)) && flag) type = L"Bundle";
        bl_release(p2);
    }
    if (SUCCEEDED(((BlInspectable *)pkg)->vtbl->QueryInterface(pkg, &BL_IID_PACKAGE4, (void **)&p4))) {
        if (SUCCEEDED(p4->vtbl->get_IsOptional(p4, &flag)) && flag) type = L"Optional";
        bl_release(p4);
    }
    return type;
}

/* Case-insensitive ASCII substring search (needle must be lowercase). */
static long bl_find_ci(const char *buf, size_t len, const char *needle, size_t from) {
    size_t nlen = strlen(needle);
    if (!nlen || len < nlen) return -1;
    for (size_t i = from; i + nlen <= len; i++) {
        size_t j = 0;
        while (j < nlen) {
            char c = buf[i + j];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (c != needle[j]) break;
            j++;
        }
        if (j == nlen) return (long)i;
    }
    return -1;
}

/* Parse the first <Application Executable="..."> from AppxManifest.xml
 * under the install location into out (relative path, UTF-8 decoded).
 * Bounded read; leaves out empty on any failure. */
static void bl_manifest_executable(const wchar_t *location, wchar_t *out, size_t cap) {
    out[0] = 0;
    if (!location || !*location || cap < 2) return;
    size_t llen = wcslen(location);
    if (llen + 20 >= 1200) return;
    wchar_t path[1200];
    swprintf(path, 1200, L"%.*ls\\AppxManifest.xml", (int)llen, location);
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    size_t capb = 512 * 1024, len = 0;
    char *buf = malloc(capb + 1);
    if (buf) {
        DWORD got = 0;
        while (len < capb && ReadFile(f, buf + len, (DWORD)(capb - len), &got, NULL) && got > 0)
            len += got;
        buf[len] = 0;
    }
    CloseHandle(f);
    if (!buf) return;
    size_t pos = 0;
    for (int tries = 0; tries < 16; tries++) {
        long tag = bl_find_ci(buf, len, "<application", pos);
        if (tag < 0) break;
        long tend = bl_find_ci(buf, len, ">", (size_t)tag);
        if (tend < 0) break;
        long ex = bl_find_ci(buf, len, "executable", (size_t)tag);
        if (ex >= 0 && ex < tend) {
            size_t i = (size_t)ex + 10;
            while (i < (size_t)tend && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
            if (i < (size_t)tend && buf[i] == '=') {
                i++;
                while (i < (size_t)tend && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
                if (i < (size_t)tend && (buf[i] == '"' || buf[i] == '\'')) {
                    char quote = buf[i++];
                    size_t vstart = i;
                    while (i < len && buf[i] != quote) i++;
                    if (i > vstart && i <= len) {
                        int n = MultiByteToWideChar(CP_UTF8, 0, buf + vstart, (int)(i - vstart), NULL, 0);
                        if (n > 0 && (size_t)n < cap)
                            MultiByteToWideChar(CP_UTF8, 0, buf + vstart, (int)(i - vstart), out, (int)cap);
                    }
                    break;
                }
            }
        }
        pos = (size_t)tend + 1;
    }
    free(buf);
}

static int bl_read_package(BlPackage *pkg, int is_user, int is_machine, BlPkg *rec) {
    BlPackageId *id = NULL;
    BlPackage2 *p2 = NULL;
    BlStorageItem *folder = NULL;
    BlPackageVersion ver = {0};
    HSTRING hs = NULL;
    wchar_t name[256] = {0};

    memset(rec, 0, sizeof(*rec));
    rec->is_user = is_user;
    rec->is_machine = is_machine;
    rec->type = bl_package_type(pkg);

    HRESULT hr = pkg->vtbl->get_Id(pkg, &id);
    if (FAILED(hr)) return 0;
    if (SUCCEEDED(id->vtbl->get_FullName(id, &hs))) { bl_hstr_get(hs, rec->full, 512); WindowsDeleteString(hs); hs = NULL; }
    if (SUCCEEDED(id->vtbl->get_FamilyName(id, &hs))) { bl_hstr_get(hs, rec->family, 256); WindowsDeleteString(hs); hs = NULL; }
    if (SUCCEEDED(id->vtbl->get_Name(id, &hs))) { bl_hstr_get(hs, name, 256); WindowsDeleteString(hs); hs = NULL; }
    if (SUCCEEDED(id->vtbl->get_Version(id, &ver))) {
        swprintf(rec->version, 64, L"%u.%u.%u.%u",
                 (unsigned)ver.Major, (unsigned)ver.Minor, (unsigned)ver.Build, (unsigned)ver.Revision);
    }
    bl_release(id);

    if (SUCCEEDED(((BlInspectable *)pkg)->vtbl->QueryInterface(pkg, &BL_IID_PACKAGE2, (void **)&p2))) {
        if (SUCCEEDED(p2->vtbl->get_DisplayName(p2, &hs)) && WindowsGetStringRawBuffer(hs, NULL)) {
            bl_hstr_get(hs, rec->display, 512);
            WindowsDeleteString(hs);
            hs = NULL;
        }
        if (SUCCEEDED(p2->vtbl->get_PublisherDisplayName(p2, &hs))) {
            bl_hstr_get(hs, rec->publisher, 256);
            WindowsDeleteString(hs);
            hs = NULL;
        }
        bl_release(p2);
    }
    BlPackage3 *p3 = NULL;
    if (SUCCEEDED(pkg->vtbl->QueryInterface(pkg, &BL_IID_PACKAGE3, (void **)&p3))) {
        INT64 ticks = 0;
        if (SUCCEEDED(p3->vtbl->get_InstalledDate(p3, &ticks)) && ticks > 0) {
            swprintf(rec->installed_ticks, 24, L"%lld", (long long)ticks);
            FILETIME ft = {(DWORD)ticks, (DWORD)(ticks >> 32)};
            SYSTEMTIME utc, local;
            if (FileTimeToSystemTime(&ft, &utc) &&
                SystemTimeToTzSpecificLocalTime(NULL, &utc, &local) && local.wYear <= 9999)
                swprintf(rec->installed, 11, L"%04d-%02d-%02d", local.wYear, local.wMonth, local.wDay);
        }
        bl_release(p3);
    }
    if (!_wcsnicmp(rec->display, L"ms-resource:", 12)) rec->display[0] = 0;
    if (!_wcsnicmp(rec->publisher, L"ms-resource:", 12) ||
        !_wcsnicmp(rec->publisher, L"CN=", 3)) rec->publisher[0] = 0;
    if (!rec->display[0] && wcscmp(rec->type, L"Bundle"))
        wcscpy_s(rec->display, 512, name[0] ? name : rec->full);

    if (SUCCEEDED(pkg->vtbl->get_InstalledLocation(pkg, &folder)) && folder) {
        BlStorageItem *item = NULL;
        if (SUCCEEDED(((BlInspectable *)folder)->vtbl->QueryInterface(folder, &BL_IID_STORAGE_ITEM, (void **)&item))) {
            if (SUCCEEDED(item->vtbl->get_Path(item, &hs))) {
                if (WindowsGetStringLen(hs) < 1024) bl_hstr_get(hs, rec->location, 1024);
                WindowsDeleteString(hs);
            }
            bl_release(item);
        }
        bl_release(folder);
    }
    bl_manifest_executable(rec->location, rec->app_exec, 512);
    return rec->full[0] != 0;
}

static int bl_enum_iterable(void *iterable, BlPkgList *list, int is_user, int is_machine) {
    BlIterableVtbl *vt = *(BlIterableVtbl **)iterable;
    void *it = NULL;
    HRESULT hr = vt->First(iterable, &it);
    if (FAILED(hr)) return 0;
    if (!it) return 0;
    BlIteratorVtbl *ivt = *(BlIteratorVtbl **)it;
    int added = 0;
    boolean has = 0;
    while (SUCCEEDED(ivt->get_HasCurrent(it, &has)) && has) {
        BlPackage *pkg = NULL;
        if (SUCCEEDED(ivt->get_Current(it, (void **)&pkg)) && pkg) {
            BlPkg rec;
            if (bl_read_package(pkg, is_user, is_machine, &rec)) {
                if (bl_list_add(list, &rec)) added++;
            }
            bl_release(pkg);
        }
        if (FAILED(ivt->MoveNext(it, &has)) || !has) break;
    }
    bl_release(it);
    return added;
}

static int bl_enum_vector_view(void *view, BlPkgList *list, int is_user, int is_machine) {
    BlVectorViewVtbl *vt = *(BlVectorViewVtbl **)view;
    unsigned size = 0, added = 0;
    if (FAILED(vt->get_Size(view, &size))) return 0;
    for (unsigned i = 0; i < size; i++) {
        BlPackage *pkg = NULL;
        if (SUCCEEDED(vt->GetAt(view, i, (void **)&pkg)) && pkg) {
            BlPkg rec;
            if (bl_read_package(pkg, is_user, is_machine, &rec)) {
                if (bl_list_add(list, &rec)) added++;
            }
            bl_release(pkg);
        }
    }
    return (int)added;
}

static int bl_is_elevated(void) {
    HANDLE tok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return 0;
    TOKEN_ELEVATION elev = {0};
    DWORD n = 0;
    BOOL ok = GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &n);
    CloseHandle(tok);
    return ok && elev.TokenIsElevated;
}

static int bl_collect(BlPkgList *list) {
    void *factory = NULL;
    void *iterable = NULL;
    BlPackageManager *mgr = NULL;
    BlPackageManager9 *mgr9 = NULL;
    HRESULT hr;
    int initialized = 0;
    memset(list, 0, sizeof(*list));

    hr = bl_activate(&factory, &initialized);
    if (FAILED(hr)) return -2;
    mgr = factory;
    hr = mgr->vtbl->FindPackagesByUserSecurityId(mgr, NULL, &iterable);
    if (FAILED(hr)) { bl_release(mgr); bl_deactivate(initialized); return -3; }
    bl_enum_iterable(iterable, list, 1, 0);
    bl_release(iterable);
    iterable = NULL;

    if (bl_is_elevated() &&
        SUCCEEDED(((BlInspectable *)mgr)->vtbl->QueryInterface(mgr, &BL_IID_PACKAGE_MANAGER9, (void **)&mgr9))) {
        if (SUCCEEDED(mgr9->vtbl->FindProvisionedPackages(mgr9, &iterable))) {
            bl_enum_vector_view(iterable, list, 0, 1);
            bl_release(iterable);
        }
    }
    bl_release(mgr9);
    bl_release(mgr);
    bl_deactivate(initialized);
    return (int)list->count;
}

int bleep_store_list(uint64_t hwnd, uint64_t cap, uint64_t flags) {
    (void)hwnd; (void)cap; (void)flags;
    BlPkgList list;
    int n = bl_collect(&list);
    free(list.items);
    return n;
}

/* Logical bytes under InstalledLocation. Never publish partial totals. */
static int bl_tree_size(wchar_t *path, size_t len, unsigned depth, unsigned *left,
                        ULONGLONG until, ULONGLONG *bytes) {
    if (depth > 32 || len + 3 > 2048 || GetTickCount64() >= until) return 0;
    wcscpy_s(path + len, 2048 - len, L"\\*");
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(path, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, 0);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    int ok = 0;
    do {
        if (!*left || GetTickCount64() >= until) goto done;
        --*left;
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) goto done;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            size_t next = len + 1 + wcslen(d.cFileName);
            if (next >= 2048) goto done;
            wcscpy_s(path + len + 1, 2047 - len, d.cFileName);
            if (!bl_tree_size(path, next, depth + 1, left, until, bytes)) goto done;
        } else {
            ULONGLONG n = ((ULONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow;
            if (UINT64_MAX - *bytes < n) goto done;
            *bytes += n;
        }
    } while (FindNextFileW(h, &d));
    ok = GetLastError() == ERROR_NO_MORE_FILES;
done:
    FindClose(h);
    return ok;
}

/* Exported folder-size measure for the ARP inventory: the same bounded
 * tree sum as bl_measure, under a tighter caller budget. Returns 1 with
 * *out_bytes set on a complete walk (an empty folder measures 0), else 0
 * unknown. Never publishes partial totals. */
int bleep_dir_size(const wchar_t *path, unsigned budget_ms, unsigned entry_cap,
                   uint64_t *out_bytes) {
    if (!path || !*path || !out_bytes || !budget_ms || !entry_cap) return 0;
    *out_bytes = 0;
    size_t len = wcslen(path);
    if (len < 4 || len >= 2044 || path[1] != L':' || path[2] != L'\\' || !path[3]) return 0;
    while (len > 3 && path[len - 1] == L'\\') len--;
    wchar_t buf[2048] = L"\\\\?\\";
    wcsncpy_s(buf + 4, 2044, path, len);
    DWORD attr = GetFileAttributesW(buf);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
    ULONGLONG bytes = 0;
    unsigned left = entry_cap;
    if (!bl_tree_size(buf, wcslen(buf), 0, &left, GetTickCount64() + budget_ms, &bytes)) return 0;
    *out_bytes = (uint64_t)bytes;
    return 1;
}

static void bl_measure(BlPkg *p, ULONGLONG deadline) {
    ULONGLONG now = GetTickCount64(), bytes = 0;
    if (!p->location[0] || now >= deadline || p->location[1] != L':' ||
        p->location[2] != L'\\' || !p->location[3]) return;
    wchar_t path[2048] = L"\\\\?\\";
    wcscpy_s(path + 4, 2044, p->location);
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    unsigned left = 50000;
    if (bl_tree_size(path, wcslen(path), 0, &left, min(deadline, now + 150), &bytes))
        swprintf(p->bytes, 24, L"%llu", bytes);
}


int bleep_store_export(const wchar_t *out_path) {
    if (!out_path || !*out_path || wcslen(out_path) >= 32768) return -1;
    BlPkgList list;
    int n = bl_collect(&list);
    if (n < 0) return n;

    BlText text = {0};
    bl_text_add(&text, L"PackageFullName\tPackageFamilyName\tDisplayName\tPublisher\tVersion\tInstallLocation\tIsUser\tIsMachine\tAppxPackageType\tInstalledDate\tSizeBytes\tInstallTimeTicks\tMainExecutable\r\n");
    ULONGLONG deadline = GetTickCount64() + 2500;
    wchar_t line[16384];
    for (size_t i = 0; i < list.count; i++) {
        BlPkg *p = &list.items[i];
        /* Provisioned bundles can lack localized properties. Only borrow
         * labels from their matching payload, never identity, dates or size. */
        if (!wcscmp(p->type, L"Bundle")) {
            for (size_t j = 0; j < list.count && p->family[0] && p->version[0]; j++) {
                BlPkg *main = &list.items[j];
                if (wcscmp(main->type, L"Main") || _wcsicmp(main->family, p->family) ||
                    wcscmp(main->version, p->version)) continue;
                if (!p->display[0]) wcscpy_s(p->display, 512, main->display);
                if (!p->publisher[0]) wcscpy_s(p->publisher, 256, main->publisher);
                break;
            }
            if (!p->display[0]) {
                size_t n = wcscspn(p->full, L"_");
                wcsncpy_s(p->display, 512, p->full, n);
            }
        }
        bl_measure(p, deadline);
        bl_clean_field(p->full); bl_clean_field(p->family); bl_clean_field(p->display);
        bl_clean_field(p->publisher); bl_clean_field(p->location); bl_clean_field(p->app_exec);
        line[0] = 0;
        int written = swprintf(line, 16384,
                               L"%.*ls\t%.*ls\t%.*ls\t%.*ls\t%.*ls\t%.*ls\t%d\t%d\t%ls\t%ls\t%ls\t%ls\t%ls",
                               511, p->full, 255, p->family, 511, p->display,
                               255, p->publisher, 63, p->version, 1023, p->location,
                               p->is_user, p->is_machine, p->type, p->installed, p->bytes,
                               p->installed_ticks, p->app_exec);
        if (written < 0) line[0] = 0;
        bl_text_add(&text, line);
        bl_text_add(&text, L"\r\n");
    }

    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data, (int)text.len, NULL, 0, NULL, NULL);
    char *utf8 = bytes > 0 ? malloc((size_t)bytes) : NULL;
    if (!utf8 || WideCharToMultiByte(CP_UTF8, 0, text.data, (int)text.len, utf8, bytes, NULL, NULL) != bytes) {
        free(utf8); free(text.data); free(list.items);
        return -4;
    }
    free(text.data);

    DWORD attr = GetFileAttributesW(out_path);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM))) {
        free(utf8); free(list.items);
        return -4;
    }
    HANDLE f = CreateFileW(out_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        free(utf8); free(list.items);
        return -4;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(f, utf8, (DWORD)bytes, &written, NULL) && written == (DWORD)bytes;
    CloseHandle(f);
    free(utf8);
    free(list.items);
    return ok ? n : -4;
}

int bleep_store_remove(const wchar_t *package_full_name, int apply) {
    if (!package_full_name || !*package_full_name || wcslen(package_full_name) >= 512) return -1;
    void *factory = NULL;
    int initialized = 0;
    HRESULT hr = bl_activate(&factory, &initialized);
    if (FAILED(hr)) return -2;
    BlPackageManager *mgr = factory;
    HSTRING hname = NULL;
    BlPackage *pkg = NULL;
    int rc = -3;

    if (FAILED(WindowsCreateString(package_full_name, (uint32_t)wcslen(package_full_name), &hname))) {
        bl_release(mgr);
        bl_deactivate(initialized);
        return -2;
    }
    hr = mgr->vtbl->FindPackageByPackageFullName(mgr, hname, &pkg);
    WindowsDeleteString(hname);
    hname = NULL;
    if (FAILED(hr) || !pkg) { bl_release(mgr);
        bl_deactivate(initialized); return -3; }
    bl_release(pkg);
    if (!apply) { bl_release(mgr);
        bl_deactivate(initialized); return 1; }

    void *op = NULL;
    if (FAILED(WindowsCreateString(package_full_name, (uint32_t)wcslen(package_full_name), &hname))) {
        bl_release(mgr);
        bl_deactivate(initialized);
        return -2;
    }
    hr = mgr->vtbl->RemovePackageAsync(mgr, hname, &op);
    WindowsDeleteString(hname);
    if (FAILED(hr) || !op) { bl_release(mgr);
        bl_deactivate(initialized); return hr == E_ACCESSDENIED ? -5 : -6; }

    BlAsyncInfo *info = NULL;
    hr = ((BlInspectable *)op)->vtbl->QueryInterface(op, &BL_IID_ASYNC_INFO, (void **)&info);
    bl_release(op);
    if (FAILED(hr) || !info) {
        bl_release(mgr);
        bl_deactivate(initialized);
        return -6;
    }
    int status = BL_ASYNC_STARTED;
    HRESULT error = S_OK;
    /* Bounded ~120s poll (W2): the old 60x50ms window conflated slow
       removals with timeouts, and completion returned the same code (2)
       as still-running. Codes now split: 1 = removed (completed),
       2 = still running at the bound, -3 = not found (preflight). */
    for (int i = 0; i < 2400; i++) {
        hr = info->vtbl->get_Status(info, &status);
        if (FAILED(hr)) break;
        if (status != BL_ASYNC_STARTED) break;
        Sleep(50);
    }
    if (FAILED(hr)) rc = -6;
    else if (status == BL_ASYNC_ERROR || status == BL_ASYNC_CANCELED) {
        info->vtbl->get_ErrorCode(info, &error);
        rc = error == E_ACCESSDENIED ? -5 : -6;
    } else if (status == BL_ASYNC_STARTED) {
        rc = 2; /* Removal initiated; still running asynchronously. */
    } else {
        info->vtbl->get_ErrorCode(info, &error);
        rc = FAILED(error) ? (error == E_ACCESSDENIED ? -5 : -6) : 1;
    }
    if (status != BL_ASYNC_STARTED) info->vtbl->Close(info);
    bl_release(info);
    bl_release(mgr);
        bl_deactivate(initialized);
    return rc;
}

/* Asynchronous Store discovery: startup stays fast and the scan runs only
 * when the Store tab requests it, writing to %TEMP%\bleep-store.tsv. */
typedef struct { wchar_t path[MAX_PATH]; } BlStoreJob;

static HANDLE bl_store_worker = NULL;
static int bl_store_result = 0;

static int bl_store_resolve_path(const wchar_t *out, DWORD cap) {
    if (!out || cap < 2) return 0;
    wchar_t dir[MAX_PATH];
    UINT n = GetTempPathW(MAX_PATH, dir);
    if (!n || n >= MAX_PATH || (DWORD)n + 40 >= cap) return 0;
    wchar_t *dst = (wchar_t *)out;
    memcpy(dst, dir, n * sizeof(wchar_t));
    // Per-process filename: two bleep instances must not clobber one job.
    int wrote = swprintf_s(dst + n, cap - n, L"%ls-store-%lu.tsv", BLEEP_NAME_W, (unsigned long)GetCurrentProcessId());
    return wrote > 0;
}

static unsigned __stdcall bl_store_worker_fn(void *arg) {
    BlStoreJob *job = (BlStoreJob *)arg;
    int rc = bleep_store_export(job->path);
    free(job);
    return (unsigned)rc;
}

// Dead-process store-temp sweep: bleep-store-<pid>.tsv files whose owner
// pid is gone are deleted before a new job starts, so a crash-killed GUI
// leaves at most one stale file instead of accumulating one per pid.
static void sweep_dead_store_files(void) {
    wchar_t dir[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir);
    if (!n || n+32>=MAX_PATH) return;
    wchar_t pat[MAX_PATH];
    swprintf(pat,MAX_PATH,L"%ls%ls-store-*.tsv",dir,BLEEP_NAME_W);
    DWORD self=GetCurrentProcessId();
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pat,&fd);
    if (h==INVALID_HANDLE_VALUE) return;
    int count=0;
    do {
        if (++count>256) break;
        const wchar_t *p=fd.cFileName;
        wchar_t prefix[64];
        swprintf(prefix, 64, L"%ls-store-", BLEEP_NAME_W);
        if (_wcsnicmp(p, prefix, (int)wcslen(prefix))) continue;
        p+=12;
        unsigned long pid=0;
        int digits=0;
        while (*p>=L'0' && *p<=L'9') { pid=pid*10+(unsigned long)(*p-L'0'); digits++; p++; }
        if (!digits || _wcsicmp(p,L".tsv") || !pid || pid==self) continue;
        HANDLE hp=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,(DWORD)pid);
        int dead=0;
        if (!hp) dead=1;
        else {
            DWORD code=0;
            dead=!(GetExitCodeProcess(hp,&code) && code==STILL_ACTIVE);
            CloseHandle(hp);
        }
        if (dead && wcslen(dir)+wcslen(fd.cFileName)<MAX_PATH) {
            wchar_t full[MAX_PATH];
            swprintf(full,MAX_PATH,L"%ls%ls",dir,fd.cFileName);
            DeleteFileW(full);
        }
    } while (FindNextFileW(h,&fd));
    FindClose(h);
}

/* Busy returns 3 on purpose (unlike the per-app workers): the job is
   global and idempotent, so polling the in-flight enumeration is correct. */
int bleep_store_start(void) {
    if (bl_store_worker) {
        if (WaitForSingleObject(bl_store_worker, 0) == WAIT_TIMEOUT) return 3;
        CloseHandle(bl_store_worker);
        bl_store_worker = NULL;
        bl_store_result = 0;
    }
    sweep_dead_store_files();
    BlStoreJob *job = (BlStoreJob *)malloc(sizeof(*job));
    if (!job) return 0;
    if (!bl_store_resolve_path(job->path, MAX_PATH)) { free(job); return 0; }
    uintptr_t h = _beginthreadex(NULL, 0, bl_store_worker_fn, job, 0, NULL);
    if (!h) { free(job); return 0; }
    bl_store_worker = (HANDLE)h;
    return 3;
}

int bleep_store_status(void) {
    if (!bl_store_worker) return bl_store_result;
    if (WaitForSingleObject(bl_store_worker, 0) == WAIT_TIMEOUT) return 3;
    DWORD code = 0;
    int rc = GetExitCodeThread(bl_store_worker, &code) ? (int)code : -1;
    CloseHandle(bl_store_worker);
    bl_store_worker = NULL;
    bl_store_result = rc;
    return rc;
}

int bleep_store_path(const wchar_t *out, DWORD cap) {
    return bl_store_resolve_path(out, cap);
}

/* Asynchronous Store removal: bleep_store_remove polls IAsyncInfo for up
 * to ~120s, which must never run on the UI thread. The worker runs the
 * unchanged synchronous removal (preflight and result codes 1/2/-3/-5/-6
 * preserved); the UI polls bleep_store_remove_status. Start returns 3
 * when the worker launches, -999 when a previous removal is still
 * running, -1 on a bad name, 0 when the thread cannot spawn. */
typedef struct { wchar_t name[512]; } BlRemoveJob;

static HANDLE bl_remove_worker = NULL;
static int bl_remove_result = 0;

static unsigned __stdcall bl_store_remove_worker_fn(void *arg) {
    BlRemoveJob *job = (BlRemoveJob *)arg;
    int rc = bleep_store_remove(job->name, 1);
    free(job);
    return (unsigned)rc;
}

int bleep_store_remove_start(const wchar_t *package_full_name) {
    if (!package_full_name || !*package_full_name || wcslen(package_full_name) >= 512) return -1;
    if (bl_remove_worker) {
        if (WaitForSingleObject(bl_remove_worker, 0) == WAIT_TIMEOUT) return -999;
        CloseHandle(bl_remove_worker);
        bl_remove_worker = NULL;
        bl_remove_result = 0;
    }
    BlRemoveJob *job = (BlRemoveJob *)malloc(sizeof(*job));
    if (!job) return 0;
    wcscpy_s(job->name, 512, package_full_name);
    uintptr_t h = _beginthreadex(NULL, 0, bl_store_remove_worker_fn, job, 0, NULL);
    if (!h) { free(job); return 0; }
    bl_remove_worker = (HANDLE)h;
    return 3;
}

int bleep_store_remove_status(void) {
    if (!bl_remove_worker) return bl_remove_result;
    if (WaitForSingleObject(bl_remove_worker, 0) == WAIT_TIMEOUT) return 3;
    DWORD code = 0;
    int rc = GetExitCodeThread(bl_remove_worker, &code) ? (int)code : -1;
    CloseHandle(bl_remove_worker);
    bl_remove_worker = NULL;
    bl_remove_result = rc;
    return rc;
}
