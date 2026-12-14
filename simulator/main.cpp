// Desktop-only host. No NBT runtime, vehicle connections or collector threads.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include "replay.hpp"

extern "C" const char simulator_licenses[];

namespace {
using namespace simulator;
constexpr int W = View::Width, Header = 64, Footer = Header + View::Height, H = Footer + 96;
constexpr COLORREF Ink = RGB(13,18,25), White = RGB(240,245,250), Dim = RGB(168,183,199);
constexpr COLORREF Gold = RGB(249,201,105), Ice = RGB(117,219,254), Red = RGB(255,143,126);
constexpr COLORREF Mint = RGB(102,227,195), Rule = RGB(44,57,74);
constexpr int TabLeft = 180, TabWidth = 174, FullButton = 1166;
constexpr int SwitchX = 953, SwitchWidth = 147, Rows[] = {Footer+26, Footer+70};
enum { ShowCockpit = 0x100, ShowFocus, FullFeed, CarFeed };
const wchar_t* titles[] = {L"Drive View", L"Sprint Timer", L"Warm-up View", L"Shift View"};
struct Button { int x, width; unsigned key; const wchar_t* shortcut; const wchar_t* label; };
const Button controls[] = {
    { 157, 37, VK_LEFT,   L"\u2190", L"Prev"},
    { 270, 37, VK_RIGHT,  L"\u2192", L"Next"},
    { 388, 61, VK_RETURN, L"Enter", L"Press"},
    { 534, 99, VK_BACK,   L"Backspace", L"Back"},
    { 718, 34, 'O',       L"O", L"Options"}
};
const Button playback[] = {
    { 157, 66, VK_SPACE,  L"Space", L"Pause"},
    { 388, 34, 'R',       L"R", L"New sprint"},
    { 603, 34, 'L',       L"L", L"Drop signal"}
};

// View::draw retains its output when unchanged, including on a paused tab.
uint32_t frames[4][W * View::Height];

void command(Replay& sim, unsigned key) {
    if (key >= '1' && key <= '4') sim.select(key - '1');
    switch (key) {
    case VK_LEFT: case VK_UP: sim.input(Input::Up); break;
    case VK_RIGHT: case VK_DOWN: sim.input(Input::Down); break;
    case VK_RETURN: sim.input(Input::Select); break;
    case VK_ESCAPE: case VK_BACK: sim.input(Input::Back); break;
    case 'O': sim.input(Input::Options); break;
    case 'V': sim.compare(sim.showing()==ViewProbe::Cockpit ? ViewProbe::Focus : ViewProbe::Cockpit); break;
    case ShowCockpit: sim.compare(ViewProbe::Cockpit); break;
    case ShowFocus: sim.compare(ViewProbe::Focus); break;
    case 'C': sim.changeSource(!sim.carOnly); break;
    case CarFeed: case FullFeed:
        if (sim.lost || sim.carOnly!=(key==CarFeed)) sim.changeSource(key==CarFeed);
        break;
    case VK_SPACE: sim.paused = !sim.paused; break;
    case 'L': sim.toggleSignal(); break;
    case 'R':
        sim.active = 1;
        sim.paused = sim.lost = false;
        sim.restart();
        sim.tick();
        break;
    }
}

HFONT font(int height, int weight) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
}

class Canvas {
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT bold = font(22, 600), body = font(18, 500), small = font(16, 600), caption = font(14, 600);
    HBITMAP bitmap = nullptr;
    BITMAPINFO info = {};
    uint32_t* pixels = nullptr;
    unsigned previous = 4;

