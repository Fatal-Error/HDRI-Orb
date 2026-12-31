// HDRI Orb - Explorer thumbnail provider for Radiance .hdr and OpenEXR .exr
// 2:1 images are treated as equirectangular panoramas and drawn on a chrome ball;
// anything else gets a flat, tone-mapped thumbnail.
#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include "HdrLoad.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

// {B7D1C0A4-5E2F-4C39-8A6D-21F3E94C7B58} - keep in sync with installer/HdriOrb.iss
static const CLSID CLSID_HdriOrb =
    {0xb7d1c0a4, 0x5e2f, 0x4c39, {0x8a, 0x6d, 0x21, 0xf3, 0xe9, 0x4c, 0x7b, 0x58}};

static std::atomic<long> g_refs{0};


// ---------------------------------------------------------------- rendering

static float tone(float x) {  // ACES filmic fit (Narkowicz)
    x *= 0.8f;
    return std::min(1.f, std::max(0.f, (x * (2.51f * x + .03f)) / (x * (2.43f * x + .59f) + .14f)));
}

static BYTE enc(float v) {  // linear -> sRGB
    v = v <= .0031308f ? 12.92f * v : 1.055f * std::pow(v, 1 / 2.4f) - .055f;
    return BYTE(std::min(255.f, std::max(0.f, v * 255.f + .5f)));
}

static HBITMAP makeDib(int w, int h, DWORD** bits) {
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    return CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(bits), nullptr, 0);
}

static DWORD pack(float r, float g, float b, float a) {  // premultiplied BGRA
    BYTE A = BYTE(a * 255 + .5f);
    auto m = [&](float v) { return DWORD(std::min<int>(A, int(enc(v) * a + .5f))); };
    return (DWORD(A) << 24) | (m(r) << 16) | (m(g) << 8) | m(b);
}

static HBITMAP drawFlat(const Image& m) {
    DWORD* bits = nullptr;
    HBITMAP bmp = makeDib(m.w, m.h, &bits);
    if (!bmp) return nullptr;
    float ex = exposure(m);
    double aAvg = 0;
    for (const Pix& p : m.px) aAvg += p.a;
    bool opaque = aAvg / m.px.size() < 0.01;  // unusable alpha channel
    for (size_t i = 0; i < m.px.size(); ++i) {
        const Pix& p = m.px[i];
        float a = opaque ? 1.f : p.a, k = a > 0 ? ex / a : 0;
        bits[i] = pack(tone(p.r * k), tone(p.g * k), tone(p.b * k), a);
    }
    return bmp;
}

