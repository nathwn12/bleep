#pragma once
#include <richedit.h>
#include <windowsx.h>
#include <limits.h>
#include <stdint.h>
#include <wchar.h>
#include <shlobj.h>
#include "../generated/identity.h"

typedef struct {
    HWND body, close, cancel, yes;
    HFONT heading, button;
    const wchar_t *title;
    int confirm, done, accepted;
} panel_state;

// Same unit contract as menus.h: 1 unit = 1 px at 96 DPI * DPI/96, matching
// Blood logical pt. Sizes below mirror the main UI (16 brand, 12 buttons,
// 11.5 body text) instead of real-world pt, which RichEdit would oversize.
static int panel_px(HWND w, int n) {
    return MulDiv(n, GetDpiForWindow(w), 96);
}

static void panel_fill(HDC dc, RECT r, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

static HFONT panel_font(HWND w, int size) {
    return CreateFontW(-panel_px(w,size),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}

static void panel_layout(HWND w, panel_state *p) {
    RECT r;
    GetClientRect(w,&r);
    int pad = panel_px(w,16), h = panel_px(w,30), b = panel_px(w,92);
    int y = r.bottom - h - pad;
    MoveWindow(p->close,r.right-pad-h,panel_px(w,11),h,h,TRUE);
    MoveWindow(p->body,pad,panel_px(w,62),max(1,r.right-2*pad),
               max(1,y-panel_px(w,78)),TRUE);
    MoveWindow(p->cancel,r.right-pad-b-(p->confirm ? b+pad/2 : 0),y,b,h,TRUE);
    if (p->yes) MoveWindow(p->yes,r.right-pad-b,y,b,h,TRUE);
    InvalidateRect(w,NULL,TRUE);
}

static void panel_content(HWND body, const wchar_t *text, int confirm) {
    // RichEdit metrics are twips (1/1440 inch): scale by DPI like every
    // other surface so logical sizes hold above 96 DPI (identity at 96).
    UINT dpi = GetDpiForWindow(body);
    if (!dpi) dpi = 96;
    CHARFORMAT2W cf = {0};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD;
    cf.yHeight = MulDiv(173,(int)dpi,96); // 11.5 logical px: twips = logical * 15 (1440/96)
    cf.crTextColor = RGB(243,227,224);
    lstrcpyW(cf.szFaceName,L"Segoe UI");
    SendMessageW(body,WM_SETREDRAW,FALSE,0);
    SendMessageW(body,EM_SETBKGNDCOLOR,0,RGB(14,10,11));
    {   // Left inset so the first glyph never clips at the control edge.
        int inset = MulDiv(4,(int)dpi,96) * 15; // 4 logical px, in twips
        SendMessageW(body,EM_SETMARGINS,EC_LEFTMARGIN,
                     (LPARAM)MAKELPARAM(inset,0));
    }
    SendMessageW(body,EM_EXLIMITTEXT,0,INT_MAX);
    SendMessageW(body,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&cf);
    SendMessageW(body,EM_REPLACESEL,FALSE,(LPARAM)text);

    // Base tab column is 120 logical px (1800 twips), preserving the About
    // panel geometry shared with capture.c. Widen only when a bold "Label:"
    // prefix such as "Registered command:" (~125 logical px) would otherwise
    // overflow into RichEdit's next default tab stop.
    int tab_twips = MulDiv(1800,(int)dpi,96);
    {
        HDC dc = CreateCompatibleDC(NULL);
        if (dc) {
            HFONT font = CreateFontW(-MulDiv(173,(int)dpi,1440),0,0,0,FW_SEMIBOLD,0,0,0,
                DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
                DEFAULT_PITCH,L"Segoe UI");
            HGDIOBJ old = font ? SelectObject(dc,font) : NULL;
            if (font) {
                const wchar_t *line = text;
                while (*line) {
                    size_t len = wcscspn(line,L"\r\n");
                    const wchar_t *tab = wmemchr(line,L'\t',len);
                    if (tab && tab>line && tab[-1]==L':') {
                        SIZE sz = {0};
                        if (GetTextExtentPoint32W(dc,line,(int)(tab-line),&sz)) {
                            int need = (sz.cx + MulDiv(10,(int)dpi,96)) * 15;
                            if (need>tab_twips && need<=MulDiv(420,(int)dpi,96)*15)
                                tab_twips = need;
                        }
                    }
                    line += len;
                    while (*line==L'\r' || *line==L'\n') ++line;
                }
                SelectObject(dc,old);
                DeleteObject(font);
            }
            DeleteDC(dc);
        }
    }
    PARAFORMAT2 pf = {0};
    pf.cbSize = sizeof(pf);
    pf.dwMask = PFM_SPACEAFTER | PFM_TABSTOPS;
    pf.dySpaceAfter = MulDiv(90,(int)dpi,96); // 6 logical px
    pf.cTabCount = 1;
    pf.rgxTabs[0] = tab_twips;
    SendMessageW(body,EM_SETSEL,0,-1);
    SendMessageW(body,EM_SETPARAFORMAT,0,(LPARAM)&pf);
    cf.dwMask = CFM_COLOR | CFM_BOLD;
    cf.crTextColor = RGB(185,159,163);
    cf.dwEffects = CFE_BOLD;
    // Rich Edit counts each paragraph break as a single character.
    LONG pos = 0;
    while (*text) {
        size_t len = wcscspn(text,L"\r\n");
        if (len >= (size_t)(LONG_MAX-pos)) break;
        const wchar_t *tab = wmemchr(text,L'\t',len);
        if (tab && tab > text && tab[-1] == L':') {
            SendMessageW(body,EM_SETSEL,pos,pos+(tab-text));
            SendMessageW(body,EM_SETCHARFORMAT,SCF_SELECTION,(LPARAM)&cf);
        }
        pos += (LONG)len + 1;
        text += len;
        if (*text == L'\r') ++text;
        if (*text == L'\n') ++text;
    }
    SendMessageW(body,EM_SETSEL,0,0);
    SendMessageW(body,EM_SETREADONLY,TRUE,0);
    SendMessageW(body,WM_VSCROLL,SB_TOP,0);
    SendMessageW(body,WM_SETREDRAW,TRUE,0);
}

static void panel_paint(HWND w,const panel_state *p,HDC dc) {
    RECT r;
    GetClientRect(w,&r);
    panel_fill(dc,r,RGB(70,52,59));
    InflateRect(&r,-1,-1);
    panel_fill(dc,r,RGB(14,10,11));
    r.bottom = panel_px(w,48);
    panel_fill(dc,r,RGB(37,24,31));
    int pad = panel_px(w,16);
    RECT mark = {pad,panel_px(w,15),pad+panel_px(w,3),panel_px(w,33)};
    panel_fill(dc,mark,RGB(249,114,110));
    r.left = pad+panel_px(w,11);
    r.right -= panel_px(w,52);
    HGDIOBJ old = SelectObject(dc,p->heading);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,RGB(243,227,224));
    DrawTextW(dc,p->title,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);
}

static void panel_draw_button(HWND w,const panel_state *p,const DRAWITEMSTRUCT *d) {
    RECT r = d->rcItem;
    BOOL yes = d->hwndItem==p->yes, close = d->hwndItem==p->close;
    BOOL down = !!(d->itemState & ODS_SELECTED);
    panel_fill(d->hDC,r,(d->itemState & ODS_FOCUS) ? RGB(249,114,110) :
               close ? RGB(37,24,31) : RGB(105,58,67));
    InflateRect(&r,-panel_px(w,2),-panel_px(w,2));
    // Match flat_btn pressed semantics (ui.blood): primary Yes and the
    // caption-style Close keep their fill when pressed; secondary Cancel
    // switches from PANEL to LINE2.
    COLORREF fill = yes ? RGB(181,32,63) :
                    close ? (down ? RGB(181,32,63) : RGB(37,24,31)) :
                    down ? RGB(105,58,67) : RGB(46,34,38);
    panel_fill(d->hDC,r,fill);
    HGDIOBJ old = SelectObject(d->hDC,close ? p->heading : p->button);
    SetBkMode(d->hDC,TRANSPARENT);
    SetTextColor(d->hDC,RGB(243,227,224));
    DrawTextW(d->hDC,close ? L"\x00D7" : yes ? (p->confirm==2 ? L"Save" : L"Yes") : p->confirm ? L"Cancel" : L"Close",
              -1,&r,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    SelectObject(d->hDC,old);
}

static LRESULT CALLBACK panel_proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    panel_state *p = (panel_state *)GetWindowLongPtrW(w,GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        p = (panel_state *)((CREATESTRUCTW *)lp)->lpCreateParams;
        SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)p);
    }
    if (!p) return DefWindowProcW(w,msg,wp,lp);
    switch (msg) {
    case WM_CLOSE:
        PostMessageW(w,WM_NULL,0,0);
        p->done = 1;
        return 0;
    case WM_DESTROY:
        p->done = 1;
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp)==BN_CLICKED && lp &&
            ((HWND)lp==p->close || (HWND)lp==p->cancel || (HWND)lp==p->yes)) {
            PostMessageW(w,WM_NULL,0,0);
            p->accepted = p->confirm && (HWND)lp==p->yes;
            p->done = 1;
        }
        return 0;
    case WM_NCHITTEST: {
        POINT pt = {GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(w,&pt);
        if (pt.y < panel_px(w,48) && ChildWindowFromPoint(w,pt)==w) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        DeleteObject(p->heading);
        DeleteObject(p->button);
        p->heading = panel_font(w,16);
        p->button = panel_font(w,13);
        SetWindowPos(w,NULL,r->left,r->top,r->right-r->left,r->bottom-r->top,
                     SWP_NOZORDER|SWP_NOACTIVATE);
        if (p->body) panel_layout(w,p);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w,&ps);
        panel_paint(w,p,dc);
        EndPaint(w,&ps);
        return 0;
    }
    case WM_DRAWITEM:
        panel_draw_button(w,p,(DRAWITEMSTRUCT *)lp);
        return TRUE;
    }
    return DefWindowProcW(w,msg,wp,lp);
}

