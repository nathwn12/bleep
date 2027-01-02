#include "../generated/identity.h"

// Included by caption.c after the context-click bridge's state.
// One scale for every Bleep surface: 1 unit = 1 px at 96 DPI, multiplied by
// DPI/96. That is exactly Blood's logical pt (shell scale = DPI/96, its text
// renderer uses 1:1 logical pixels, never DPI/72), so native popups match
// the main UI: 11.5-12 text, 30-high rows and buttons.
static int scaled(HWND w, int n) { return MulDiv(n, GetDpiForWindow(w), 96); }

static const wchar_t *const menu_text[] = {
    L"", L"Refresh", L"Export inventory\u2026", L"Exit",
    L"Uninstall", L"Force removal", L"Deselect",
    L"Sort by name", L"", /* id 8 retired: publisher sort removed */ L"Sort by size", L"Sort by install date",
    L"Clear search", L"About " BLEEP_DISPLAY_W, L"How to uninstall",
    L"Desktop apps", L"1 GB or larger", L"", L"Clear all filters",
    L"Installation folder", L"Find program", L"Registry entry", L"Auto-fit columns",
    L"", L"Microsoft Store apps", L"Program properties", L"Hide Microsoft apps", L"Show hidden entries", L"Batch select", L"Restore point"
};

static const int menu_rows[][20] = {
    {2,0,3,-1},
    {4,5,0,24,18,20,0,6,-1},
    {14,23,27,0,25,28,26,15,17,0,7,9,10,0,19,11,0,21,1,-1},
    {13,12,-1},
    {4,5,0,24,18,20,0,1,2,0,6,-1}
};

static BOOL menu_enabled(int id, int state) {
    switch (id) {
    case 0: return FALSE;
    case 4: case 5: case 6: case 24: case 27: return state & 1;
    case 18: return (state & 17) == 17;
    case 20: return (state & 9) == 1;
    case 11: return state & 256;
    case 17: return state & (2 | 4 | 256 | 512);
    default: return TRUE;
    }
}

static BOOL menu_checked(int id, int state) {
    switch (id) {
    case 14: return !(state & 8);
    case 23: return state & 8;
    case 26: return state & 512;
    case 25: return state & 2;
    case 27: return state & 1024;
    case 28: return state & 2048;
    case 15: return state & 4;
    default: return (id == 7 && ((state >> 5) & 3) == 0) ||
                   (id == 9 && ((state >> 5) & 3) == 2) ||
                   (id == 10 && ((state >> 5) & 3) == 3);
    }
}

static const wchar_t *menu_hint(int id, int state) {
    switch (id) {
    case 1: return L"F5";
    case 3: return L"Alt+F4";
    case 5: return L"Shift+Del";
    case 6: return state & 256 ? NULL : L"Esc";
    case 11: return state & 256 ? L"Esc" : NULL;
    case 19: return L"Ctrl+F";
    case 18: return L"Ctrl+E";
    case 20: return L"Ctrl+R";
    default: return NULL;
    }
}

typedef struct {
    int state, count, hot, pressed, width, height;
    int ids[20], y[21];
    HFONT font;
    BOOL cancel;
} BleepPopup;

static int menu_step(const BleepPopup *m, int start, int step) {
    int i = start < 0 ? (step > 0 ? -1 : 0) : start;
    for (int n = 0; n < m->count; ++n) {
        i = (i + step + m->count) % m->count;
        if (menu_enabled(m->ids[i], m->state)) return i;
    }
    return -1;
}

static int menu_hit(const BleepPopup *m, POINT p) {
    if (p.x < 0 || p.x >= m->width) return -1;
    for (int i = 0; i < m->count; ++i)
        if (p.y >= m->y[i] && p.y < m->y[i+1] && menu_enabled(m->ids[i],m->state))
            return i;
    return -1;
}

static void menu_fill(HDC dc, RECT r, COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}