static HBITMAP drawSphere(Image& m, int cx) {
    DWORD* bits = nullptr;
    HBITMAP bmp = makeDib(cx, cx, &bits);
    if (!bmp) return nullptr;
    float ex = exposure(m);
    for (Pix& p : m.px) { p.r = tone(p.r * ex); p.g = tone(p.g * ex); p.b = tone(p.b * ex); }

    const float PI = 3.14159265f;
    const int ss = cx <= 512 ? 4 : 2;
    const float c = cx * .5f, rad = cx * .485f;
    for (int y = 0; y < cx; ++y)
        for (int x = 0; x < cx; ++x) {
            float r = 0, g = 0, b = 0;
            int hit = 0;
            for (int j = 0; j < ss; ++j)
                for (int i = 0; i < ss; ++i) {
                    float nx = (x + (i + .5f) / ss - c) / rad, ny = (c - y - (j + .5f) / ss) / rad;
                    float d = nx * nx + ny * ny;
                    if (d >= 1) continue;
                    ++hit;
                    float nz = std::sqrt(1 - d);
                    // Viewer's ray (0,0,-1) mirrored about the normal; ball centre shows the panorama centre.
                    float rx = 2 * nz * nx, ry = 2 * nz * ny, rz = 2 * nz * nz - 1;
                    float u = (.5f + std::atan2(-rx, rz) / (2 * PI)) * m.w - .5f;
                    float v = std::acos(std::min(1.f, std::max(-1.f, ry))) / PI * m.h - .5f;
                    int x0 = int(std::floor(u)), y0 = int(std::floor(v));
                    float fx = u - x0, fy = v - y0;
                    int xa = ((x0 % m.w) + m.w) % m.w, xb = (xa + 1) % m.w;
                    int ya = std::min(m.h - 1, std::max(0, y0)), yb = std::min(m.h - 1, std::max(0, y0 + 1));
                    const Pix &A = m.px[size_t(ya) * m.w + xa], &B = m.px[size_t(ya) * m.w + xb],
                              &C = m.px[size_t(yb) * m.w + xa], &D = m.px[size_t(yb) * m.w + xb];
                    float wa = (1 - fx) * (1 - fy), wb = fx * (1 - fy), wc = (1 - fx) * fy, wd = fx * fy;
                    float e = 1 - nz;
                    float shade = 1.f - .45f * e * e * e;  // slightly darker rim for volume
                    r += shade * (A.r * wa + B.r * wb + C.r * wc + D.r * wd);
                    g += shade * (A.g * wa + B.g * wb + C.g * wc + D.g * wd);
                    b += shade * (A.b * wa + B.b * wb + C.b * wc + D.b * wd);
                }
            if (!hit) { bits[size_t(y) * cx + x] = 0; continue; }
            float k = 1.f / hit;
            bits[size_t(y) * cx + x] = pack(r * k, g * k, b * k, float(hit) / (ss * ss));
        }
    return bmp;
}

// ---------------------------------------------------------------- COM

class Provider : public IInitializeWithStream, public IThumbnailProvider {
public:
    Provider() { ++g_refs; }
    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        static const QITAB tab[] = {QITABENT(Provider, IInitializeWithStream),
                                    QITABENT(Provider, IThumbnailProvider), {0}};
        return QISearch(this, tab, id, out);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    IFACEMETHODIMP_(ULONG) Release() override {
        long n = --refs;
        if (!n) delete this;
        return n;
    }
    IFACEMETHODIMP Initialize(IStream* s, DWORD) override {
        if (!s) return E_POINTER;
        if (stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        stream = s;
        stream->AddRef();
        return S_OK;
    }
    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* bmp, WTS_ALPHATYPE* alpha) override {
        if (!bmp || !alpha) return E_POINTER;
        *bmp = nullptr;
        if (!stream) return E_UNEXPECTED;
        try {
            int size = int(std::min(2048u, std::max(16u, cx)));
            Image img = loadImage(stream, Limits{size > 512 ? 2048 : 1024, size});
            *bmp = img.sphere ? drawSphere(img, size) : drawFlat(img);
            *alpha = WTSAT_ARGB;
            return *bmp ? S_OK : E_OUTOFMEMORY;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
    }
private:
    ~Provider() { if (stream) stream->Release(); --g_refs; }
    std::atomic<long> refs{1};
    ::IStream* stream = nullptr;
};

class Factory : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID id, void** out) override {
        static const QITAB tab[] = {QITABENT(Factory, IClassFactory), {0}};
        return QISearch(this, tab, id, out);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { ++g_refs; return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { --g_refs; return 1; }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Provider* p = new (std::nothrow) Provider;
        if (!p) return E_OUTOFMEMORY;
        HRESULT hr = p->QueryInterface(id, out);
        p->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override { lock ? ++g_refs : --g_refs; return S_OK; }
};
static Factory g_factory;

STDAPI DllGetClassObject(REFCLSID c, REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return c == CLSID_HdriOrb ? g_factory.QueryInterface(id, out) : CLASS_E_CLASSNOTAVAILABLE;
}
STDAPI DllCanUnloadNow() { return g_refs == 0 ? S_OK : S_FALSE; }

BOOL APIENTRY DllMain(HINSTANCE inst, DWORD why, void*) {
    if (why == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(inst);
    return TRUE;
}