static HWND panel_button(HWND w,int id,const wchar_t *label) {
    return CreateWindowExW(0,L"BUTTON",label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
        0,0,0,0,w,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
}

/* Define BLEEP_PANELS_DRAW_ONLY to include only the shared state/layout/
 * drawing helpers (used by capture.c) without redefining panel_run and the
 * exported bleep_panel / bleep_confirm / bleep_save_path symbols. */
#ifndef BLEEP_PANELS_DRAW_ONLY
static int panel_run(HWND owner,const wchar_t *title,const wchar_t *text,int confirm,wchar_t *dest,uint32_t capacity) {
    if (owner && !(owner=GetAncestor(owner,GA_ROOT))) return dest ? -1 : 0;
    WNDCLASSW wc = {0};
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL,MAKEINTRESOURCEW(32512));
    wc.lpfnWndProc = panel_proc;
    wc.lpszClassName = BLEEP_DISPLAY_W L".DetailPanel";
    if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return dest ? -1 : 0;
    MONITORINFO mi = {0};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi)) return dest ? -1 : 0;
    RECT a = mi.rcWork, r = a;
    if (owner && !IsIconic(owner)) GetWindowRect(owner,&r);
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    BOOL about = !confirm && title && !wcscmp(title,L"About " BLEEP_DISPLAY_W);
    int width = min(a.right-a.left,MulDiv(about ? 476 : confirm==1 ? 480 : 732,dpi,96));
    int height = min(a.bottom-a.top,MulDiv(about ? 350 : confirm ? 260 : 522,dpi,96));
    int x = max(a.left,min(a.right-width,(r.left+r.right-width)/2));
    int y = max(a.top,min(a.bottom-height,(r.top+r.bottom-height)/2));
    HMODULE rich = LoadLibraryExW(L"Msftedit.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rich) return dest ? -1 : 0;
    panel_state p = {0};
    p.title = title ? title : BLEEP_DISPLAY_W;
    p.confirm = confirm;
    HWND w = CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,p.title,
        WS_POPUP|WS_CLIPCHILDREN,x,y,width,height,owner,NULL,wc.hInstance,&p);
    int result = 0;
    if (w) {
        p.heading = panel_font(w,16);
        p.button = panel_font(w,13);
        p.body = CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|
            WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_NOHIDESEL,0,0,0,0,w,NULL,wc.hInstance,NULL);
        p.cancel = panel_button(w,IDCANCEL,confirm ? L"Cancel" : L"Close");
        if (confirm) p.yes = panel_button(w,IDYES,dest ? L"Save" : L"Yes");
        p.close = panel_button(w,100,L"Close");
        if (p.body && p.cancel && p.close && (!confirm || p.yes)) {
            panel_layout(w,&p);
            if (dest) SendMessageW(p.body,EM_SETTEXTMODE,TM_PLAINTEXT,0);
            panel_content(p.body,text ? text : L"",confirm);
            if (dest) {
                SendMessageW(p.body,EM_SETREADONLY,FALSE,0);
                SendMessageW(p.body,EM_EXLIMITTEXT,0,capacity-1);
                const wchar_t *slash = wcsrchr(dest,L'\\');
                SendMessageW(p.body,EM_SETSEL,slash ? slash+1-dest : 0,-1);
            }
            HWND focus = GetFocus();
            BOOL disable = owner && IsWindowEnabled(owner);
            if (disable) EnableWindow(owner,FALSE);
            ShowWindow(w,SW_SHOW);
            // Enter confirms Yes/No dialogs (Escape still cancels); keep
            // About/info and the Save-path editor focused on the body.
            SetFocus(confirm==1 && p.yes ? p.yes : p.body);
            MSG m;
            result = 1;
            while (!p.done) {
                int status = GetMessageW(&m,NULL,0,0);
                if (status <= 0) {
                    if (!status) PostQuitMessage((int)m.wParam);
                    result = 0;
                    break;
                }
                if (p.done) {
                    TranslateMessage(&m);
                    DispatchMessageW(&m);
                    break;
                }
                if (m.message==WM_KEYDOWN && (m.hwnd==w || IsChild(w,m.hwnd))) {
                    if (m.wParam==VK_ESCAPE) break;
                    if (m.wParam==VK_TAB) {
                        SetFocus(GetNextDlgTabItem(w,m.hwnd,GetKeyState(VK_SHIFT)<0));
                        continue;
                    }
                    if (m.wParam==VK_RETURN) {
                        if (((dest && m.hwnd==p.body) || (p.yes && m.hwnd==p.yes)) && !(m.lParam & (1L<<30))) p.accepted=1;
                        break;
                    }
                    if (m.wParam=='A' && GetKeyState(VK_CONTROL)<0) {
                        SetFocus(p.body);
                        SendMessageW(p.body,EM_SETSEL,0,-1);
                        continue;
                    }
                }
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            if (!IsWindow(w)) result = 0;
            if (confirm && result) {
                if (!p.accepted) result = 2;
                else if (dest) {
                    int len = GetWindowTextLengthW(p.body);
                    if ((uint32_t)len>=capacity || GetWindowTextW(p.body,dest,(int)capacity)!=len)
                        result=0;
                }
            }
            if (disable && IsWindow(owner)) {
                EnableWindow(owner,TRUE);
                if (GetActiveWindow()==w) {
                    SetActiveWindow(owner);
                    if (focus==owner || IsChild(owner,focus)) SetFocus(focus);
                }
            }
        }
        if (IsWindow(w)) DestroyWindow(w);
        DeleteObject(p.heading);
        DeleteObject(p.button);
    }
    FreeLibrary(rich);
    if (confirm && !result) return -1;
    return result==1;
}

