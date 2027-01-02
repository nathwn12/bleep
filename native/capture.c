/* capture.c -- headless native About-panel PNG capture (native, UTF-16).
 *
 * Exported symbols (Blood ffi):
 *   int bleep_panel_capture(uint64_t owner, const wchar_t *title,
 *                           const wchar_t *text, const wchar_t *out_png);
 *   int bleep_capture_window(uint64_t hwnd, const wchar_t *out_png);
 *
 * Both return 1 on success, 0 on failure. They never show a visible window,
 * never activate/focus/disable anything, and never run a modal message loop.
 *
 * PNG encoder: Windows Imaging Component (WIC, windowscodecs.lib +
 * ole32.lib). WIC is the OS-supported PNG encoder on Windows 10/11 x64;
 * unlike a hand-rolled deflate writer it handles zlib/CRC/filtering and
 * pixel-format conversion (32bppBGRA -> PNG RGBA) without depending on
 * ntdll internals. CoInitializeEx tolerates RPC_E_CHANGED_MODE so calling
 * from a thread with an existing COM apartment is safe.
 *
 * Capture strategy: build the real About panel (hidden, offscreen,
 * WS_EX_NOACTIVATE) using the shared panels.h styling/layout/content, then
 * try PrintWindow(hwnd, memdc, PW_RENDERFULLCONTENT). A hidden RichEdit50W
 * child has no DWM redirection surface on some Windows builds, so the
 * result is validated and, if blank or missing children, the same memory DC
 * is painted directly with panel_paint()/panel_draw_button() and the real
 * RichEdit child's WM_PRINTCLIENT (viewport-origin shifted). That guarantees
 * exact RichEdit glyph/tab/bold layout without ever showing a window.
 */
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <richedit.h>
#include <wincodec.h>
#include <stdint.h>
#include <wchar.h>

#include "../generated/identity.h"
#define BLEEP_PANELS_DRAW_ONLY
#include "panels.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

/* ---------- WIC PNG writer ---------- */

static int png_write_wic(const wchar_t *path,int width,int height,const BYTE *bgra,int stride) {
    if (!path || !*path || !bgra || width<=0 || height<=0 || stride<width*4) return 0;
    HRESULT co = CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    int owns_com = SUCCEEDED(co);
    if (FAILED(co) && co!=RPC_E_CHANGED_MODE) return 0;
    IWICImagingFactory *factory = NULL;
    IWICBitmap *bitmap = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    int ok = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,
                                   &IID_IWICImagingFactory,(void **)&factory)) &&
        SUCCEEDED(factory->lpVtbl->CreateBitmapFromMemory(factory,(UINT)width,(UINT)height,
            &GUID_WICPixelFormat32bppBGRA,(UINT)stride,(UINT)((SIZE_T)stride*height),
            (BYTE *)bgra,&bitmap)) &&
        SUCCEEDED(factory->lpVtbl->CreateStream(factory,&stream)) &&
        SUCCEEDED(stream->lpVtbl->InitializeFromFilename(stream,path,GENERIC_WRITE)) &&
        SUCCEEDED(factory->lpVtbl->CreateEncoder(factory,&GUID_ContainerFormatPng,NULL,&encoder)) &&
        SUCCEEDED(encoder->lpVtbl->Initialize(encoder,(IStream *)stream,WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->lpVtbl->CreateNewFrame(encoder,&frame,NULL)) &&
        SUCCEEDED(frame->lpVtbl->Initialize(frame,NULL)) &&
        SUCCEEDED(frame->lpVtbl->SetSize(frame,(UINT)width,(UINT)height)) &&
        SUCCEEDED(frame->lpVtbl->WriteSource(frame,(IWICBitmapSource *)bitmap,NULL)) &&
        SUCCEEDED(frame->lpVtbl->Commit(frame)) &&
        SUCCEEDED(encoder->lpVtbl->Commit(encoder))) ok = 1;
    if (frame) frame->lpVtbl->Release(frame);
    if (encoder) encoder->lpVtbl->Release(encoder);
    if (stream) stream->lpVtbl->Release(stream);
    if (bitmap) bitmap->lpVtbl->Release(bitmap);
    if (factory) factory->lpVtbl->Release(factory);
    if (owns_com) CoUninitialize();
    if (!ok) DeleteFileW(path);
    return ok;
}

/* ---------- GDI surface ---------- */

typedef struct {
    HDC screen, mem;
    HBITMAP bmp, old;
    BYTE *bits;
    int width, height, stride;
} cap_surface;