static void menu_paint(HWND w, const BleepPopup *m) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w,&ps);
    RECT frame = {0,0,m->width,m->height};
    menu_fill(dc,frame,RGB(105,58,67));
    InflateRect(&frame,-1,-1);
    menu_fill(dc,frame,RGB(37,24,31));
    HGDIOBJ old = SelectObject(dc,m->font);
    SetBkMode(dc,TRANSPARENT);
    const COLORREF accent = RGB(249,114,110), muted = RGB(185,159,163);
    const int inset = scaled(w,4), pad = scaled(w,12);
    UINT flags = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX;
    for (int i = 0; i < m->count; ++i) {
        int id = m->ids[i], mid = (m->y[i]+m->y[i+1])/2;
        RECT r = {inset,m->y[i],m->width-inset,m->y[i+1]};
        if (!id) {
            menu_fill(dc,(RECT){pad,mid,m->width-pad,mid+1},RGB(70,52,59));
            continue;
        }
        if (i == m->hot) {
            menu_fill(dc,r,RGB(70,52,59));
            menu_fill(dc,(RECT){inset,r.top+inset,inset+scaled(w,2),r.bottom-inset},accent);
        }
        if (menu_checked(id,m->state)) {
            SetTextColor(dc,accent);
            r.left = pad;
            DrawTextW(dc,L"\u2713",1,&r,flags);
        }
        r.left = scaled(w,32);
        r.right = m->width-pad;
        SetTextColor(dc,menu_enabled(id,m->state) ? RGB(243,227,224) : muted);
        DrawTextW(dc,menu_text[id],-1,&r,flags | DT_END_ELLIPSIS);
        const wchar_t *hint = menu_hint(id,m->state);
        if (id >= 7 && id <= 10 && menu_checked(id,m->state)) {
            hint = m->state & 128 ? L"\u2193" : L"\u2191";
            SetTextColor(dc,accent);
        } else SetTextColor(dc,muted);
        if (hint) DrawTextW(dc,hint,-1,&r,flags | DT_RIGHT);
    }
    SelectObject(dc,old);
    EndPaint(w,&ps);
}

static LRESULT CALLBACK menu_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    BleepPopup *m = (BleepPopup *)GetWindowLongPtrW(w,GWLP_USERDATA);
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(w,GWLP_USERDATA,(LONG_PTR)((CREATESTRUCTW *)lp)->lpCreateParams);
    if (m) switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: menu_paint(w,m); return 0;
    case WM_CANCELMODE: case WM_CLOSE: case WM_CAPTURECHANGED: case WM_DPICHANGED:
        m->cancel = TRUE;
        return 0;
    case WM_NCDESTROY:
        m->cancel = TRUE;
        SetWindowLongPtrW(w,GWLP_USERDATA,0);
        break;
    }
    return DefWindowProcW(w,msg,wp,lp);
}

static const int offsets[] = {0,46,106,160,214};

static int menu_at(HWND owner, POINT screen) {
    RECT client;
    if (!ScreenToClient(owner,&screen) || !GetClientRect(owner,&client) ||
        screen.y < scaled(owner,36) || screen.y >= scaled(owner,72)) return 0;
    int pad = client.right < scaled(owner,720) ? 6 : 10;
    for (int i = 0; i < 4; ++i)
        if (screen.x >= scaled(owner,pad+offsets[i]) &&
            screen.x < scaled(owner,pad+offsets[i+1])) return i+1;
    return 0;
}

