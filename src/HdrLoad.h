// Shared by the thumbnail DLL and the viewer: .hdr/.exr decoding with on-the-fly downsampling.
#pragma once
#include <windows.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <ImfChannelList.h>
#include <ImfHeader.h>
#include <ImfIO.h>
#include <ImfRgbaFile.h>
#include <ImfTileDescription.h>
#include <ImfThreading.h>

static const int kMaxDim = 65536;
static const float kMaxVal = 65504.f;

// ---------------------------------------------------------------- image accumulator

struct Pix { float r, g, b, a; };

// Size limits for the decoded image: panorama width, longest side of anything else.
struct Limits { int sphereW, flatMax; };

struct Image {
    int w = 0, h = 0;
    int srcW = 0, srcH = 0;
    bool sphere = false;
    std::vector<Pix> px;
};

// Box-downsamples rows as they are decoded, so the full image is never held in memory.
class Reducer {
public:
    Reducer(int srcW, int srcH, Limits lim) : W(srcW), H(srcH) {
        if (W < 1 || H < 1 || W > kMaxDim || H > kMaxDim) throw std::runtime_error("size");
        img.srcW = W; img.srcH = H;
        double ar = double(W) / H;
        img.sphere = ar > 1.98 && ar < 2.02 && W >= 64;
        if (img.sphere) {
            img.w = std::min(W, lim.sphereW);
            img.h = std::min(H, std::max(1, img.w / 2));
        } else {
            double s = std::min(1.0, double(lim.flatMax) / std::max(W, H));
            img.w = std::max(1, std::min(W, int(W * s + .5)));
            img.h = std::max(1, std::min(H, int(H * s + .5)));
        }
        img.px.assign(size_t(img.w) * img.h, Pix{0, 0, 0, 0});
        rows.assign(img.h, 0);
        cols.assign(img.w, 0);
        xmap.resize(W);
        for (int x = 0; x < W; ++x) { xmap[x] = int(int64_t(x) * img.w / W); cols[xmap[x]]++; }
    }
    Pix* row(int y) {
        int d = int(int64_t(y) * img.h / H);
        rows[d]++;
        return &img.px[size_t(d) * img.w];
    }
    const int* xm() const { return xmap.data(); }
    Image finish() {
        for (int y = 0; y < img.h; ++y)
            for (int x = 0; x < img.w; ++x) {
                Pix& p = img.px[size_t(y) * img.w + x];
                float n = float(rows[y]) * cols[x];
                float k = n > 0 ? 1.f / n : 0.f;
                p.r *= k; p.g *= k; p.b *= k; p.a *= k;
            }
        return std::move(img);
    }
private:
    int W, H;
    Image img;
    std::vector<int> rows, cols, xmap;
};

// ---------------------------------------------------------------- Radiance .hdr

class Reader {
public:
    explicit Reader(IStream* s) : st(s), buf(1 << 20) {}
    int get() {
        if (pos == len && !fill()) throw std::runtime_error("eof");
        return buf[pos++];
    }
    void read(BYTE* d, size_t n) {
        while (n) {
            if (pos == len && !fill()) throw std::runtime_error("eof");
            size_t k = std::min(n, len - pos);
            memcpy(d, &buf[pos], k);
            pos += k; d += k; n -= k;
        }
    }
    std::string line() {
        std::string s;
        for (int c; (c = get()) != '\n';) {
            if (s.size() > 65536) throw std::runtime_error("header");
            s.push_back(char(c));
        }
        if (!s.empty() && s.back() == '\r') s.pop_back();
        return s;
    }
private:
    bool fill() {
        ULONG n = 0;
        if (FAILED(st->Read(buf.data(), ULONG(buf.size()), &n))) n = 0;
        pos = 0; len = n;
        return n > 0;
    }
    IStream* st;
    std::vector<BYTE> buf;
    size_t pos = 0, len = 0;
};

