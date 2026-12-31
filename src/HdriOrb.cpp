// HDRI Orb viewer - spins .hdr/.exr panoramas on a ball. Drag = rotate, wheel = zoom.
#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_3.h>
#include <immintrin.h>
#include <commdlg.h>
#include <intrin.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <memory>
#include "HdrLoad.h"
#include "vs.h"
#include "ps.h"
using Microsoft::WRL::ComPtr;

enum { WM_LOADED = WM_APP + 1 };
enum Mode { Mirror = 0, Globe = 1, Flat = 2 };
enum Cmd { CmdMirror = 1, CmdGlobe, CmdReset, CmdBrighter, CmdDarker, CmdNext, CmdPrev, CmdFull, CmdOpen, CmdOpenWith };

struct Loaded {
    int seq = 0;
    bool ok = false, sphere = false;
    int w = 0, h = 0, srcW = 0, srcH = 0;
    float expo = 1;
    std::vector<uint64_t> px;  // RGBA half
};

struct Constants {
    float cx, cy, radius; int mode;
    float yaw, pitch, expo, pad0;
    float w, h, pad1, pad2;
};

static HWND g_wnd;
static ComPtr<ID3D11Device> g_dev;
static ComPtr<ID3D11DeviceContext> g_ctx;
static ComPtr<IDXGISwapChain1> g_swap;
static ComPtr<ID3D11RenderTargetView> g_rtv;
static ComPtr<ID3D11ShaderResourceView> g_srv;
static ComPtr<ID3D11Buffer> g_cb;
static int g_maxW = 4096;

static std::wstring g_path;
static int g_seq;
static int g_imgW, g_imgH;      // source size
static bool g_sphere = true;
static Mode g_ball = Mirror;
static float g_autoExpo = 1, g_ev = 0;
static float g_yaw, g_pitch, g_zoom = 1, g_panX, g_panY;
static bool g_drag, g_spin;
static POINT g_last;
static double g_lastT;
static float g_vx, g_vy;        // drag speed, px/s
static WINDOWPLACEMENT g_place = {sizeof(g_place)};
static bool g_full;

// UI text: Italian on Italian systems, English everywhere else.
static const wchar_t* tr(const wchar_t* en, const wchar_t* it) {
    static const bool italian = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN;
    return italian ? it : en;
}

static double now() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / f.QuadPart;
}

// ---------------------------------------------------------------- loading

static bool hasF16C() {
    int r[4];
    __cpuid(r, 1);
    const int need = (1 << 27) | (1 << 28) | (1 << 29);  // OSXSAVE, AVX, F16C
    return (r[2] & need) == need && (_xgetbv(0) & 6) == 6;
}

static void toHalf(const Pix* in, uint64_t* out, size_t n, bool f16c) {
    if (f16c) {
        for (size_t i = 0; i < n; ++i)
            _mm_storel_epi64(reinterpret_cast<__m128i*>(out + i), _mm_cvtps_ph(_mm_loadu_ps(&in[i].r), 0));
    } else {
        for (size_t i = 0; i < n; ++i) {
            const Imf::Rgba h(in[i].r, in[i].g, in[i].b, in[i].a);
            memcpy(out + i, &h, 8);
        }
    }
}

static void loadWorker(std::wstring path, int seq, int maxW) {
    auto res = std::make_unique<Loaded>();
    res->seq = seq;
    try {
        ComPtr<IStream> st;
        if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &st)))
            throw std::runtime_error("open");
        Image img = loadImage(st.Get(), Limits{maxW, maxW});
        res->expo = exposure(img);
        res->sphere = img.sphere;
        res->w = img.w; res->h = img.h; res->srcW = img.srcW; res->srcH = img.srcH;
        bool opaque = true;  // an all-zero alpha channel means "no alpha"
        if (!img.sphere) {
            double a = 0;
            for (const Pix& p : img.px) a += p.a;
            opaque = a / img.px.size() < 0.01;
        }
        res->px.resize(img.px.size());
        const int T = 8;
        const bool f16c = hasF16C();
        std::vector<std::thread> pool;
        for (int t = 0; t < T; ++t)
            pool.emplace_back([&, t] {
                const size_t a = img.px.size() * t / T, e = img.px.size() * (t + 1) / T;
                if (opaque) for (size_t i = a; i < e; ++i) img.px[i].a = 1;
                toHalf(&img.px[a], &res->px[a], e - a, f16c);
            });
        for (auto& t : pool) t.join();
        res->ok = true;
    } catch (...) {
    }
    if (PostMessageW(g_wnd, WM_LOADED, 0, reinterpret_cast<LPARAM>(res.get()))) res.release();
}