static int menu_loop(HWND w, HWND owner, BleepPopup *m, RECT initial, int index, BOOL hover) {
    POINT last;
    GetCursorPos(&last);
    SetCapture(w);
    if (!SetTimer(w,1,60,NULL)) return 0;
    MSG msg;
    while (!m->cancel && GetCapture() == w && IsWindow(owner)) {
        int status = GetMessageW(&msg,NULL,0,0);
        if (!status) PostQuitMessage((int)msg.wParam);
        if (status <= 0) break;
        UINT key = (UINT)msg.wParam, event = msg.message;
        if (event == WM_TIMER && msg.hwnd == w) {
            RECT now;
            if (!GetWindowRect(owner,&now) || !EqualRect(&initial,&now) ||
                IsIconic(owner) || !IsWindowVisible(owner)) break;
            continue;
        }
        int hot = m->hot;
        if (event >= WM_MOUSEFIRST && event <= WM_MOUSELAST) {
            if (m->cancel || GetCapture() != w) break;
            POINT p = msg.pt;
            ScreenToClient(w,&p);
            int hit = menu_hit(m,p);
            if (event == WM_MOUSEMOVE) {
                if (last.x == msg.pt.x && last.y == msg.pt.y) continue;
                last = msg.pt;
                if (index != 5 && m->pressed == -2) {
                    int next = menu_at(owner,msg.pt);
                    if (next && next != index) return -next;
                    if (hover && !next && (p.x < 0 || p.x >= m->width || p.y < 0 || p.y >= m->height))
                        break;
                }
                hot = hit;
            } else if (event == WM_MOUSEWHEEL || event == WM_MOUSEHWHEEL) {
                hot = menu_step(m,hot,GET_WHEEL_DELTA_WPARAM(msg.wParam) > 0 ? -1 : 1);
            } else if (event == WM_LBUTTONUP || event == WM_RBUTTONUP ||
                       event == WM_MBUTTONUP || event == WM_XBUTTONUP) {
                if (m->pressed == -2) continue; // opening gesture
                if (msg.wParam & (MK_LBUTTON|MK_RBUTTON|MK_MBUTTON|MK_XBUTTON1|MK_XBUTTON2)) {
                    m->pressed = -1;
                    continue;
                }
                if (event == WM_LBUTTONUP && hit < 0 && p.x >= 0 && p.x < m->width &&
                    p.y >= 0 && p.y < m->height && m->pressed == -1) {
                    m->pressed = -2;
                    continue;
                }
                return event == WM_LBUTTONUP && hit >= 0 && hit == m->pressed ? m->ids[hit] : 0;
            } else {
                if (hover && event == WM_LBUTTONDOWN && menu_at(owner,msg.pt) == index) {
                    hover = FALSE;
                    continue;
                }
                // Keep capture through the matching up, even on an outside press.
                m->pressed = event == WM_LBUTTONDOWN && m->pressed == -2 ? hit : -1;
                hot = m->pressed;
            }
        } else if (event >= WM_KEYFIRST && event <= WM_KEYLAST) {
            if (m->pressed != -2 || (event != WM_KEYDOWN && event != WM_SYSKEYDOWN &&
                                     event != WM_SYSKEYUP)) continue;
            if (m->cancel || GetCapture() != w) break;
            if (event == WM_SYSKEYUP) {
                if (key == VK_MENU) break; // Alt tapped alone: dismiss like a real menu
                continue;
            }
            // Esc mirrors UiMsg.MenuClose, as the Deselect/Clear search hints say.
            if (key == VK_ESCAPE) return (m->state & 256) ? 11 : (m->state & 1) ? 6 : 0;
            if (key == VK_F10) break;
            // Alt+F4 arrives as SYSKEYDOWN VK_MENU then SYSKEYDOWN VK_F4; ignore
            // the other Alt chords so the advertised exit shortcut can fire.
            if (event == WM_SYSKEYDOWN) {
                if (key == VK_F4) return 3;
                continue;
            }
            if (key == VK_F5) return 1;
            if (key == 'F' && GetKeyState(VK_CONTROL) < 0) return 19;
            if (key == VK_DELETE && GetKeyState(VK_SHIFT) < 0 && (m->state & 1)) return 5;
            if (key == VK_UP || key == VK_DOWN || key == VK_TAB)
                hot = menu_step(m,hot,key == VK_UP || (key == VK_TAB && GetKeyState(VK_SHIFT)<0) ? -1 : 1);
            else if (key == VK_HOME || key == VK_END)
                hot = menu_step(m,-1,key == VK_HOME ? 1 : -1);
            else if (key == VK_RETURN || key == VK_SPACE) {
                if (msg.lParam & (1L << 30)) continue;
                if (hot >= 0) return m->ids[hot];
                hot = menu_step(m,-1,1);
            } else if (key >= 'A' && key <= 'Z') {
                int i = hot;
                for (int n = 0; n < m->count; ++n) {
                    i = menu_step(m,i,1);
                    if (i < 0) break;
                    if (menu_text[m->ids[i]][0] == key) { hot = i; break; }
                }
            }
        } else {
            DispatchMessageW(&msg);
            continue;
        }
        if (hot != m->hot) {
            m->hot = hot;
            InvalidateRect(w,NULL,FALSE);
        }
    }
    return 0;
}