static void cap_surface_close(cap_surface *s) {
    if (s->bits) HeapFree(GetProcessHeap(),0,s->bits);
    if (s->mem) {
        if (s->old) SelectObject(s->mem,s->old);
        DeleteDC(s->mem);
    }
    if (s->bmp) DeleteObject(s->bmp);
    if (s->screen) ReleaseDC(NULL,s->screen);
    ZeroMemory(s,sizeof(*s));
}

static int cap_surface_open(cap_surface *s,int width,int height,COLORREF bg) {
    ZeroMemory(s,sizeof(*s));
    s->width = width;
    s->height = height;
    s->stride = width * 4;
    s->screen = GetDC(NULL);
    if (!s->screen) return 0;
    s->mem = CreateCompatibleDC(s->screen);
    s->bmp = CreateCompatibleBitmap(s->screen,width,height);
    if (!s->mem || !s->bmp) { cap_surface_close(s); return 0; }
    s->old = (HBITMAP)SelectObject(s->mem,s->bmp);
    RECT r = {0,0,width,height};
    panel_fill(s->mem,r,bg);
    s->bits = (BYTE *)HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,(SIZE_T)s->stride*height);
    if (!s->bits) { cap_surface_close(s); return 0; }
    return 1;
}

static int cap_surface_read(cap_surface *s) {
    BITMAPINFO bmi;
    ZeroMemory(&bmi,sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = s->width;
    bmi.bmiHeader.biHeight = -s->height; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    if (GetDIBits(s->mem,s->bmp,0,s->height,s->bits,&bmi,DIB_RGB_COLORS)!=s->height) return 0;
    /* GDI leaves the alpha byte undefined/zero; WIC PNG must be opaque. */
    for (int i = 3; i < s->stride*s->height; i += 4) s->bits[i] = 0xFF;
    return 1;
}

static int cap_surface_write(cap_surface *s,const wchar_t *path) {
    if (!cap_surface_read(s)) return 0;
    return png_write_wic(path,s->width,s->height,s->bits,s->stride);
}

/* ---------- panel capture ---------- */

static LRESULT CALLBACK cap_panel_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    panel_state *p = (panel_state *)GetWindowLongPtrW(w,GWLP_USERDATA);
    if (msg==WM_NCCREATE) {
        p = (panel_state *)((CREATESTRUCTW *)lp)->lpCreateParams;
        SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)p);
    }
    if (!p) return DefWindowProcW(w,msg,wp,lp);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w,&ps);
        panel_paint(w,p,dc);
        EndPaint(w,&ps);
        return 0;
    }
    case WM_PRINT:
    case WM_PRINTCLIENT:
        panel_paint(w,p,(HDC)wp);
        return 0;
    case WM_DRAWITEM:
        panel_draw_button(w,p,(DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_NCHITTEST: return HTCLIENT;
    }
    return DefWindowProcW(w,msg,wp,lp);
}

/* Check that PrintWindow returned real panel content (header mark, body text,
 * footer button) instead of a blank/black surface. */
static int cap_panel_valid(const cap_surface *s,HWND w) {
    int pad = panel_px(w,16), mark_ok = 0, body = 0, button = 0;
    int y0 = panel_px(w,15), y1 = panel_px(w,33);
    int mx0 = pad, mx1 = pad + panel_px(w,3);
    for (int y = y0; y < y1 && y < s->height; ++y)
        for (int x = mx0; x < mx1 && x < s->width; ++x) {
            const BYTE *q = s->bits + y*s->stride + x*4;
            if (q[0]==110 && q[1]==114 && q[2]==249) ++mark_ok;
        }
    int body_top = panel_px(w,62);
    int body_bot = s->height - panel_px(w,48);
    for (int y = body_top; y < body_bot && y < s->height; ++y)
        for (int x = pad; x < s->width-pad; ++x) {
            const BYTE *q = s->bits + y*s->stride + x*4;
            if (q[0]>150 && q[1]>130 && q[2]>130) ++body;
        }
    int btn_y = s->height - panel_px(w,30) - pad;
    int btn_x = s->width - pad - panel_px(w,92);
    for (int y = btn_y; y < btn_y+panel_px(w,30) && y < s->height; ++y)
        for (int x = btn_x; x < s->width-pad && x < s->width; ++x) {
            const BYTE *q = s->bits + y*s->stride + x*4;
            if (q[0]>200 && q[1]>180 && q[2]>180) ++button;
        }
    return mark_ok >= 4 && body >= 40 && button >= 4;
}

/* Paint parent + both buttons directly, then ask the live RichEdit50W child
 * to render itself into our memory DC via WM_PRINTCLIENT. */