int bleep_panel(HWND owner,const wchar_t *title,const wchar_t *text) {
    return panel_run(owner,title,text,0,NULL,0);
}

int bleep_confirm(HWND owner,const wchar_t *title,const wchar_t *text) {
    return panel_run(owner,title,text,1,NULL,0)==1;
}

static int panel_destination(wchar_t *s) {
    if (!((s[0]>=L'A' && s[0]<=L'Z') || (s[0]>=L'a' && s[0]<=L'z')) ||
        s[1]!=L':' || s[2]!=L'\\' || wcspbrk(s+3,L"/:*?\"<>|")) return -1;
    wchar_t root[] = L"C:\\";
    root[0] = s[0];
    UINT type = GetDriveTypeW(root);
    if (type!=DRIVE_FIXED && type!=DRIVE_REMOVABLE && type!=DRIVE_RAMDISK) return -1;
    wchar_t *name = s+3;
    for (wchar_t *c=name; ; ++c) {
        if (*c && *c<32) return -1;
        if (*c && *c!=L'\\') continue;
        if (c==name || c-name>255 || c[-1]==L' ' || c[-1]==L'.') return -1;
        size_t n = wcscspn(name,L".\\");
        while (n && name[n-1]==L' ') --n;
        if ((n==3 && (!_wcsnicmp(name,L"CON",3) || !_wcsnicmp(name,L"PRN",3) ||
                      !_wcsnicmp(name,L"AUX",3) || !_wcsnicmp(name,L"NUL",3))) ||
            (n==4 && (!_wcsnicmp(name,L"COM",3) || !_wcsnicmp(name,L"LPT",3)) &&
             wcschr(L"0123456789\x00B9\x00B2\x00B3",name[3]))) return -1;
        if (!*c) break;
        *c=0;
        DWORD attr = GetFileAttributesW(s);
        *c=L'\\';
        if (attr==INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return -1;
        name=c+1;
    }
    size_t len = wcslen(name);
    if (len<=5 || _wcsicmp(name+len-5,L".json")) return -1;
    DWORD attr = GetFileAttributesW(s);
    if (attr==INVALID_FILE_ATTRIBUTES) return GetLastError()==ERROR_FILE_NOT_FOUND ? 0 : -1;
    return (attr & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_REPARSE_POINT)) ? -1 : 1;
}