static Image loadHdr(IStream* stream, Limits lim) {
    Reader in(stream);
    if (in.line().compare(0, 2, "#?") != 0) throw std::runtime_error("magic");
    bool xyz = false;
    for (int i = 0;; ++i) {
        std::string s = in.line();
        if (s.empty()) break;
        if (s.find("rle_xyze") != std::string::npos) xyz = true;
        if (i > 10000) throw std::runtime_error("header");
    }
    char sy, sx;
    int W = 0, H = 0;
    if (sscanf_s(in.line().c_str(), "%cY %d %cX %d", &sy, 1, &H, &sx, 1, &W) != 4)
        throw std::runtime_error("orientation");
    Reducer red(W, H, lim);
    float scale[256];
    scale[0] = 0;
    for (int e = 1; e < 256; ++e) scale[e] = float(std::ldexp(1.0, e - 136));

    std::vector<BYTE> pl(size_t(W) * 4);  // planar R,G,B,E
    BYTE *R = &pl[0], *G = R + W, *B = G + W, *E = B + W;
    const int* xm = red.xm();
    for (int y = 0; y < H; ++y) {
        BYTE q[4];
        in.read(q, 4);
        if (W >= 8 && W < 32768 && q[0] == 2 && q[1] == 2 && !(q[2] & 0x80)) {
            if (((q[2] << 8) | q[3]) != W) throw std::runtime_error("scanline");
            for (int c = 0; c < 4; ++c) {
                BYTE* d = &pl[size_t(c) * W];
                for (int x = 0; x < W;) {
                    int n = in.get();
                    if (n > 128) {
                        n -= 128;
                        if (x + n > W) throw std::runtime_error("rle");
                        memset(d + x, in.get(), n);
                    } else {
                        if (n == 0 || x + n > W) throw std::runtime_error("rle");
                        in.read(d + x, n);
                    }
                    x += n;
                }
            }
        } else {  // flat pixels or old-style run lengths
            int shift = 0;
            for (int x = 0;;) {
                if (q[0] == 1 && q[1] == 1 && q[2] == 1 && x > 0) {
                    int n = shift < 24 ? int(q[3]) << shift : 0;
                    if (n < 0 || n > W - x) throw std::runtime_error("rle");
                    for (; n > 0; --n, ++x) { R[x] = R[x-1]; G[x] = G[x-1]; B[x] = B[x-1]; E[x] = E[x-1]; }
                    shift += 8;
                } else {
                    R[x] = q[0]; G[x] = q[1]; B[x] = q[2]; E[x] = q[3];
                    ++x;
                    shift = 0;
                }
                if (x >= W) break;
                in.read(q, 4);
            }
        }
        Pix* o = red.row(sy == '+' ? H - 1 - y : y);
        for (int x = 0; x < W; ++x) {
            Pix& p = o[xm[sx == '-' ? W - 1 - x : x]];
            float k = scale[E[x]];
            p.r += std::min(R[x] * k, kMaxVal);
            p.g += std::min(G[x] * k, kMaxVal);
            p.b += std::min(B[x] * k, kMaxVal);
            p.a += 1.f;
        }
    }
    Image img = red.finish();
    if (xyz)
        for (Pix& p : img.px) {
            float X = p.r, Y = p.g, Z = p.b;
            p.r = std::max(0.f, 3.2406f * X - 1.5372f * Y - 0.4986f * Z);
            p.g = std::max(0.f, -0.9689f * X + 1.8758f * Y + 0.0415f * Z);
            p.b = std::max(0.f, 0.0557f * X - 0.2040f * Y + 1.0570f * Z);
        }
    return img;
}

// ---------------------------------------------------------------- OpenEXR .exr

class MemStream : public Imf::IStream {
public:
    explicit MemStream(std::vector<char>& d) : Imf::IStream("stream"), data(d) {}
    bool isMemoryMapped() const override { return true; }
    char* readMemoryMapped(int n) override {
        need(n);
        char* p = &data[size_t(pos)];
        pos += n;
        return p;
    }
    bool read(char c[], int n) override {
        need(n);
        memcpy(c, data.data() + pos, n);
        pos += n;
        return pos < data.size();
    }
    uint64_t tellg() override { return pos; }
    void seekg(uint64_t p) override { pos = p; }
    int64_t size() override { return int64_t(data.size()); }
    bool isStatelessRead() const override { return true; }
    int64_t read(void* b, uint64_t sz, uint64_t off) override {
        if (off >= data.size()) return 0;
        sz = std::min<uint64_t>(sz, data.size() - off);
        memcpy(b, data.data() + off, size_t(sz));
        return int64_t(sz);
    }
private:
    void need(int n) const {
        if (n <= 0 || pos > data.size() || uint64_t(n) > data.size() - pos)
            throw std::runtime_error("eof");
    }
    std::vector<char>& data;
    uint64_t pos = 0;
};

static float clean(float v) {
    if (!(v > 0)) return 0;  // also catches NaN
    return std::min(v, kMaxVal);
}