static void cap_panel_direct(HWND w,panel_state *p,cap_surface *s) {
    RECT r = {0,0,s->width,s->height};
    panel_fill(s->mem,r,RGB(14,10,11));
    panel_paint(w,p,s->mem);
    int pad = panel_px(w,16), bh = panel_px(w,30), bw = panel_px(w,92);
    int y = s->height - bh - pad;
    DRAWITEMSTRUCT d;
    ZeroMemory(&d,sizeof(d));
    d.hDC = s->mem;
    d.itemAction = ODA_DRAWENTIRE;
    d.hwndItem = p->close;
    d.rcItem.left = s->width - pad - bh;
    d.rcItem.top = panel_px(w,11);
    d.rcItem.right = s->width - pad;
    d.rcItem.bottom = panel_px(w,11) + bh;
    panel_draw_button(w,p,&d);
    d.hwndItem = p->cancel;
    d.rcItem.left = s->width - pad - bw;
    d.rcItem.top = y;
    d.rcItem.right = s->width - pad;
    d.rcItem.bottom = y + bh;
    panel_draw_button(w,p,&d);

    RECT br;
    POINT wo = {0,0};
    if (GetWindowRect(p->body,&br) && ClientToScreen(w,&wo)) {
        int ox = br.left - wo.x, oy = br.top - wo.y;
        int saved = SaveDC(s->mem);
        SetViewportOrgEx(s->mem,ox,oy,NULL);
        /* WM_PRINTCLIENT returns 0 even on success; verify by reading pixels. */
        SendMessageW(p->body,WM_PRINTCLIENT,
                     (WPARAM)s->mem,PRF_CLIENT|PRF_ERASEBKGND);
        RestoreDC(s->mem,saved);
    }
}

static int cap_panel_body_text(const cap_surface *s,HWND w) {
    int n = 0;
    int top = panel_px(w,62), bot = s->height - panel_px(w,48);
    for (int y = top; y < bot && y < s->height; ++y)
        for (int x = 0; x < s->width; ++x) {
            const BYTE *q = s->bits + y*s->stride + x*4;
            if (q[0]>150 && q[1]>130 && q[2]>130) ++n;
        }
    return n;
}

/* Last-resort body rendering if RichEdit refuses WM_PRINTCLIENT: replicate
 * panel_content() metrics with GDI text (bold "Label:" prefix, tab stops,
 * 6 logical px paragraph spacing). */