int bleep_save_path(uint64_t hwnd,wchar_t *path,uint32_t capacity) {
    HWND owner = (HWND)(uintptr_t)hwnd;
    if (!path || !capacity || capacity>INT_MAX || !wmemchr(path,0,capacity)) return -1;
    wchar_t docs[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL,CSIDL_PERSONAL,NULL,SHGFP_TYPE_CURRENT,docs))) return -1;
    const wchar_t *name = wcsrchr(path,L'\\');
    name = name ? name+1 : path;
    if (!docs[0]) return -1;
    if (!*name) name=BLEEP_DISPLAY_W L".json";
    if (wcslen(docs)+wcslen(name)+2>capacity) return -1;
    wchar_t *dest = HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,capacity*sizeof(wchar_t));
    if (!dest) return -1;
    lstrcpyW(dest,docs);
    if (dest[wcslen(dest)-1]!=L'\\') lstrcatW(dest,L"\\");
    lstrcatW(dest,name);
    const wchar_t *title = L"Export JSON  /  Full local file path";
    int result;
    for (;;) {
        result = panel_run(owner,title,dest,2,dest,capacity);
        if (result!=1) break;
        int status = panel_destination(dest);
        if (status<0) {
            title=L"Enter a local .json path in an existing folder";
            continue;
        }
        if (status) {
            result=panel_run(owner,L"Replace existing file?",dest,1,NULL,0);
            if (result!=1) break;
        }
        lstrcpyW(path,dest);
        break;
    }
    HeapFree(GetProcessHeap(),0,dest);
    return result;
}
#endif /* BLEEP_PANELS_DRAW_ONLY */