    void box(int x, int y, int w, int h, COLORREF color) {
        RECT r = {x,y,x+w,y+h};
        SetDCBrushColor(dc, color);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    void text(int x, int y, int width, HFONT f, COLORREF color, const wchar_t* label, bool center=false) {
        RECT r = {x,y-18,x+width,y+18};
        SelectObject(dc, f);
        SetTextColor(dc, color);
        DrawTextW(dc, label, -1, &r, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                  (center ? DT_CENTER : DT_LEFT));
    }

    void tile(int x, int mid, int w, int h, COLORREF fill, COLORREF line) {
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCBrushColor(dc, fill);
        SetDCPenColor(dc, line);
        RoundRect(dc, x, mid-h/2, x+w, mid+h/2, 10, 10);
    }

    void keycap(int x, int mid, int w, const wchar_t* label, bool on=false) {
        tile(x, mid, w, 28, on ? Ice : RGB(27,37,49), on ? Ice : RGB(65,80,99));
        text(x, mid, w, small, on ? Ink : White, label, true);
    }

    void pair(int y, const wchar_t* shortcut, const wchar_t* left, const wchar_t* right,
              bool first, bool second, COLORREF accent) {
        keycap(SwitchX-46, y, 32, shortcut);
        tile(SwitchX, y, 2*SwitchWidth, 36, RGB(8,13,20), Rule);
        if (first || second)
            tile(SwitchX+(first ? 0 : SwitchWidth)+3, y, SwitchWidth-6, 30,
                 first ? RGB(24,51,68) : RGB(25,49,51), RGB(38,68,82));
        text(SwitchX, y, SwitchWidth, small, first ? accent : Dim, left, true);
        text(SwitchX+SwitchWidth, y, SwitchWidth, small, second ? accent : Dim, right, true);
    }

    void button(const Button& b, int y, const Replay& sim) {
        const bool pause = b.key==VK_SPACE && sim.paused, lost = b.key=='L' && sim.lost;
        keycap(b.x, y, b.width, b.shortcut, pause || lost);
        text(b.x+b.width+10, y, 132, body, pause || lost ? White : Dim,
             pause ? L"Resume" : lost ? L"Restore signal" : b.label);
    }

    void chrome(const Replay& sim) {
        box(0, 0, W, Header, Ink);
        box(0, Header-1, W, 1, Rule);
        for (int i=0; i<4; ++i) box(25+i*7, 38-i*5, 5, 8+i*5, i==3 ? Mint : Ice);
        text(64, 32, 115, bold, White, L"iDrive Lab");
        for (unsigned i=0; i<4; ++i) {
            const bool active = i == sim.active;
            int x = TabLeft + TabWidth*i;
            if (active) {
                for (int y=0; y<Header-3; ++y)
                    box(x, y, TabWidth, 1, RGB(15+y/7,24+y/3,34+y/2));
                box(x, Header-3, TabWidth, 3, Ice);
            }
            wchar_t digit[] = {wchar_t('1'+i), 0};
            keycap(x+12, 32, 28, digit, active);
            text(x+50, 32, 124, body, active ? White : Dim, titles[i]);
        }
        tile(896, 32, 128, 30, RGB(13,44,45), RGB(25,74,71));
        tile(907, 32, 8, 8, Mint, Mint);
        text(924, 32, 100, small, Mint, L"SIMULATED");
        const wchar_t* state = sim.lost ? L"Signal lost" : sim.paused ? L"Paused" : L"Running";
        text(1024, 32, 128, body, sim.lost ? Red : sim.paused ? Gold : White, state, true);
        box(1152, 18, 1, 28, Rule);
        keycap(1173, 32, 46, full ? L"Esc" : L"F11");
        for (int i=0; i<4; ++i) {
            int x=1233+(i%2)*19, y=23+(i/2)*18;
            int dx=(i%2==0)!=full ? 1 : -1, dy=(i<2)!=full ? 1 : -1;
            if (full) { x-=6*dx; y-=6*dy; }
            box(x+(dx<0?-6:0), y, 8, 2, Dim);
            box(x, y+(dy<0?-6:0), 2, 8, Dim);
        }
        box(0, Footer, W, H-Footer, Ink);
        box(0, Footer, W, 1, Rule);
        text(25, Rows[0], 120, caption, Dim, L"CONTROLLER");
        text(25, Rows[1], 120, caption, Dim, L"REPLAY");
        for (const auto& b : controls) button(b, Rows[0], sim);
        for (const auto& b : playback) button(b, Rows[1], sim);
        box(879, Footer+11, 1, 74, Rule);
        pair(Rows[0], L"V", L"Cockpit", L"Focus", sim.showing()==ViewProbe::Cockpit,
             sim.showing()==ViewProbe::Focus, Ice);
        pair(Rows[1], L"C", L"All signals", L"Car data only", !sim.lost && !sim.carOnly,
             !sim.lost && sim.carOnly, Mint);
    }

public:
    bool full = false;
    Canvas() {
        BITMAPINFOHEADER& bi = info.bmiHeader;
        bi.biSize = sizeof bi;
        bi.biWidth = W;
        bi.biHeight = -H;
        bi.biPlanes = 1;
        bi.biBitCount = 32;
        bi.biCompression = BI_RGB;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
        if (valid()) {
            SelectObject(dc, bitmap);
            SetBkMode(dc, TRANSPARENT);
        }
    }
    bool valid() const { return dc && bitmap && pixels && bold && body && small && caption; }
    ~Canvas() {
        DeleteDC(dc);
        DeleteObject(bitmap);
        DeleteObject(bold);
        DeleteObject(body);
        DeleteObject(small);
        DeleteObject(caption);
    }

    bool draw(Replay& sim, bool refresh = false) {
        const uint32_t* src = frames[sim.active];
        const bool changed = sim.draw(frames[sim.active]) || sim.active != previous;
        if (refresh || previous != sim.active) chrome(sim);
        previous = sim.active;
        if (changed) {
            GdiFlush();
            uint32_t* dst = pixels + W*Header;
            for (int i=0; i<W*View::Height; ++i) {
                const uint32_t c = src[i];
                dst[i] = ((c & 255u) << 16) | (c & 0xff00u) | ((c >> 16) & 255u);
            }
        }
        return changed || refresh;
    }

    void paint(HDC dest, RECT r) const {
        const int width = r.right-r.left, height = r.bottom-r.top;
        if (width==W && height==H) BitBlt(dest, r.left, r.top, W, H, dc, 0, 0, SRCCOPY);
        else {
            SetStretchBltMode(dest, HALFTONE);
            SetBrushOrgEx(dest, 0, 0, nullptr);
            StretchBlt(dest, r.left, r.top, width, height, dc, 0, 0, W, H, SRCCOPY);
        }
    }

    bool snapshot(const char* dir, unsigned index, const char* suffix = "") const {
        const char* names[] = {"DriveView", "SprintTimer", "WarmupView", "ShiftView"};
        char path[1024];
        int n = snprintf(path, sizeof path, "%s/%s%s.bmp", dir, names[index], suffix);
        if (n<0 || size_t(n)>=sizeof path) return false;
        FILE* out = fopen(path, "wb");
        if (!out) return false;
        GdiFlush();
        BITMAPFILEHEADER header = {};
        header.bfType = 0x4d42;
        header.bfOffBits = sizeof header + sizeof info.bmiHeader;
        header.bfSize = header.bfOffBits + W*H*4;
        bool ok = fwrite(&header, sizeof header, 1, out) && fwrite(&info.bmiHeader, sizeof info.bmiHeader, 1, out)
                  && fwrite(pixels, W*H*4, 1, out);
        return fclose(out)==0 && ok;
    }
};

RECT fitPanel(int w, int h) {
    const double scale = fmin(double(w)/W, double(h)/H);
    const int width = int(W*scale+.5), height = int(H*scale+.5);
    const int x = (w-width)/2, y = (h-height)/2;
    return {x, y, x+width, y+height};
}

RECT viewport(HWND window) {
    RECT r = {};
    GetClientRect(window, &r);
    return fitPanel(r.right, r.bottom);
}

unsigned shortcut(int x, int y) {
    if (y<Header && x>=TabLeft && x<TabLeft+4*TabWidth) return '1'+(x-TabLeft)/TabWidth;
    if (y<Header && x>=FullButton) return VK_F11;
    if (y>=Footer) {
        const bool top = y<Footer+48;
        if (x>=SwitchX && x<SwitchX+SwitchWidth*2)
            return top ? (x<SwitchX+SwitchWidth ? ShowCockpit : ShowFocus)
                       : (x<SwitchX+SwitchWidth ? FullFeed : CarFeed);
        if (x>=SwitchX-54 && x<SwitchX) return top ? 'V' : 'C';
        if (top) {
            for (auto& b : controls) if (x>=b.x-8 && x<b.x+b.width+67) return b.key;
        } else {
            for (auto& b : playback) if (x>=b.x-8 && x<b.x+b.width+136) return b.key;
        }
    }
    return 0;
}

unsigned mouseKey(HWND window, POINT p) {
    const RECT r = viewport(window);
    if (!PtInRect(&r, p)) return 0;
    return shortcut((p.x-r.left)*W/(r.right-r.left), (p.y-r.top)*H/(r.bottom-r.top));
}

struct Window {
    Replay& sim;
    Canvas& canvas;
    ULONGLONG last;
    WINDOWPLACEMENT placement;
    LONG_PTR style;