static void open(const std::wstring& path) {
    g_path = path;
    SetWindowTextW(g_wnd, (std::wstring(PathFindFileNameW(path.c_str())) + tr(L" \u2014 loading\u2026", L" \u2014 caricamento\u2026")).c_str());
    std::thread(loadWorker, path, ++g_seq, g_maxW).detach();
}

static void openSibling(int dir) {
    std::wstring folder = g_path.substr(0, g_path.rfind(L'\\') + 1);
    std::vector<std::wstring> v;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((folder + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const wchar_t* e = PathFindExtensionW(fd.cFileName);
        if (!_wcsicmp(e, L".hdr") || !_wcsicmp(e, L".exr")) v.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (v.empty()) return;
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return StrCmpLogicalW(a.c_str(), b.c_str()) < 0; });
    std::wstring cur = g_path.substr(folder.size());
    int n = int(v.size()), i = 0;
    while (i < n && _wcsicmp(v[i].c_str(), cur.c_str())) ++i;
    if (i == n) i = dir > 0 ? -1 : 0;
    i = (i + dir + n) % n;
    if (_wcsicmp(v[i].c_str(), cur.c_str())) open(folder + v[i]);
}

// ---------------------------------------------------------------- Direct3D

static bool initD3D() {
    D3D_FEATURE_LEVEL lv[] = {D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = E_FAIL;
    for (auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        hr = D3D11CreateDevice(nullptr, type, nullptr, 0, lv, 1, D3D11_SDK_VERSION, &g_dev, nullptr, &g_ctx);
        if (SUCCEEDED(hr)) break;
    }
    if (FAILED(hr)) return false;
    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> ad;
    ComPtr<IDXGIFactory2> fac;
    g_dev.As(&dx);
    dx->GetAdapter(&ad);
    ad->GetParent(IID_PPV_ARGS(&fac));
    DXGI_ADAPTER_DESC desc = {};
    ad->GetDesc(&desc);
    if (desc.DedicatedVideoMemory >= (6000ull << 20)) g_maxW = 8192;

    DXGI_SWAP_CHAIN_DESC1 sd = {};
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(fac->CreateSwapChainForHwnd(g_dev.Get(), g_wnd, &sd, nullptr, nullptr, &g_swap))) return false;
    fac->MakeWindowAssociation(g_wnd, DXGI_MWA_NO_ALT_ENTER);

    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> smp;
    if (FAILED(g_dev->CreateVertexShader(g_vs, sizeof(g_vs), nullptr, &vs)) ||
        FAILED(g_dev->CreatePixelShader(g_ps, sizeof(g_ps), nullptr, &ps))) return false;
    D3D11_SAMPLER_DESC s = {};
    s.Filter = D3D11_FILTER_ANISOTROPIC;
    s.MaxAnisotropy = 16;
    s.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    s.MaxLOD = D3D11_FLOAT32_MAX;
    g_dev->CreateSamplerState(&s, &smp);
    CD3D11_BUFFER_DESC bd(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER);
    if (FAILED(g_dev->CreateBuffer(&bd, nullptr, &g_cb))) return false;
    g_ctx->VSSetShader(vs.Get(), nullptr, 0);
    g_ctx->PSSetShader(ps.Get(), nullptr, 0);
    g_ctx->PSSetSamplers(0, 1, smp.GetAddressOf());
    g_ctx->PSSetConstantBuffers(0, 1, g_cb.GetAddressOf());
    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    return true;
}

static bool upload(const Loaded& l) {
    g_srv.Reset();
    CD3D11_TEXTURE2D_DESC td(DXGI_FORMAT_R16G16B16A16_FLOAT, l.w, l.h, 1, 0,
                             D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> t;
    if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &t))) return false;
    g_ctx->UpdateSubresource(t.Get(), 0, nullptr, l.px.data(), l.w * 8, 0);
    if (FAILED(g_dev->CreateShaderResourceView(t.Get(), nullptr, &g_srv))) return false;
    g_ctx->GenerateMips(g_srv.Get());
    return true;
}

