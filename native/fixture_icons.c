/* fixture_icons.c -- public brand icons embedded for documentation capture only. */
/* 18 deterministic 48x48 ICOs from public open icon repositories; no host data. */
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <wchar.h>

struct fixture_icon {
    const wchar_t *name;
    const unsigned char *data;
    DWORD len;
};

static const unsigned char ico_discord[] = {
#embed "../assets/fixture-icons/discord.ico"
};
static const unsigned char ico_spotify[] = {
#embed "../assets/fixture-icons/spotify.ico"
};
static const unsigned char ico_steam[] = {
#embed "../assets/fixture-icons/steam.ico"
};
static const unsigned char ico_brave[] = {
#embed "../assets/fixture-icons/brave.ico"
};
static const unsigned char ico_visual_studio_code[] = {
#embed "../assets/fixture-icons/visual-studio-code.ico"
};
static const unsigned char ico_obs_studio[] = {
#embed "../assets/fixture-icons/obs-studio.ico"
};
static const unsigned char ico_z7ip[] = {
#embed "../assets/fixture-icons/7-zip.ico"
};
static const unsigned char ico_inno_setup[] = {
#embed "../assets/fixture-icons/inno-setup.ico"
};
static const unsigned char ico_microsoft_edge[] = {
#embed "../assets/fixture-icons/microsoft-edge.ico"
};
static const unsigned char ico_git[] = {
#embed "../assets/fixture-icons/git.ico"
};
static const unsigned char ico_nodejs[] = {
#embed "../assets/fixture-icons/nodejs.ico"
};
static const unsigned char ico_python[] = {
#embed "../assets/fixture-icons/python.ico"
};
static const unsigned char ico_vlc[] = {
#embed "../assets/fixture-icons/vlc.ico"
};
static const unsigned char ico_notepad_plus_plus[] = {
#embed "../assets/fixture-icons/notepad-plus-plus.ico"
};
static const unsigned char ico_nvidia[] = {
#embed "../assets/fixture-icons/nvidia.ico"
};
static const unsigned char ico_blender[] = {
#embed "../assets/fixture-icons/blender.ico"
};
static const unsigned char ico_docker[] = {
#embed "../assets/fixture-icons/docker.ico"
};
static const unsigned char ico_firefox[] = {
#embed "../assets/fixture-icons/firefox.ico"
};

static const struct fixture_icon fixture_icons[] = {
    { L"discord", ico_discord, sizeof(ico_discord) },
    { L"spotify", ico_spotify, sizeof(ico_spotify) },
    { L"steam", ico_steam, sizeof(ico_steam) },
    { L"brave", ico_brave, sizeof(ico_brave) },
    { L"visual-studio-code", ico_visual_studio_code, sizeof(ico_visual_studio_code) },
    { L"obs-studio", ico_obs_studio, sizeof(ico_obs_studio) },
    { L"7-zip", ico_z7ip, sizeof(ico_z7ip) },
    { L"inno-setup", ico_inno_setup, sizeof(ico_inno_setup) },
    { L"microsoft-edge", ico_microsoft_edge, sizeof(ico_microsoft_edge) },
    { L"git", ico_git, sizeof(ico_git) },
    { L"nodejs", ico_nodejs, sizeof(ico_nodejs) },
    { L"python", ico_python, sizeof(ico_python) },
    { L"vlc", ico_vlc, sizeof(ico_vlc) },
    { L"notepad-plus-plus", ico_notepad_plus_plus, sizeof(ico_notepad_plus_plus) },
    { L"nvidia", ico_nvidia, sizeof(ico_nvidia) },
    { L"blender", ico_blender, sizeof(ico_blender) },
    { L"docker", ico_docker, sizeof(ico_docker) },
    { L"firefox", ico_firefox, sizeof(ico_firefox) },
};

/* Materialize the 18 public brand ICOs under <dir>\fixture-icons\. */
__declspec(dllexport) int bleep_fixture_icons(const wchar_t *dir) {
    if (!dir || !*dir) return 0;
    wchar_t sub[MAX_PATH];
    if (swprintf_s(sub, MAX_PATH, L"%ls\\fixture-icons", dir) < 0) return 0;
    if (!CreateDirectoryW(sub, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) return 0;
    for (size_t i = 0; i < sizeof(fixture_icons) / sizeof(fixture_icons[0]); ++i) {
        wchar_t file[MAX_PATH];
        if (swprintf_s(file, MAX_PATH, L"%ls\\%ls.ico", sub, fixture_icons[i].name) < 0) return 0;
        HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (h == INVALID_HANDLE_VALUE) return 0;
        DWORD written = 0;
        BOOL ok = WriteFile(h, fixture_icons[i].data, fixture_icons[i].len, &written, NULL);
        CloseHandle(h);
        if (!ok || written != fixture_icons[i].len) { DeleteFileW(file); return 0; }
    }
    return 1;
}

/* Remove only the fixture-icons subdir we created (its 18 named files + empty dir). */
__declspec(dllexport) int bleep_fixture_icons_cleanup(const wchar_t *dir) {
    if (!dir || !*dir) return 0;
    wchar_t sub[MAX_PATH];
    if (swprintf_s(sub, MAX_PATH, L"%ls\\fixture-icons", dir) < 0) return 0;
    for (size_t i = 0; i < sizeof(fixture_icons) / sizeof(fixture_icons[0]); ++i) {
        wchar_t file[MAX_PATH];
        if (swprintf_s(file, MAX_PATH, L"%ls\\%ls.ico", sub, fixture_icons[i].name) < 0) return 0;
        DeleteFileW(file);
    }
    return RemoveDirectoryW(sub) ? 1 : 0;
}