    void toggleFullscreen(HWND hwnd) {
        constexpr UINT flags = SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOZORDER;
        if (canvas.full) {
            canvas.full = false;
            SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~WS_MAXIMIZE);
            SetWindowPlacement(hwnd, &placement);
            SetWindowPos(hwnd, nullptr, 0,0,0,0, flags | SWP_NOMOVE | SWP_NOSIZE);
        } else {
            MONITORINFO info = {};
            info.cbSize = sizeof info;
            placement.length = sizeof placement;
            if (!GetWindowPlacement(hwnd, &placement) ||
                !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info)) return;
            if (!IsWindowVisible(hwnd)) placement.showCmd = SW_HIDE;
            style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            canvas.full = true;
            SetWindowLongPtrW(hwnd, GWL_STYLE, (style & ~(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE)) | WS_POPUP);
            const RECT r = info.rcMonitor;
            SetWindowPos(hwnd, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top, flags);
        }
    }
};

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* w = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!w) return DefWindowProcW(hwnd, msg, wp, lp);
    unsigned key = 0;
    switch (msg) {
    case WM_TIMER: {
        const ULONGLONG now = GetTickCount64();
        if (IsIconic(hwnd) || w->sim.paused || now-w->last>500) w->last = now;
        while (now-w->last >= Replay::StepMs) {
            w->last += Replay::StepMs;
            w->sim.tick();
        }
        if (w->canvas.draw(w->sim)) InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC screen = BeginPaint(hwnd, &paint);
        RECT panel = viewport(hwnd);
        w->canvas.paint(screen, panel);
        ExcludeClipRect(screen, panel.left, panel.top, panel.right, panel.bottom);
        FillRect(screen, &paint.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_KEYDOWN:
        key = unsigned(wp);
        if (key>=VK_NUMPAD1 && key<=VK_NUMPAD4) key = '1'+key-VK_NUMPAD1;
        if ((lp & (1<<30)) && !(key>=VK_LEFT && key<=VK_DOWN)) return 0;
        break;
    case WM_LBUTTONDOWN:
        key = mouseKey(hwnd, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        break;
    case WM_LBUTTONDBLCLK: {
        const RECT r = viewport(hwnd);
        const int y = GET_Y_LPARAM(lp);
        if (y>=r.top+Header*(r.bottom-r.top)/H && y<r.top+Footer*(r.bottom-r.top)/H &&
            GET_X_LPARAM(lp)>=r.left && GET_X_LPARAM(lp)<r.right) key=VK_F11;
        break;
    }
    case WM_DPICHANGED: {
        const RECT& r = *reinterpret_cast<const RECT*>(lp);
        if (!w->canvas.full)
            SetWindowPos(hwnd, nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_RBUTTONDOWN: key = VK_BACK; break;
    case WM_MOUSEWHEEL: key = GET_WHEEL_DELTA_WPARAM(wp)>0 ? VK_UP : VK_DOWN; break;
    case WM_SETCURSOR:
        if (LOWORD(lp)==HTCLIENT) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            SetCursor(LoadCursorW(nullptr, mouseKey(hwnd,p) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {660,370};
        return 0;
    default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (key) {
        if (key==VK_F11 || (key==VK_ESCAPE && w->canvas.full)) w->toggleFullscreen(hwnd);
        else command(w->sim, key);
        w->canvas.draw(w->sim, true);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return 0;
}

// The portable binary never uses its working directory for records. If the
// user's directory can't be represented by View's narrow API, run in memory.
const char* storage() {
    static char path[MAX_PATH];
    wchar_t dir[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, dir))) return "";
    const wchar_t suffix[] = L"\\iDrive Lab";
    if (wcslen(dir)+sizeof(suffix)/sizeof(wchar_t)>MAX_PATH) return "";
    wcscat(dir, suffix);
    if (!CreateDirectoryW(dir, nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return "";
    DWORD attrs = GetFileAttributesW(dir);
    if (attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY) || (attrs&FILE_ATTRIBUTE_REPARSE_POINT))
        return "";
    wchar_t check[MAX_PATH];
    if (!WideCharToMultiByte(CP_ACP, 0, dir, -1, path, MAX_PATH, nullptr, nullptr) ||
        !MultiByteToWideChar(CP_ACP, 0, path, -1, check, MAX_PATH) || wcscmp(dir, check)) return "";
    return path;
}

int run(Canvas& canvas) {
    const char* folder = storage();
    Replay sim(folder);
    canvas.draw(sim, true);
    Window state = {sim, canvas, GetTickCount64(), {}, 0};
    WNDCLASSW cls = {};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hIcon = LoadIconW(cls.hInstance, MAKEINTRESOURCEW(1));
    cls.lpfnWndProc = windowProc;
    cls.lpszClassName = L"iDriveSimulator";
    cls.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&cls)) return 2;
    RECT area;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0)) return 3;
    RECT border = {};
    AdjustWindowRect(&border, WS_OVERLAPPEDWINDOW, FALSE);
    int bw = border.right-border.left, bh = border.bottom-border.top;
    const double scale = fmin(1., fmin(double(area.right-area.left-bw-24)/W, double(area.bottom-area.top-bh-24)/H));
    int width = int(W*scale+.5)+bw, height = int(H*scale+.5)+bh;
    HWND hwnd = CreateWindowW(cls.lpszClassName, *folder ? L"iDrive Lab   |   Simulator" : L"iDrive Lab  (memory only)",
        WS_OVERLAPPEDWINDOW, (area.right+area.left-width)/2, (area.bottom+area.top-height)/2,
        width, height, nullptr, nullptr, cls.hInstance, &state);
    if (!hwnd || !SetTimer(hwnd, 1, 25, nullptr)) return 4;
    ShowWindow(hwnd, SW_SHOW);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

uint32_t fingerprint(unsigned index) {
    uint32_t h = 2166136261u;
    for (uint32_t pixel : frames[index]) h = (h ^ pixel)*16777619u;
    return h;
}

bool testWindow(Replay& sim, Canvas& canvas) {
    // Use an invisible, inactive Win32 window to exercise real key dispatch,
    // current-monitor bounds, restore and double-click without showing a UI.
    Window state = {sim, canvas, GetTickCount64(), {}, 0};
    WNDCLASSW cls = {};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = windowProc;
    cls.lpszClassName = L"iDriveLabCheck";
    cls.style = CS_DBLCLKS;
    if (!RegisterClassW(&cls)) return false;
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"",
        WS_OVERLAPPEDWINDOW, 40, 40, 810, 440, nullptr, nullptr, cls.hInstance, &state);
    if (!hwnd) return false;
    RECT initial, full, restored;
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    GetWindowRect(hwnd, &initial);
    SendMessageW(hwnd, WM_KEYDOWN, VK_F11, 0);
    GetWindowRect(hwnd, &full);
    bool ok = canvas.full && EqualRect(&monitor.rcMonitor, &full) && !IsWindowVisible(hwnd);
    SendMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    GetWindowRect(hwnd, &restored);
    ok = ok && !canvas.full && EqualRect(&initial, &restored);
    SendMessageW(hwnd, WM_LBUTTONDBLCLK, 0, MAKELPARAM(320,200));
    ok = ok && canvas.full && !IsWindowVisible(hwnd);
    SendMessageW(hwnd, WM_KEYDOWN, VK_F11, 0);
    DestroyWindow(hwnd);
    return ok && !canvas.full;
}

int selfTest(Canvas& canvas, const char* scratch, const char* out) {
    using Probe = decks::ViewProbe;
    // Reject any existing scratch directory. Normal --self-test has no file IO.
    if (*scratch && !CreateDirectoryA(scratch, nullptr)) return 20;
    Replay sim(scratch);
    if (!testWindow(sim, canvas)) return 32;
    const RECT wide = fitPanel(3440,1440), tall = fitPanel(1080,1920);
    if (wide.left!=280 || wide.right!=3160 || tall.top!=690 || tall.bottom!=1230) return 33;
    if (shortcut(1238, 30)!=VK_F11 || shortcut(276, Rows[0])!=VK_RIGHT ||
        shortcut(997,Rows[0])!=ShowCockpit || shortcut(1192,Rows[1])!=CarFeed) return 34;
    uint32_t hashes[4] = {};
    for (unsigned i=0; i<4; ++i) {
        command(sim, '1'+i);
        if (i==1) {
            for (int j=0; j<172; ++j) sim.tick();
            if (!Probe::finished(sim.current())) return 10;
            if (*scratch && !Probe::saved(sim.current())) return 21;
        }
        if (!canvas.draw(sim,true) || sim.active!=i || !Probe::menuItem(sim.current(),0)) return 11;
        if (out && !canvas.snapshot(out, i)) return 13;
        const uint32_t original = fingerprint(i);
        command(sim, 'V');
        canvas.draw(sim,true);
        if (sim.showing()!=Probe::Focus || fingerprint(i)==original || !Probe::menuItem(sim.current(),0))
            return 35;
        if (out && !canvas.snapshot(out, i, "-focus")) return 36;
        command(sim, 'V');
        canvas.draw(sim,true);
        if (sim.showing()!=Probe::Cockpit || fingerprint(i)!=original) return 37;
        // Step through every layout using real controller actions.
        const unsigned count = i==0 ? 7 : 5;
        for (unsigned menu=1; menu<count; ++menu) {
            command(sim, 'O');
            if (!canvas.draw(sim)) return 22;
            command(sim, VK_RIGHT);
            command(sim, VK_RETURN);
            if (!canvas.draw(sim)) return 23;
            if (!Probe::menuItem(sim.current(), menu)) return 24;
            if (Probe::classic(sim.current())) hashes[i]=fingerprint(i);
        }
        for (unsigned j=0; j<i; ++j) if (hashes[j]==hashes[i]) return 12;
        command(sim, 'O');
        for (unsigned j=1; j<count; ++j) command(sim, VK_LEFT);
        command(sim, VK_RETURN);
        if (i==1) {
            command(sim, 'R');
            for (int j=0; j<180; ++j) sim.tick();
            if (!Probe::finished(sim.current()) || !Probe::overlay(sim.current())) return 43;
        }
        command(sim, VK_RIGHT);
        if (!canvas.draw(sim,true) || fingerprint(i)==hashes[i]) return 14;
        if (out && !canvas.snapshot(out, i, "-trace")) return 15;
        if (i==1) command(sim, VK_RIGHT);  // Sprint comparison
        else {
            command(sim, 'O');
            command(sim, VK_LEFT);
            if (!Probe::reviewing(sim.current())) return 25;
            command(sim, VK_RETURN);
            command(sim, VK_LEFT);
            if (!Probe::measuring(sim.current())) return 38;
        }
        if (!canvas.draw(sim)) return 26;
        command(sim, VK_BACK);
        command(sim, VK_BACK);
        if (i==3) {
            command(sim, VK_RETURN);
            if (!canvas.draw(sim)) return 27;
            command(sim, VK_RIGHT);
            if (*scratch) {
                command(sim, VK_RETURN);
                if (!Probe::target(sim.current())) return 28;
            } else command(sim, VK_BACK);
        }
        if (*scratch) {
            command(sim, 'O');
            command(sim, VK_RIGHT);
            command(sim, VK_RETURN);
            command(sim, ShowFocus);
            canvas.draw(sim,true);
            if (!Probe::metric(sim.current()) || sim.showing()!=Probe::Focus) return 39;
            View reopened(bind(i), scratch);
            if (!Probe::metric(reopened)) return 29;
            if (i==3 && !Probe::target(reopened)) return 30;
            if (i==1 && (!Probe::saved(reopened) || !Probe::overlay(reopened))) return 31;
            command(sim, ShowCockpit);
        }
        canvas.draw(sim);
    }
    const uint64_t pausedAt = sim.now;
    command(sim, VK_SPACE);
    sim.tick();
    if (!sim.paused || sim.now!=pausedAt) return 16;
    command(sim, 'C');
    for (unsigned i=0; i<4; ++i) {
        command(sim, '1'+i);
        canvas.draw(sim,true);
        if (!sim.carOnly || !Probe::source(sim.current(), true) || sim.now!=pausedAt) return 40;
        if (out && !canvas.snapshot(out, i, "-car-data")) return 41;
    }
    command(sim, FullFeed);
    if (sim.carOnly || !Probe::source(sim.current(),false)) return 42;
    command(sim, VK_SPACE);
    command(sim, '1');
    canvas.draw(sim);
    const auto connected = fingerprint(0);
    command(sim, 'L');
    for (int i=0; i<80; ++i) sim.tick();
    if (!sim.lost || !canvas.draw(sim,true) || connected==fingerprint(0)) return 17;
    command(sim, 'R');
    for (int i=0; i<155; ++i) sim.tick();
    if (sim.lost || sim.active!=1 || !Probe::finished(sim.current())) return 18;
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc==2 && !strcmp(argv[1],"--licenses")) return fputs(simulator_licenses, stdout)<0;
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) SetProcessDPIAware();
    Canvas canvas;
    if (!canvas.valid()) return 1;
    if (argc==1) return run(canvas);
    if (!strcmp(argv[1],"--self-test")) {
        if (argc==2) return selfTest(canvas, "", nullptr);
        if (argc==4 && !strcmp(argv[2],"--snapshots")) return selfTest(canvas, "", argv[3]);
        if (argc==4 && !strcmp(argv[2],"--scratch")) return selfTest(canvas, argv[3], nullptr);
        if (argc==6 && !strcmp(argv[2],"--scratch") && !strcmp(argv[4],"--snapshots"))
            return selfTest(canvas, argv[3], argv[5]);
    }
    return 64;
}