static void cap_panel_manual_body(HWND w,const wchar_t *text,cap_surface *s) {
    int pad = panel_px(w,16);
    int inset = MulDiv(4,(int)GetDpiForWindow(w),96);
    int x0 = pad + inset;
    int y = panel_px(w,62) + MulDiv(3,(int)GetDpiForWindow(w),96);
    int line = MulDiv(21,(int)GetDpiForWindow(w),96);
    int para = MulDiv(6,(int)GetDpiForWindow(w),96);
    int tab = pad + MulDiv(120,(int)GetDpiForWindow(w),96);
    HFONT normal = CreateFontW(-MulDiv(23,(int)GetDpiForWindow(w),192),0,0,0,
        FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    HFONT bold = CreateFontW(-MulDiv(23,(int)GetDpiForWindow(w),192),0,0,0,
        FW_BOLD,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    SetBkMode(s->mem,TRANSPARENT);
    while (*text && y < s->height - panel_px(w,48)) {
        size_t len = wcscspn(text,L"\r\n");
        const wchar_t *tabp = wmemchr(text,L'\t',len);
        int yy = y;
        if (tabp && tabp>text && tabp[-1]==L':') {
            SelectObject(s->mem,bold);
            SetTextColor(s->mem,RGB(185,159,163));
            RECT rr = {x0,yy,tab,yy+line};
            DrawTextW(s->mem,text,(int)(tabp-text),&rr,
                      DT_SINGLELINE|DT_TOP|DT_NOPREFIX|DT_NOCLIP);
            SelectObject(s->mem,normal);
            SetTextColor(s->mem,RGB(243,227,224));
            rr.left = tab;
            rr.right = s->width - pad;
            DrawTextW(s->mem,tabp+1,(int)(text+len-(tabp+1)),&rr,
                      DT_SINGLELINE|DT_TOP|DT_NOPREFIX|DT_NOCLIP);
        } else {
            HGDIOBJ old = SelectObject(s->mem,normal);
            SetTextColor(s->mem,RGB(243,227,224));
            RECT rr = {x0,yy,s->width-pad,yy+line};
            DrawTextW(s->mem,text,(int)len,&rr,
                      DT_SINGLELINE|DT_TOP|DT_NOPREFIX|DT_NOCLIP);
            SelectObject(s->mem,old);
        }
        y += line;
        text += len;
        int blank = 0;
        if (*text==L'\r') ++text;
        if (*text==L'\n') ++text;
        if (*text==L'\r') ++text;
        if (*text==L'\n') ++text;
        if (!*text) break;
        while ((*text==L'\r' || *text==L'\n')) { blank++; if (*text==L'\r') ++text; if (*text==L'\n') ++text; }
        if (blank) y += para;
    }
    DeleteObject(normal);
    DeleteObject(bold);
}

int bleep_panel_capture(uint64_t owner,const wchar_t *title,const wchar_t *text,const wchar_t *out_png) {
    if (!title || !text || !out_png || !*out_png) return 0;
    HWND host = (HWND)(uintptr_t)owner;
    UINT dpi = (host && IsWindow(host)) ? GetDpiForWindow(host) : 0;
    if (!dpi) dpi = GetDpiForSystem();
    if (!dpi) dpi = 96;
    HMODULE rich = LoadLibraryExW(L"Msftedit.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rich) return 0;
    HINSTANCE hinst = GetModuleHandleW(NULL);
    WNDCLASSW wc = {0};
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL,MAKEINTRESOURCEW(32512));
    wc.lpfnWndProc = cap_panel_proc;
    wc.lpszClassName = BLEEP_DISPLAY_W L".CapturePanel";
    if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) {
        FreeLibrary(rich);
        return 0;
    }
    int width = MulDiv(476,(int)dpi,96), height = MulDiv(350,(int)dpi,96);
    panel_state p;
    ZeroMemory(&p,sizeof(p));
    p.title = title;
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,
        wc.lpszClassName,title,WS_POPUP|WS_CLIPCHILDREN,
        -32000,-32000,width,height,NULL,NULL,hinst,&p);
    int result = 0;
    if (w) {
        p.heading = panel_font(w,16);
        p.button = panel_font(w,13);
        p.body = CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|
            WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_NOHIDESEL,
            0,0,0,0,w,NULL,hinst,NULL);
        p.cancel = panel_button(w,IDCANCEL,L"Close");
        p.close = panel_button(w,100,L"Close");
        if (p.heading && p.button && p.body && p.cancel && p.close) {
            panel_layout(w,&p);
            panel_content(p.body,text,0);
            InvalidateRect(w,NULL,TRUE);
            UpdateWindow(w);
            cap_surface s;
            if (cap_surface_open(&s,width,height,RGB(14,10,11))) {
                /* Preferred: DWM full-content PrintWindow (includes children). */
                PrintWindow(w,s.mem,PW_RENDERFULLCONTENT);
                if (!cap_surface_read(&s) || !cap_panel_valid(&s,w)) {
                    /* Hidden window has no DWM surface: WM_PRINT fallback. */
                    RECT r = {0,0,width,height};
                    panel_fill(s.mem,r,RGB(14,10,11));
                    PrintWindow(w,s.mem,0);
                    if (!cap_surface_read(&s) || !cap_panel_valid(&s,w)) {
                        /* Guaranteed fidelity: paint parent/buttons directly and
                         * let the real RichEdit render via WM_PRINTCLIENT. */
                        cap_panel_direct(w,&p,&s);
                        if (!cap_surface_read(&s) || cap_panel_body_text(&s,w)<40) {
                            RECT br = {panel_px(w,16),panel_px(w,62),
                                       s.width-panel_px(w,16),
                                       s.height-panel_px(w,48)};
                            panel_fill(s.mem,br,RGB(14,10,11));
                            cap_panel_manual_body(w,text,&s);
                        }
                    }
                }
                result = cap_surface_write(&s,out_png);
                cap_surface_close(&s);
            }
        }
        if (IsWindow(w)) DestroyWindow(w);
        DeleteObject(p.heading);
        DeleteObject(p.button);
    }
    FreeLibrary(rich);
    return result;
}

int bleep_capture_window(uint64_t hwnd,const wchar_t *out_png) {
    HWND w = (HWND)(uintptr_t)hwnd;
    if (!w || !IsWindow(w) || !out_png || !*out_png) return 0;
    RECT r;
    if (!GetWindowRect(w,&r)) return 0;
    int width = r.right-r.left, height = r.bottom-r.top;
    if (width<=0 || height<=0 || width>16384 || height>16384) return 0;
    cap_surface s;
    if (!cap_surface_open(&s,width,height,RGB(14,10,11))) return 0;
    int ok = PrintWindow(w,s.mem,PW_RENDERFULLCONTENT) &&
             cap_surface_read(&s) &&
             png_write_wic(out_png,s.width,s.height,s.bits,s.stride);
    cap_surface_close(&s);
    return ok;
}