static int show_menu(uint64_t hwnd, int index, int state, BOOL hover) {
    static const wchar_t name[] = BLEEP_DISPLAY_W L".CommandPopup";
    HWND owner = (HWND)(uintptr_t)hwnd;
    RECT initial, client;
    POINT origin = {0,0};
    if (index < 1 || index > 5 || !GetWindowRect(owner,&initial) ||
        !GetClientRect(owner,&client) || !ClientToScreen(owner,&origin)) return 0;
    BOOL context = index == 5;
    int pad = client.right < scaled(owner,720) ? 6 : 10;
    POINT pt = {origin.x + scaled(owner,context ? 108 : pad + offsets[index-1]),
                origin.y + scaled(owner,context ? 120 : 72)};
    if (context) {
        if ((context_point.x || context_point.y) && PtInRect(&initial,context_point) &&
            context_origin.x == origin.x && context_origin.y == origin.y) pt = context_point;
        context_point = (POINT){0,0};
    }
    HMONITOR monitor = MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {0};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor,&info)) return 0;
    RECT work = info.rcWork;
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = menu_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hCursor = LoadCursorW(NULL,MAKEINTRESOURCEW(32512));
    cls.lpszClassName = name;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;
    BleepPopup m = {0};
    m.state = state;
    m.pressed = -2;
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,name,L"",WS_POPUP,
        pt.x,pt.y,1,1,owner,NULL,cls.hInstance,&m);
    if (!w) return 0;
    int rows = 0, separators = 0;
    for (const int *p = menu_rows[index-1]; *p >= 0; ++p) {
        if ((*p == 20 || *p == 26) && (state & 8)) continue;
        m.ids[m.count++] = *p;
        if (*p) ++rows; else ++separators;
    }
    int margin = scaled(w,4), gap = scaled(w,7);
    int available = work.bottom-work.top-2*margin-separators*gap;
    int row = min(scaled(w,30),available/rows);
    m.width = min(scaled(w,index == 1 || index == 4 ? 200 : 224),work.right-work.left);
    m.y[0] = margin;
    for (int i = 0; i < m.count; ++i) m.y[i+1] = m.y[i]+(m.ids[i] ? row : gap);
    m.height = m.y[m.count]+margin;
    m.hot = menu_step(&m,-1,1);
    m.font = CreateFontW(-min(scaled(w,12),row-8),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    if (context && pt.y+m.height > work.bottom && pt.y-m.height >= work.top) pt.y -= m.height;
    int x = max(work.left,min(pt.x,work.right-m.width));
    int y = max(work.top,min(pt.y,work.bottom-m.height));
    int cmd = 0;
    if (SetWindowPos(w,HWND_TOP,x,y,m.width,m.height,SWP_NOACTIVATE|SWP_SHOWWINDOW)) {
        UpdateWindow(w);
        cmd = menu_loop(w,owner,&m,initial,index,hover);
    }
    if (GetCapture() == w) ReleaseCapture();
    if (IsWindow(w)) DestroyWindow(w);
    DeleteObject(m.font);
    return cmd;
}

// Negative input means hover; negative results switch menus after releasing capture.
int bleep_menu(uint64_t hwnd, int index, int state) {
    HWND owner = (HWND)(uintptr_t)hwnd;
    BOOL hover = index < 0;
    POINT cursor;
    if (hover) {
        if (index < -4 || GetForegroundWindow() != owner || GetCapture() ||
            !GetCursorPos(&cursor) || menu_at(owner,cursor) != -index) return 0;
        index = -index;
    }
    int cmd;
    while ((cmd = show_menu(hwnd,index,state,hover)) < 0) index = -cmd;
    if (index != 5 && IsWindow(owner) && GetCursorPos(&cursor) && !menu_at(owner,cursor) && ScreenToClient(owner,&cursor))
        PostMessageW(owner,WM_MOUSEMOVE,0,MAKELPARAM(cursor.x,cursor.y));
    return cmd;
}