static Image decodeExr(std::vector<char>& data, Limits lim) {
    // Checked by the library while it parses the header, before it allocates anything.
    Imf::Header::setMaxImageSize(kMaxDim, kMaxDim);
    Imf::Header::setMaxTileSize(kMaxDim, kMaxDim);
    MemStream ms(data);
    Imf::RgbaInputFile f(ms);
    // Multi-layer renders (Blender etc.) have no plain R/G/B: use the first layer that has them.
    const Imf::ChannelList& cl = f.header().channels();
    if (!cl.findChannel("R") && !cl.findChannel("G") && !cl.findChannel("B") && !cl.findChannel("Y")) {
        std::string layer;
        for (auto i = cl.begin(); i != cl.end() && layer.empty(); ++i) {
            std::string n = i.name();
            if (n.size() > 2 && n.compare(n.size() - 2, 2, ".R") == 0) layer = n.substr(0, n.size() - 2);
        }
        if (layer.empty()) throw std::runtime_error("no colour channels");
        f.setLayerName(layer);
    }
    const auto dw = f.dataWindow();
    const int64_t W = int64_t(dw.max.x) - dw.min.x + 1, H = int64_t(dw.max.y) - dw.min.y + 1;
    if (W < 1 || H < 1 || W > kMaxDim || H > kMaxDim) throw std::runtime_error("size");
    // Tiled files are decoded one full-width row of tiles at a time: refuse absurd tile heights.
    if (f.header().hasTileDescription() && int64_t(f.header().tileDescription().ySize) * W > (64ll << 20))
        throw std::runtime_error("tile size");
    Reducer red(int(W), int(H), lim);
    const int* xm = red.xm();
    const int strip = 256;
    std::vector<Imf::Rgba> tmp(size_t(W) * std::min<int64_t>(strip, H));
    for (int y0 = 0; y0 < H; y0 += strip) {
        int n = int(std::min<int64_t>(strip, H - y0));
        f.setFrameBuffer(tmp.data() - dw.min.x - (int64_t(dw.min.y) + y0) * W, 1, size_t(W));
        f.readPixels(dw.min.y + y0, dw.min.y + y0 + n - 1);
        for (int j = 0; j < n; ++j) {
            Pix* o = red.row(y0 + j);
            const Imf::Rgba* s = &tmp[size_t(j) * W];
            for (int x = 0; x < W; ++x) {
                Pix& p = o[xm[x]];
                p.r += clean(s[x].r);
                p.g += clean(s[x].g);
                p.b += clean(s[x].b);
                p.a += std::min(1.f, clean(s[x].a));
            }
        }
    }
    return red.finish();
}

static std::mutex g_exrLock;

static Image loadExr(IStream* stream, Limits lim) {
    STATSTG st = {};
    if (FAILED(stream->Stat(&st, STATFLAG_NONAME)) || st.cbSize.QuadPart > (2ull << 30))
        throw std::runtime_error("size");
    std::vector<char> data(size_t(st.cbSize.QuadPart));
    for (size_t off = 0; off < data.size();) {
        ULONG n = 0, want = ULONG(std::min<size_t>(data.size() - off, 8u << 20));
        if (FAILED(stream->Read(&data[off], want, &n)) || n == 0) throw std::runtime_error("read");
        off += n;
    }
    // Workers are joined before returning, so none is alive if the DLL gets unloaded.
    std::lock_guard<std::mutex> lk(g_exrLock);
    struct Pool {
        Pool() { Imf::setGlobalThreadCount(std::max(1, std::min(8, int(std::thread::hardware_concurrency()) / 2))); }
        ~Pool() { try { Imf::setGlobalThreadCount(0); } catch (...) {} }
    } pool;
    return decodeExr(data, lim);
}

static Image loadImage(IStream* stream, Limits lim) {
    BYTE magic[4] = {};
    ULONG n = 0;
    LARGE_INTEGER zero = {};
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    if (FAILED(stream->Read(magic, 4, &n)) || n != 4) throw std::runtime_error("read");
    if (FAILED(stream->Seek(zero, STREAM_SEEK_SET, nullptr))) throw std::runtime_error("seek");
    static const BYTE exr[4] = {0x76, 0x2f, 0x31, 0x01};
    return memcmp(magic, exr, 4) == 0 ? loadExr(stream, lim) : loadHdr(stream, lim);
}

// ---------------------------------------------------------------- exposure

static float lum(const Pix& p) { return .2126f * p.r + .7152f * p.g + .0722f * p.b; }

// Partial auto-exposure: brings every image into range but keeps night scenes darker than day ones.
static float exposure(const Image& m) {
    double sum = 0, wt = 0;
    const int step = std::max(1, m.w / 1024);
    for (int y = 0; y < m.h; y += step) {
        double w = m.sphere ? std::sin(3.14159265358979 * (y + .5) / m.h) : 1.0;
        for (int x = 0; x < m.w; x += step) {
            float l = lum(m.px[size_t(y) * m.w + x]);
            if (l <= 1e-6f) continue;
            sum += w * std::log(double(l));
            wt += w;
        }
    }
    if (wt <= 0) return 1;
    double avg = std::exp(sum / wt);
    double key = 0.20 * std::min(1.3, std::max(0.35, std::pow(avg / 0.18, 0.2)));
    return float(key / avg);
}