static void client(float& w, float& h) {
    RECT r;
    GetClientRect(g_wnd, &r);
    w = float(std::max(1L, r.right));
    h = float(std::max(1L, r.bottom));
}
static float ballRadius() {
    float w, h;
    client(w, h);
    return std::min(w, h) * .46f * g_zoom;
}
static float flatScale() {
    float w, h;
    client(w, h);
    return std::min({w / g_imgW, h / g_imgH, 1.f}) * g_zoom;
}

static void render() {
    if (!g_swap) return;
    float w, h;
    client(w, h);
    if (!g_rtv) {
        if (FAILED(g_swap->ResizeBuffers(0, UINT(w), UINT(h), DXGI_FORMAT_UNKNOWN, 0))) return;
        ComPtr<ID3D11Texture2D> bb;
        if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(&bb)))) return;
        g_dev->CreateRenderTargetView(bb.Get(), nullptr, &g_rtv);
        CD3D11_VIEWPORT vp(0.f, 0.f, w, h);
        g_ctx->RSSetViewports(1, &vp);
    }
    const float bg[4] = {.098f, .098f, .098f, 1};
    g_ctx->OMSetRenderTargets(1, g_rtv.GetAddressOf(), nullptr);
    g_ctx->ClearRenderTargetView(g_rtv.Get(), bg);
    if (g_srv) {
        Constants c = {};
        c.cx = w / 2; c.cy = h / 2;
        c.radius = ballRadius();
        c.mode = g_sphere ? g_ball : Flat;
        c.yaw = g_yaw; c.pitch = g_pitch;
        c.expo = g_autoExpo * std::pow(2.f, g_ev);
        if (!g_sphere) {
            float s = flatScale();
            c.cx += g_panX; c.cy += g_panY;
            c.w = g_imgW * s; c.h = g_imgH * s;
        }
        g_ctx->UpdateSubresource(g_cb.Get(), 0, nullptr, &c, 0, 0);
        g_ctx->PSSetShaderResources(0, 1, g_srv.GetAddressOf());
        g_ctx->Draw(3, 0);
    }
    g_swap->Present(1, 0);
}

// ---------------------------------------------------------------- interaction

static void redraw() { InvalidateRect(g_wnd, nullptr, FALSE); }

static void move(float dx, float dy) {
    if (!g_sphere) { g_panX += dx; g_panY += dy; return; }
    // A reflection turns twice as fast as the surface: compensate so the image follows the cursor.
    float k = (g_ball == Mirror ? 2.f : 1.f) / ballRadius();
    g_yaw = std::remainder(g_yaw - dx * k, 6.2831853f);
    g_pitch = std::min(1.5707963f, std::max(-1.5707963f, g_pitch + dy * k));
}

static void zoomAt(float f, POINT p) {
    float old = g_zoom;
    g_zoom = std::min(g_sphere ? 8.f : 64.f, std::max(g_sphere ? .3f : 1.f, g_zoom * f));
    if (!g_sphere) {
        float w, h, k = g_zoom / old;
        client(w, h);
        float px = p.x - w / 2, py = p.y - h / 2;
        g_panX = px - (px - g_panX) * k;
        g_panY = py - (py - g_panY) * k;
        if (g_zoom == 1) g_panX = g_panY = 0;
    }
    redraw();
}

static void resetView() {
    g_yaw = g_pitch = g_panX = g_panY = g_ev = 0;
    g_zoom = 1;
    g_spin = false;
}

static void toggleFull() {
    DWORD st = GetWindowLongW(g_wnd, GWL_STYLE);
    if (!g_full) {
        MONITORINFO mi = {sizeof(mi)};
        GetWindowPlacement(g_wnd, &g_place);
        GetMonitorInfoW(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongW(g_wnd, GWL_STYLE, st & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(g_wnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(g_wnd, GWL_STYLE, st | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g_wnd, &g_place);
        SetWindowPos(g_wnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    g_full = !g_full;
}

static std::wstring askFile() {
    wchar_t file[32768] = L"";
    OPENFILENAMEW o = {sizeof(o)};
    o.hwndOwner = g_wnd;
    o.lpstrFilter = tr(L"HDR images (*.hdr, *.exr)\0*.hdr;*.exr\0", L"Immagini HDR (*.hdr, *.exr)\0*.hdr;*.exr\0");
    o.lpstrFile = file;
    o.nMaxFile = 32768;
    o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&o) ? file : L"";
}

static void command(int id) {
    switch (id) {
    case CmdMirror: g_ball = Mirror; break;
    case CmdGlobe: g_ball = Globe; break;
    case CmdReset: resetView(); break;
    case CmdBrighter: g_ev = std::min(10.f, g_ev + .5f); break;
    case CmdDarker: g_ev = std::max(-10.f, g_ev - .5f); break;
    case CmdNext: openSibling(1); break;
    case CmdPrev: openSibling(-1); break;
    case CmdFull: toggleFull(); break;
    case CmdOpen: {
        std::wstring f = askFile();
        if (!f.empty()) open(f);
        break;
    }
    case CmdOpenWith: {
        OPENASINFO o = {g_path.c_str(), nullptr, OAIF_EXEC | OAIF_HIDE_REGISTRATION};
        SHOpenWithDialog(g_wnd, &o);
        break;
    }
    }
    redraw();
}

static void contextMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    if (g_sphere) {
        AppendMenuW(m, MF_STRING | (g_ball == Mirror ? MF_CHECKED : 0), CmdMirror, tr(L"Mirror ball\tSpace", L"Sfera a specchio\tSpazio"));
        AppendMenuW(m, MF_STRING | (g_ball == Globe ? MF_CHECKED : 0), CmdGlobe, tr(L"Globe\tSpace", L"Mappamondo\tSpazio"));
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(m, MF_STRING, CmdBrighter, tr(L"Brighter\t+", L"Pi\u00f9 chiaro\t+"));
    AppendMenuW(m, MF_STRING, CmdDarker, tr(L"Darker\t\u2212", L"Pi\u00f9 scuro\t\u2212"));
    AppendMenuW(m, MF_STRING, CmdReset, tr(L"Reset view\tDouble-click", L"Ripristina vista\tDoppio clic"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CmdNext, tr(L"Next file\t\u2192", L"File successivo\t\u2192"));
    AppendMenuW(m, MF_STRING, CmdPrev, tr(L"Previous file\t\u2190", L"File precedente\t\u2190"));
    AppendMenuW(m, MF_STRING, CmdFull, tr(L"Full screen\tF11", L"Schermo intero\tF11"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CmdOpen, tr(L"Open\u2026\tCtrl+O", L"Apri\u2026\tCtrl+O"));
    AppendMenuW(m, MF_STRING, CmdOpenWith, tr(L"Open with another app\u2026", L"Apri con un altro programma\u2026"));
    TrackPopupMenu(m, TPM_RIGHTBUTTON, x, y, 0, g_wnd, nullptr);
    DestroyMenu(m);
}

static void onLoaded(std::unique_ptr<Loaded> l) {
    if (l->seq != g_seq) return;  // superseded by a later request
    std::wstring name = PathFindFileNameW(g_path.c_str());
    if (!l->ok || !upload(*l)) {
        g_srv.Reset();
        SetWindowTextW(g_wnd, (name + tr(L" \u2014 cannot read this file", L" \u2014 impossibile leggere il file")).c_str());
        redraw();
        return;
    }
    g_sphere = l->sphere;
    g_imgW = l->srcW; g_imgH = l->srcH;
    g_autoExpo = l->expo;
    resetView();
    SetWindowTextW(g_wnd, (name + L" \u2014 " + std::to_wstring(l->srcW) + L" \u00d7 " + std::to_wstring(l->srcH)).c_str());
    redraw();
}

static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_LOADED: onLoaded(std::unique_ptr<Loaded>(reinterpret_cast<Loaded*>(lp))); return 0;
    case WM_PAINT: render(); ValidateRect(w, nullptr); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && g_ctx) {
            g_ctx->OMSetRenderTargets(0, nullptr, nullptr);
            g_rtv.Reset();
            redraw();
        }
        return 0;
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_LBUTTONDOWN:
        SetCapture(w);
        g_drag = true;
        g_spin = false;
        g_vx = g_vy = 0;
        g_last = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        g_lastT = now();
        return 0;
    case WM_MOUSEMOVE:
        if (g_drag) {
            float dx = float(GET_X_LPARAM(lp) - g_last.x), dy = float(GET_Y_LPARAM(lp) - g_last.y);
            if (dx == 0 && dy == 0) return 0;
            double t = now();
            float dt = float(std::max(.001, t - g_lastT)), a = std::min(1.f, dt / .04f);
            g_vx += (dx / dt - g_vx) * a;
            g_vy += (dy / dt - g_vy) * a;
            g_last = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            g_lastT = t;
            move(dx, dy);
            redraw();
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_drag) {
            g_drag = false;
            ReleaseCapture();
            // Released while still moving: let the ball keep spinning and slow down.
            g_spin = g_sphere && now() - g_lastT < .06 && std::hypot(g_vx, g_vy) > 60;
            g_lastT = now();
        }
        return 0;
    case WM_CAPTURECHANGED: g_drag = false; return 0;
    case WM_LBUTTONDBLCLK: command(CmdReset); return 0;
    case WM_MOUSEWHEEL: {
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(w, &p);
        zoomAt(std::pow(1.15f, GET_WHEEL_DELTA_WPARAM(wp) / 120.f), p);
        return 0;
    }
    case WM_CONTEXTMENU: {
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (p.x == -1 && p.y == -1) { p = {40, 40}; ClientToScreen(w, &p); }
        contextMenu(p.x, p.y);
        return 0;
    }
    case WM_COMMAND: command(LOWORD(wp)); return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case VK_ESCAPE: if (g_full) toggleFull(); else DestroyWindow(w); return 0;
        case VK_SPACE: if (g_sphere) command(g_ball == Mirror ? CmdGlobe : CmdMirror); return 0;
        case VK_RIGHT: command(CmdNext); return 0;
        case VK_LEFT: command(CmdPrev); return 0;
        case 'O': if (GetKeyState(VK_CONTROL) < 0) command(CmdOpen); return 0;
        case VK_F11: command(CmdFull); return 0;
        case VK_ADD: case VK_OEM_PLUS: command(CmdBrighter); return 0;
        case VK_SUBTRACT: case VK_OEM_MINUS: command(CmdDarker); return 0;
        }
        break;
    case WM_DROPFILES: {
        wchar_t f[32768];
        if (DragQueryFileW(reinterpret_cast<HDROP>(wp), 0, f, 32768)) open(f);
        DragFinish(reinterpret_cast<HDROP>(wp));
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    CreateMutexW(nullptr, FALSE, L"HDRIOrbViewer");  // lets the installer know the app is running
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring file = argc > 1 ? argv[1] : askFile();
    wchar_t full[32768];
    if (file.empty() || !GetFullPathNameW(file.c_str(), 32768, full, nullptr)) return 0;

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"HDRIOrbViewer";
    RegisterClassExW(&wc);
    POINT cur;
    GetCursorPos(&cur);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY), &mi);
    int ww = mi.rcWork.right - mi.rcWork.left, wh = mi.rcWork.bottom - mi.rcWork.top, s = std::min(ww, wh) * 8 / 10;
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, mi.rcWork.left + (ww - s) / 2,
                            mi.rcWork.top + (wh - s) / 2, s, s, nullptr, nullptr, inst, nullptr);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    if (!initD3D()) {
        MessageBoxW(g_wnd, tr(L"Direct3D 11 is not available.", L"Direct3D 11 non \u00e8 disponibile."), L"HDRI Orb", MB_ICONERROR);
        return 1;
    }
    DragAcceptFiles(g_wnd, TRUE);
    open(full);
    ShowWindow(g_wnd, show);

    for (MSG m;;) {
        if (!g_spin) {
            if (GetMessageW(&m, nullptr, 0, 0) <= 0) break;
        } else if (!PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            double t = now();
            float dt = float(std::min(.05, t - g_lastT)), k = std::exp(-2.2f * dt);
            g_lastT = t;
            move(g_vx * dt, g_vy * dt);
            g_vx *= k; g_vy *= k;
            if (std::hypot(g_vx, g_vy) < 4 || IsIconic(g_wnd)) g_spin = false;
            render();  // paced by vsync
            continue;
        }
        if (m.message == WM_QUIT) break;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    // A decode may still be running on a worker: leave without waiting for it.
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}
