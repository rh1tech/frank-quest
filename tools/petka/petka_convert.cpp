/*
 * FRANK Quest - Red Comrades Save the Galaxy (petka1) for the RP2350
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The PC game's data into what the board can show: 8 bits per pixel, one
 * palette per background, the animations cut to what is drawn in them, the
 * sound in IMA ADPCM. tools/petka/convert.sh runs it.
 *
 *   petka_convert OUT_DIR DIR...     the .STR stores found in DIRs -> *.pk
 *   petka_convert -v OUT.avi IN.avi [FPS]   a video (needs ffmpeg)
 *
 * A .pk: "FQPK", u32 count, {u32 hash, u32 offset, u32 size} sorted by hash
 * (FNV-1a of the upper-case name with '\'), the files. The formats of the
 * files that change are in src/engines/petka/flc.cpp (sprites) and
 * q_manager.cpp (backgrounds).
 */
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
typedef std::vector<uint8_t> Bytes;
typedef std::string Str;

static uint16_t r16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t r32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void w8(Bytes &b, int v) { b.push_back((uint8_t)v); }
static void w16(Bytes &b, int v) { w8(b, v); w8(b, v >> 8); }
static void w32(Bytes &b, uint32_t v) { w16(b, (int)(v & 0xFFFF)); w16(b, (int)(v >> 16)); }
static void wtag(Bytes &b, const char *t) { b.insert(b.end(), t, t + 4); }

[[noreturn]] static void die(const Str &s) { fprintf(stderr, "petka_convert: %s\n", s.c_str()); exit(1); }

/* names: upper case (ASCII only: the names are), backslashes */
static Str norm(Str s) {
    for (char &c : s) {
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c == '/') c = '\\';
    }
    return s;
}
static uint32_t fnv(const Str &s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) h = (h ^ c) * 16777619u;
    return h;
}
static Str ext(const Str &s) {
    const size_t p = s.rfind('.');
    return p == Str::npos ? "" : s.substr(p + 1);
}
static Str withExt(const Str &s, const char *e) { return s.substr(0, s.rfind('.') + 1) + e; }

static void parallel(size_t n, const std::function<void(size_t)> &f) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> t;
    unsigned c = std::max(1u, std::thread::hardware_concurrency());
    if (c > 2) c -= 2;   // the machine stays usable
    for (unsigned i = 0; i < c; i++)
        t.emplace_back([&] { for (size_t k; (k = next++) < n;) f(k); });
    for (auto &x : t) x.join();
}

/* ---- the game's stores ---- */

struct Span { const uint8_t *p = nullptr; size_t n = 0; explicit operator bool() const { return p; } };

struct Store {
    Str name;
    std::vector<std::pair<Str, Span>> files;
};

static bool openStore(const fs::path &path, Store &s) {
    const int fd = open(path.c_str(), O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size < 12) return false;
    const uint8_t *m = (const uint8_t *)mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (m == MAP_FAILED || memcmp(m, "StOR", 4)) return false;
    const size_t size = st.st_size, t = r32(m + 4);
    if (t + 4 > size) die(path.string() + ": cut short");
    const uint32_t n = r32(m + t);
    if (t + 4 + 12ull * n > size) die(path.string() + ": broken table");
    const char *names = (const char *)m + t + 4 + 12 * n, *end = (const char *)m + size;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t o = r32(m + t + 8 + 12 * i), z = r32(m + t + 12 + 12 * i);
        const size_t len = strnlen(names, end - names);
        if ((uint64_t)o + z > size) die(path.string() + ": a file past the end");
        s.files.push_back({norm(Str(names, len)), {m + o, z}});
        names += std::min<size_t>(len + 1, end - names);
    }
    s.name = norm(path.filename().string());
    return true;
}

/* ---- colours ---- */

struct Rgb { uint8_t r, g, b; };
typedef std::vector<float> Hist;   // 65536 bins of RGB565, weights
static int c565(int r, int g, int b) { return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; }
static Rgb un565(int c) {
    const int r = c >> 11, g = c >> 5 & 63, b = c & 31;
    return {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 2 | g >> 4), (uint8_t)(b << 3 | b >> 2)};
}
static float dist(float r, float g, float b, const float *q) {   // the eye's weights, roughly
    const float dr = r - q[0], dg = g - q[1], db = b - q[2];
    return dr * dr * 0.9f + dg * dg * 1.5f + db * db * 0.6f;
}

/* fixed entries: 0 is transparent in the sprites (black here), then the
 * texts' colours */
static const Rgb kFixed[] = {{0, 0, 0}, {255, 255, 255}, {0xC0, 0xFF, 0xFF}, {10, 10, 10}};
static const int kNFixed = 4;

/* median cut, then k-means */
static void makePalette(const Hist &h, uint8_t *pal, int want = 256) {
    struct Bin { float c[3], w; };
    std::vector<Bin> bins;
    for (int i = 0; i < 65536; i++)
        if (h[i] > 0) {
            const Rgb c = un565(i);
            bins.push_back({{(float)c.r, (float)c.g, (float)c.b}, h[i]});
        }
    struct Box { size_t a, b; double score; int axis; };
    auto measure = [&](size_t a, size_t b) {
        double w = 0, m[3] = {}, v[3] = {};
        for (size_t i = a; i < b; i++) {
            w += bins[i].w;
            for (int k = 0; k < 3; k++) m[k] += (double)bins[i].w * bins[i].c[k];
        }
        for (int k = 0; k < 3; k++) m[k] /= w;
        for (size_t i = a; i < b; i++)
            for (int k = 0; k < 3; k++) v[k] += bins[i].w * (bins[i].c[k] - m[k]) * (bins[i].c[k] - m[k]);
        const int ax = v[1] >= v[0] && v[1] >= v[2] ? 1 : v[0] >= v[2] ? 0 : 2;
        return Box{a, b, b - a > 1 ? v[ax] : 0, ax};
    };
    std::vector<Box> boxes;
    if (!bins.empty()) boxes.push_back(measure(0, bins.size()));
    while ((int)boxes.size() < want - kNFixed && !boxes.empty()) {
        size_t m = 0;
        for (size_t i = 1; i < boxes.size(); i++) if (boxes[i].score > boxes[m].score) m = i;
        const Box x = boxes[m];
        if (x.score <= 0) break;
        std::sort(bins.begin() + x.a, bins.begin() + x.b, [&](const Bin &p, const Bin &q) { return p.c[x.axis] < q.c[x.axis]; });
        double tot = 0, mean = 0;
        for (size_t i = x.a; i < x.b; i++) { tot += bins[i].w; mean += (double)bins[i].w * bins[i].c[x.axis]; }
        mean /= tot;
        size_t c = x.a + 1;
        while (c < x.b - 1 && bins[c].c[x.axis] <= mean) c++;
        boxes[m] = measure(x.a, c);
        boxes.push_back(measure(c, x.b));
    }
    float p[256][3] = {};
    int n = 0;
    for (; n < kNFixed; n++) { p[n][0] = kFixed[n].r; p[n][1] = kFixed[n].g; p[n][2] = kFixed[n].b; }
    for (const Box &x : boxes) {
        double w = 0, m[3] = {};
        for (size_t i = x.a; i < x.b; i++) { w += bins[i].w; for (int k = 0; k < 3; k++) m[k] += (double)bins[i].w * bins[i].c[k]; }
        for (int k = 0; k < 3; k++) p[n][k] = (float)(m[k] / w);
        n++;
    }
    for (int it = 0; it < 6; it++) {
        std::vector<double> s(n * 4);
        for (const Bin &b : bins) {
            int best = 0; float bd = 1e30f;
            for (int i = 0; i < n; i++) { const float d = dist(b.c[0], b.c[1], b.c[2], p[i]); if (d < bd) { bd = d; best = i; } }
            for (int k = 0; k < 3; k++) s[best * 4 + k] += (double)b.w * b.c[k];
            s[best * 4 + 3] += b.w;
        }
        for (int i = kNFixed; i < n; i++)
            if (s[i * 4 + 3] > 0) for (int k = 0; k < 3; k++) p[i][k] = (float)(s[i * 4 + k] / s[i * 4 + 3]);
    }
    memset(pal, 0, 768);
    for (int i = 0; i < n; i++) for (int k = 0; k < 3; k++) pal[i * 3 + k] = (uint8_t)std::lround(std::clamp(p[i][k], 0.f, 255.f));
}

struct Nearest {   // 32x32x32
    std::vector<uint8_t> t;
    explicit Nearest(const uint8_t *pal) : t(32768) {
        float p[256][3];
        for (int i = 0; i < 256; i++) for (int k = 0; k < 3; k++) p[i][k] = pal[i * 3 + k];
        for (int c = 0; c < 32768; c++) {
            const float r = (float)((c >> 10) * 255 / 31), g = (float)((c >> 5 & 31) * 255 / 31), b = (float)((c & 31) * 255 / 31);
            int best = 0; float bd = 1e30f;
            for (int i = 0; i < 256; i++) { const float d = dist(r, g, b, p[i]); if (d < bd) { bd = d; best = i; } }
            t[c] = (uint8_t)best;
        }
    }
    int at(int r, int g, int b) const { return t[(r >> 3) << 10 | (g >> 3) << 5 | b >> 3]; }
};

/* ---- the animations ---- */

struct Flic {
    int frames = 0, w = 0, h = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // what is ever drawn
    float hist[256] = {};                 // pixels of each colour, a frame's worth
    uint8_t pal[768] = {};
    Bytes out;
    bool ok = false;
};

class FlcReader {
public:
    Span d; int frames, w, h, delay; size_t pos; bool ended = false;
    std::vector<uint8_t> px; uint8_t pal[768] = {}; bool palChanged = false;
    explicit FlcReader(Span s) : d(s) {
        frames = r16(d.p + 6); w = r16(d.p + 8); h = r16(d.p + 10); delay = (int)r32(d.p + 16);
        pos = r32(d.p + 80);
        if (!pos || pos > d.n) pos = 128;
        px.assign((size_t)w * h, 0);
    }
    /* the engine's own way through the broken files: a byte on until a frame */
    bool next() {
        palChanged = false;
        for (;;) {
            if (pos + 16 > d.n) { ended = true; return false; }
            const int t = r16(d.p + pos + 4);
            if (t == 0xF1FA) break;
            pos += t == 0xAF12 ? 0x80 : 1;
        }
        const int chunks = r16(d.p + pos + 6), nd = r16(d.p + pos + 8);
        if (nd > 0) delay = nd;
        pos += 16;
        for (int c = 0; c < chunks && pos + 6 <= d.n; c++) {
            const uint32_t z = r32(d.p + pos); const int t = r16(d.p + pos + 4);
            const uint8_t *q = d.p + pos + 6, *e = d.p + std::min(d.n, pos + std::max<size_t>(z, 6));
            if (t == 4) palette(q, e);
            else if (t == 7) delta(q, e);
            else if (t == 13) std::fill(px.begin(), px.end(), 0);
            else if (t == 15) brun(q, e);
            else if (t == 16) memcpy(px.data(), q, std::min<size_t>(px.size(), e - q));
            pos += std::max<uint32_t>(z, 6);
        }
        return true;
    }
private:
    void palette(const uint8_t *q, const uint8_t *e) {
        uint8_t old[768]; memcpy(old, pal, 768);
        int n = r16(q), i = 0; q += 2;
        while (n-- && q + 2 <= e) {
            i += *q++; int m = *q++; if (!m) m = 256;
            for (; m-- && q + 3 <= e; i++, q += 3) if (i < 256) memcpy(pal + i * 3, q, 3);
        }
        palChanged = memcmp(old, pal, 768) != 0;
    }
    void brun(const uint8_t *q, const uint8_t *e) {
        size_t o = 0;
        while (o < px.size() && q < e) {
            int k = *q++;
            while (k-- && q < e) {
                int v = (int8_t)*q++;
                if (v > 0) { if (q >= e) return; const uint8_t c = *q++; while (v--) if (o < px.size()) px[o++] = c; }
                else for (v = -v; v-- && q < e; q++) if (o < px.size()) px[o++] = *q;
            }
        }
    }
    void put(int x, int y, uint8_t c) { if (x >= 0 && x < w && y >= 0 && y < h) px[(size_t)y * w + x] = c; }
    void delta(const uint8_t *q, const uint8_t *e) {
        int lines = r16(q), y = 0; q += 2;
        while (lines--) {
            int packets = 0;
            for (;;) {
                if (q + 2 > e) return;
                const int op = r16(q); q += 2;
                if ((op >> 14) == 0) { packets = op; break; }
                if ((op >> 14) == 2) put(w - 1, y, (uint8_t)op);
                if ((op >> 14) == 3) y += -(int16_t)op;
            }
            int x = 0;
            while (packets--) {
                if (q + 2 > e) return;
                x += *q++; int n = (int8_t)*q++;
                if (n > 0) for (n *= 2; n-- && q < e;) put(x++, y, *q++);
                else if (q + 2 <= e) { for (n = -n; n--; x += 2) { put(x, y, q[0]); put(x + 1, y, q[1]); } q += 2; }
            }
            y++;
        }
    }
};

/* one frame against the one before: 00nnnnnn skip n+1, 3F lo hi skip that
 * many, 01nnnnnn c run of n+3, 1nnnnnnn n+1 bytes as they are */
static void encodeFrame(Bytes &o, const uint8_t *cur, const uint8_t *old, size_t n) {
    size_t i = 0;
    while (i < n) {
        size_t s = i;
        while (s < n && cur[s] == old[s]) s++;
        if (s == n) return;
        for (size_t k = s - i; k;) {
            if (k <= 63) { w8(o, (int)k - 1); k = 0; }
            else { const size_t m = std::min<size_t>(k, 65535); w8(o, 0x3F); w16(o, (int)m); k -= m; }
        }
        i = s;
        size_t lit = i;
        auto flush = [&] { while (lit < i) { const size_t m = std::min<size_t>(128, i - lit); w8(o, 0x80 | (int)(m - 1)); o.insert(o.end(), cur + lit, cur + lit + m); lit += m; } };
        while (i < n) {
            size_t e = i;
            while (e < n && cur[e] == old[e] && e - i < 4) e++;
            if (e - i >= 4 || e == n) break;
            size_t r = i;
            while (r < n && cur[r] == cur[i] && r - i < 66) r++;
            if (r - i >= 4) { flush(); w8(o, 0x40 | (int)(r - i - 3)); w8(o, cur[i]); i = r; lit = i; }
            else i++;
        }
        flush();
    }
}

static std::atomic<int> s_palFlics{0}, s_lossyFlics{0}, s_shortFlics{0};

static void convertFlic(Flic &f, Span flc, Span msk) {
    if (!flc || flc.n < 144 || r16(flc.p + 4) != 0xAF12) return;
    FlcReader a(flc);
    f.frames = a.frames; f.w = a.w; f.h = a.h;
    if (!f.frames || !f.w || !f.h) return;
    f.x0 = f.w; f.y0 = f.h; f.x1 = f.y1 = 0;
    // every palette the frames use; index 0 (and what looks the same) is transparent
    std::map<int, int> merged;   // 24-bit colour -> entry, when the palette changes on the way
    std::vector<double> all(256);
    bool changes = false;
    std::vector<uint8_t> dl;
    int got = 0;
    for (int i = 0; i < f.frames && a.next(); i++, got++) {
        if (a.palChanged && i) changes = true;
        if (!i) memcpy(f.pal, a.pal, 768);
    }
    if (!got) return;
    if (got < f.frames) s_shortFlics++;
    auto isClear = [](const uint8_t *p, int c) { return c565(p[c * 3], p[c * 3 + 1], p[c * 3 + 2]) == c565(p[0], p[1], p[2]); };
    if (changes) {
        s_palFlics++;
        memset(f.pal, 0, 768);
    }
    // the second pass: the frames, their colours in f.pal
    std::vector<std::vector<uint8_t>> none;
    FlcReader b(flc);
    std::vector<uint8_t> img((size_t)f.w * f.h);
    uint8_t map[256];
    auto remap = [&](bool first) {
        if (changes || first)
            for (int c = 0; c < 256; c++) {
                if (isClear(b.pal, c)) { map[c] = 0; continue; }
                if (!changes) { map[c] = (uint8_t)c; continue; }
                map[c] = 255;   // set when it is met
            }
    };
    auto entry = [&](int c) -> uint8_t {   // changes: an entry for this colour
        const uint8_t *q = b.pal + c * 3;
        const int key = q[0] << 16 | q[1] << 8 | q[2];
        auto it = merged.find(key);
        if (it != merged.end()) return (uint8_t)it->second;
        if (merged.size() < 254) {
            const int n = (int)merged.size() + 1;
            memcpy(f.pal + n * 3, q, 3);
            merged[key] = n;
            return (uint8_t)n;
        }
        s_lossyFlics++;
        int best = 1, bd = 1 << 30;
        for (int i = 1; i < 255; i++) {
            const int dr = f.pal[i * 3] - q[0], dg = f.pal[i * 3 + 1] - q[1], db = f.pal[i * 3 + 2] - q[2], d = dr * dr + dg * dg + db * db;
            if (d < bd) { bd = d; best = i; }
        }
        merged[key] = best;
        return (uint8_t)best;
    };
    auto frameInto = [&](std::vector<uint8_t> &out) {
        if (b.palChanged) remap(true);
        for (size_t i = 0; i < out.size(); i++) {
            const int c = b.px[i];
            if (changes && map[c] == 255) map[c] = entry(c);
            out[i] = map[c];
        }
    };
    remap(true);
    for (int i = 0; i < got; i++) {   // the box, the colours
        b.next();
        frameInto(img);
        for (int y = 0; y < f.h; y++) {
            const uint8_t *r = &img[(size_t)y * f.w];
            int l = 0, e = f.w;
            while (l < e && !r[l]) l++;
            if (l == e) continue;
            while (!r[e - 1]) e--;
            f.x0 = std::min(f.x0, l); f.x1 = std::max(f.x1, e);
            f.y0 = std::min(f.y0, y); f.y1 = std::max(f.y1, y + 1);
            for (int x = l; x < e; x++) if (r[x]) all[r[x]]++;
        }
        dl.push_back((uint8_t)b.delay); dl.push_back((uint8_t)(b.delay >> 8));
    }
    if (f.x1 <= f.x0) f.x0 = f.y0 = 0, f.x1 = f.y1 = 1;   // nothing is ever drawn
    for (int c = 0; c < 256; c++) f.hist[c] = (float)(all[c] / got);
    // the mask file: what to redraw for each frame, and the bounds
    std::vector<Bytes> rects(f.frames);
    int bd[4] = {0, 0, 0, 0};
    if (msk) {
        size_t o = 0;
        bool good = true;
        for (int i = 0; i < f.frames && good; i++) {
            if (o + 4 > msk.n) { good = false; break; }
            const uint32_t n = r32(msk.p + o); o += 4;
            if (o + 8ull * n > msk.n) { good = false; break; }
            rects[i].assign(msk.p + o, msk.p + o + 8 * n); o += 8 * n;
        }
        o += 4 * f.frames;
        if (good && o + 16 <= msk.n) {
            for (int k = 0; k < 4; k++) bd[k] = (int16_t)r32(msk.p + o + 4 * k);
            if (f.w <= bd[2]) bd[2] = f.w - 1;      // as the engine's loadMsk()
            if (f.h <= bd[3]) bd[3] = f.h - 1;
            if (bd[0] > bd[2]) std::swap(bd[0], bd[2]);
            if (bd[1] > bd[3]) std::swap(bd[1], bd[3]);
            bd[0] = std::max(bd[0], 0); bd[1] = std::max(bd[1], 0); bd[3] = std::min(bd[3], 479);
            bd[2]++; bd[3]++;
        } else { bd[2] = f.w; bd[3] = f.h; }
    }
    // the frames
    const int cw = f.x1 - f.x0, ch = f.y1 - f.y0;
    std::vector<uint8_t> cur((size_t)cw * ch), old((size_t)cw * ch, 0);
    FlcReader fresh(flc);
    b = fresh;
    remap(true);
    Bytes data; std::vector<uint32_t> off; uint32_t most = 0;
    for (int i = 0; i < f.frames; i++) {
        off.push_back((uint32_t)data.size());
        if (i < got) {
            b.next();
            frameInto(img);
            for (int y = 0; y < ch; y++) memcpy(&cur[(size_t)y * cw], &img[(size_t)(y + f.y0) * f.w + f.x0], cw);
            encodeFrame(data, cur.data(), old.data(), cur.size());
            old = cur;
        } else { dl.push_back(dl[dl.size() - 2]); dl.push_back(dl[dl.size() - 2]); }
        most = std::max<uint32_t>(most, (uint32_t)data.size() - off.back());
    }
    off.push_back((uint32_t)data.size());
    Bytes &o = f.out;
    wtag(o, "PSP1");
    for (int v : {f.frames, f.w, f.h, f.x0, f.y0, cw, ch, msk ? 1 : 0}) w16(o, v);
    for (int v : bd) w16(o, v);
    w32(o, most);
    o.insert(o.end(), f.pal, f.pal + 768);
    for (uint32_t v : off) w32(o, v);
    o.insert(o.end(), dl.begin(), dl.end());
    for (auto &r : rects) w16(o, (int)(r.size() / 8));
    for (auto &r : rects) o.insert(o.end(), r.begin(), r.end());
    o.insert(o.end(), data.begin(), data.end());
    f.ok = true;
}

/* ---- the backgrounds ---- */

struct Image { int w = 0, h = 0; std::vector<Rgb> px; };

static bool loadBmp(Span d, Image &im) {
    if (!d || d.n < 62 || d.p[0] != 'B' || d.p[1] != 'M') return false;
    const int w = (int)r32(d.p + 18), h = std::abs((int)r32(d.p + 22)), bpp = r16(d.p + 28);
    if (w < 1 || h < 1 || w > 4096 || h > 2048) return false;
    im.w = w; im.h = h;
    im.px.assign((size_t)w * h, Rgb{0, 0, 0});
    auto row = [&](int y) { return &im.px[(size_t)(h - 1 - y) * w]; };
    if (bpp == 16) {   // the game's own: RGB565 with the bytes and the fields turned round, 62 bytes in
        // It was packed from a 24-bit BMP, three bytes into two, straight through: the bytes that
        // fill a row up to a multiple of 4 as well. In a picture of an odd width (the fountain and
        // the restaurant, 1349) the colours change places from row to row, and the rows shift.
        const size_t st = ((size_t)w * 3 + 3) & ~(size_t)3;
        auto byteAt = [&](size_t k) -> uint8_t {     // of the 24-bit picture: blue, green, red
            const size_t o = 62 + 2 * (k / 3);
            if (o + 2 > d.n) return 0;
            const int v = d.p[o] << 8 | d.p[o + 1], r = v & 31, g = v >> 5 & 63, b = v >> 11;
            return (uint8_t)(k % 3 == 0 ? b << 3 | b >> 2 : k % 3 == 1 ? g << 2 | g >> 4 : r << 3 | r >> 2);
        };
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const size_t k = st * y + 3 * (size_t)x;
                row(y)[x] = {byteAt(k + 2), byteAt(k + 1), byteAt(k)};
            }
    } else if (bpp == 8 || bpp == 24) {
        const uint32_t o = r32(d.p + 10); const uint8_t *pal = d.p + 14 + r32(d.p + 14);
        const size_t st = ((size_t)w * bpp / 8 + 3) & ~(size_t)3;
        for (int y = 0; y < h; y++) {
            if (o + st * (y + 1) > d.n) return true;
            const uint8_t *s = d.p + o + st * y;
            for (int x = 0; x < w; x++) {
                const uint8_t *q = bpp == 8 ? pal + 4 * s[x] : s + 3 * x;
                row(y)[x] = {q[2], q[1], q[0]};
            }
        }
    }   // 1 bit: the game shows black
    return true;
}

static double s_err; static std::mutex s_errLock;

/* 'PBG1', w, h, the palette, the pixels: a light error diffusion */
static Bytes convertBmp(const Image &im, const uint8_t *pal) {
    Bytes o;
    wtag(o, "PBG1"); w16(o, im.w); w16(o, im.h);
    o.insert(o.end(), pal, pal + 768);
    const Nearest nr(pal);
    std::vector<float> e0((im.w + 2) * 3), e1((im.w + 2) * 3);
    const size_t base = o.size();
    o.resize(base + (size_t)im.w * im.h);
    double err = 0;
    for (int y = 0; y < im.h; y++) {
        const int s = y & 1 ? -1 : 1;
        std::fill(e1.begin(), e1.end(), 0.f);
        for (int k = 0, x = s > 0 ? 0 : im.w - 1; k < im.w; k++, x += s) {
            const Rgb &c = im.px[(size_t)y * im.w + x];
            const int in[3] = {c.r, c.g, c.b};
            int v[3];
            float *e = &e0[(x + 1) * 3];
            for (int i = 0; i < 3; i++) v[i] = std::clamp((int)std::lround(in[i] + e[i]), 0, 255);
            const int q = nr.at(v[0], v[1], v[2]);
            o[base + (size_t)y * im.w + x] = (uint8_t)q;
            for (int i = 0; i < 3; i++) {
                const float d = (v[i] - pal[q * 3 + i]) * 0.8f;
                e0[(x + 1 + s) * 3 + i] += d * 7 / 16;
                e1[(x + 1 - s) * 3 + i] += d * 3 / 16;
                e1[(x + 1) * 3 + i] += d * 5 / 16;
                e1[(x + 1 + s) * 3 + i] += d / 16;
                err += std::abs(in[i] - pal[q * 3 + i]);
            }
        }
        std::swap(e0, e1);
    }
    std::lock_guard<std::mutex> l(s_errLock);
    s_err += err / (3.0 * im.w * im.h);
    return o;
}

/* ---- the sound: IMA ADPCM in 1 KB blocks a channel ----
 * ScummVM's decoder takes a block's first sample for its state only, so the
 * blocks go on from each other here without one */

static const int kStep[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int kAdj[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
struct Ima { int last = 0, idx = 0; };
static int imaNibble(Ima &s, int v) {
    const int st = kStep[s.idx];
    int d = v - s.last, n = 0;
    if (d < 0) { n = 8; d = -d; }
    n |= std::min(7, d * 4 / st);
    const int e = (2 * (n & 7) + 1) * st / 8;   // as ScummVM's decodeIMA()
    s.last = std::clamp(s.last + (n & 8 ? -e : e), -32768, 32767);
    s.idx = std::clamp(s.idx + kAdj[n & 7], 0, 88);
    return n;
}
static Bytes imaBlocks(const std::vector<int16_t> &pcm, int ch) {
    Bytes o; Ima s[2];
    const size_t n = pcm.size() / ch, per = (1024 - 4) * 2;
    for (size_t i = 0; i < n;) {
        for (int c = 0; c < ch; c++) { w16(o, s[c].last); w16(o, s[c].idx); }
        for (size_t k = 0; k < per && i < n; k += 8, i += 8)
            for (int c = 0; c < ch; c++)
                for (int j = 0; j < 8; j += 2) {
                    auto at = [&](size_t q) { return q < n ? (int)pcm[q * ch + c] : 0; };
                    const int lo = imaNibble(s[c], at(i + j)), hi = imaNibble(s[c], at(i + j + 1));
                    w8(o, lo | hi << 4);
                }
    }
    return o;
}
static Bytes convertWav(Span d) {
    Bytes same(d.p, d.p + d.n);
    if (d.n < 44 || memcmp(d.p, "RIFF", 4)) return same;
    int tag = 0, ch = 0, rate = 0, bits = 0; Span pcm;
    for (size_t o = 12; o + 8 <= d.n;) {
        const uint32_t z = r32(d.p + o + 4);
        if (!memcmp(d.p + o, "fmt ", 4)) { tag = r16(d.p + o + 8); ch = r16(d.p + o + 10); rate = (int)r32(d.p + o + 12); bits = r16(d.p + o + 22); }
        if (!memcmp(d.p + o, "data", 4)) { pcm = {d.p + o + 8, std::min<size_t>(z, d.n - o - 8)}; break; }
        o += 8 + (size_t)z + (z & 1);
    }
    if (tag != 1 || !pcm || ch < 1 || ch > 2 || (bits != 8 && bits != 16)) return same;
    std::vector<int16_t> s(pcm.n / (bits / 8) / ch * ch);
    for (size_t i = 0; i < s.size(); i++) s[i] = (int16_t)(bits == 8 ? (pcm.p[i] - 128) << 8 : r16(pcm.p + 2 * i));
    if (rate == 44100) {   // the board mixes at 22050
        float t[31]; float sum = 0;
        for (int i = 0; i < 31; i++) { const double x = (i - 15) * 0.46; t[i] = (float)((x ? std::sin(M_PI * x) / (M_PI * x) : 1) * (0.54 + 0.46 * std::cos(M_PI * (i - 15) / 15.5))); sum += t[i]; }
        std::vector<int16_t> h; const long n = (long)s.size() / ch;
        for (long i = 0; i + 1 < n; i += 2)
            for (int c = 0; c < ch; c++) {
                float v = 0;
                for (int k = 0; k < 31; k++) { const long q = i + k - 15; if (q >= 0 && q < n) v += t[k] * s[q * ch + c]; }
                h.push_back((int16_t)std::clamp(v / sum, -32768.f, 32767.f));
            }
        s.swap(h); rate = 22050;
    }
    const Bytes data = imaBlocks(s, ch);
    Bytes o;
    wtag(o, "RIFF"); w32(o, (uint32_t)data.size() + 40); wtag(o, "WAVE");
    wtag(o, "fmt "); w32(o, 20); w16(o, 17); w16(o, ch); w32(o, rate); w32(o, (uint32_t)(rate / 2040.0 * 1024 * ch));
    w16(o, 1024 * ch); w16(o, 4); w16(o, 2); w16(o, 2041);
    wtag(o, "data"); w32(o, (uint32_t)data.size());
    o.insert(o.end(), data.begin(), data.end());
    return o;
}

/* ---- packs ---- */

class Pack {
    FILE *f; Str path; std::mutex l; uint32_t n; uint64_t pos;
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> t; std::map<uint32_t, Str> names;
public:
    Pack(const Str &p, uint32_t count) : path(p), n(count), pos(8 + 12ull * count) {
        f = fopen((p + ".part").c_str(), "wb");
        if (!f) die("cannot write " + p);
    }
    void add(const Str &name, const uint8_t *d, size_t z) {
        std::lock_guard<std::mutex> g(l);
        const uint32_t h = fnv(name);
        if (names.count(h)) die("two names, one hash: " + name + ", " + names[h]);
        names[h] = name; t[h] = {(uint32_t)pos, (uint32_t)z};
        if (pos + z > 0xFFFFFFFFull || fseeko(f, (off_t)pos, SEEK_SET) || fwrite(d, 1, z, f) != z) die("writing " + path);
        pos += z;
    }
    void add(const Str &name, const Bytes &b) { add(name, b.data(), b.size()); }
    void close() {
        if (t.size() != n) die(path + ": wrong count");
        Bytes h; wtag(h, "FQPK"); w32(h, n);
        for (auto &x : t) { w32(h, x.first); w32(h, x.second.first); w32(h, x.second.second); }
        if (fseeko(f, 0, SEEK_SET) || fwrite(h.data(), 1, h.size(), f) != h.size() || fclose(f)) die("writing " + path);
        fs::rename(path + ".part", path);
        printf("%-10s %5u files %7.1f MB\n", fs::path(path).filename().c_str(), n, pos / 1048576.0);
    }
};

/* ---- the game ---- */

struct Part {
    std::map<int, Str> res; std::set<int> always;
    std::map<int, std::set<int>> uses;                    // object -> the resources scripts give it
    std::vector<std::pair<int, std::vector<int>>> rooms;  // background object, what stands in it
};

static void addHist(Hist &h, const Flic &f, double weight) {   // the flic's visible colours, `weight` in all
    double sum = 0;
    for (float v : f.hist) sum += v;
    if (sum > 0)
        for (int c = 1; c < 256; c++)
            if (f.hist[c] > 0) h[c565(f.pal[c * 3], f.pal[c * 3 + 1], f.pal[c * 3 + 2])] += (float)(f.hist[c] / sum * weight);
}
static double area(const Flic &f) { double s = 0; for (float v : f.hist) s += v; return s; }

static int convertGame(int argc, char **argv) {
    const Str out = argv[1];
    std::map<Str, Store> stores;
    for (int i = 2; i < argc; i++)
        for (auto &e : fs::recursive_directory_iterator(argv[i]))
            if (e.is_regular_file() && norm(e.path().extension().string()) == ".STR") {
                Store s;
                if (openStore(e.path(), s)) stores.emplace(s.name, std::move(s));
            }
    const std::vector<std::pair<Str, std::vector<Str>>> plan = {
        {"main.pk", {"PATCH.STR", "MAIN.STR"}},
        {"part1.pk", {"BGS1.STR", "FLC1.STR", "WAV1.STR", "SFX1.STR", "MUSIC1.STR", "SPEECH1.STR"}},
        {"part2.pk", {"BGS2.STR", "FLC2.STR", "WAV2.STR", "SFX2.STR", "MUSIC2.STR", "SPEECH2.STR"}},
        {"part3.pk", {"BGS3.STR", "FLC3.STR", "WAV3.STR", "SFX3.STR", "MUSIC3.STR", "SPEECH3.STR"}},
        {"chap21.pk", {"CHAP21.STR"}},
        {"chap22.pk", {"CHAP22.STR"}}};
    Str missing;
    for (auto &p : plan) for (auto &s : p.second) if (s != "PATCH.STR" && !stores.count(s)) missing += " " + s;
    if (!missing.empty()) die("not found:" + missing);
    fs::create_directories(out);

    typedef std::map<Str, Span> Files;
    std::vector<Files> packs;
    for (auto &p : plan) {
        Files f;
        for (auto &s : p.second) if (stores.count(s)) for (auto &x : stores[s].files) f.insert(x);   // the first one counts
        packs.push_back(f);
    }
    auto where = [&](int part, const Str &n) -> std::pair<int, Span> {   // as the engine looks: main first
        for (int k : {0, part}) { auto it = packs[k].find(n); if (it != packs[k].end()) return {k, it->second}; }
        return {-1, {}};
    };

    printf("animations...\n");
    std::vector<std::map<Str, Flic>> flics(4);
    std::vector<std::pair<int, Str>> work;
    for (int k = 0; k < 4; k++) for (auto &x : packs[k]) if (ext(x.first) == "FLC") { flics[k][x.first]; work.push_back({k, x.first}); }
    parallel(work.size(), [&](size_t i) {
        const auto &[k, n] = work[i];
        Span m = packs[k].count(withExt(n, "MSK")) ? packs[k][withExt(n, "MSK")] : Span{};
        convertFlic(flics[k].at(n), packs[k][n], m);
    });
    size_t broken = 0, before = 0, after = 0, crop = 0, full = 0;
    for (auto &w : work) {
        const Flic &f = flics[w.first][w.second];
        if (!f.ok) { broken++; printf("  not converted: %s\n", w.second.c_str()); continue; }
        before += packs[w.first][w.second].n; after += f.out.size();
        full += (size_t)f.w * f.h; crop += (size_t)(f.x1 - f.x0) * (f.y1 - f.y0);
    }
    printf("  %zu, %zu not converted; %zu -> %zu MB; a frame %zu -> %zu KB on average; %d change palette (%d colours lost), %d cut short\n",
           work.size(), broken, before >> 20, after >> 20, full / work.size() >> 10, crop / work.size() >> 10, s_palFlics.load(), s_lossyFlics.load(), s_shortFlics.load());

    printf("scripts...\n");
    std::vector<Part> parts(4);
    for (int p = 0; p < 4; p++) {
        const Str dir = "PART_" + std::to_string(p) + "\\";
        Part &q = parts[p];
        auto need = [&](const char *n) { Span s = where(p, dir + n).second; if (!s) die("no " + dir + n); return s; };
        Span d = need("RESOURCE.QRC");
        Str text((const char *)d.p, d.n);
        for (size_t a = 0; a < text.size();) {
            size_t e = text.find('\n', a); if (e == Str::npos) e = text.size();
            char id[16], eq[16], name[128];
            if (sscanf(text.substr(a, e - a).c_str(), "%15s %15s %127s", id, eq, name) == 3 && id[0] >= '0' && id[0] <= '9') {
                q.res[atoi(id)] = norm(name);
                if (!strcmp(eq, "==")) q.always.insert(atoi(id));
            }
            a = e + 1;
        }
        d = need("SCRIPT.DAT");
        size_t o = 8; const uint32_t objs = r32(d.p) + r32(d.p + 4);
        for (uint32_t i = 0; i < objs; i++) {
            o += 2; o += 4 + r32(d.p + o);
            const uint32_t re = r32(d.p + o); o += 4;
            for (uint32_t r = 0; r < re; r++) {
                const uint32_t m = r32(d.p + o + 5); o += 9;
                for (uint32_t k = 0; k < m; k++, o += 10) {
                    const int op = r16(d.p + o + 2);
                    if (op == 14 || op == 53) q.uses[r16(d.p + o)].insert(r16(d.p + o + 4));
                }
                if (o > d.n) die(dir + "SCRIPT.DAT: broken");
            }
        }
        d = need("BACKGRND.BG");
        o = 4;
        for (uint32_t i = 0; i < r32(d.p); i++) {
            const int id = r16(d.p + o); const uint32_t n = r32(d.p + o + 2); o += 6;
            q.rooms.push_back({id, {}});
            for (uint32_t k = 0; k < n; k++, o += 22) q.rooms.back().second.push_back(r16(d.p + o));
        }
    }

    printf("backgrounds...\n");
    // what is shown over each background, for its palette
    std::map<std::pair<int, Str>, std::set<const Flic *>> over;   // (pack, name)
    struct PalJob { Str name; std::set<const Flic *> f; };
    std::vector<PalJob> pals;   // rooms without a background picture
    std::set<const Flic *> everywhere;
    auto flicOf = [&](int p, int id) -> const Flic * {
        auto it = parts[p].res.find(id);
        if (it == parts[p].res.end()) return nullptr;
        for (int k : {0, p}) { auto f = flics[k].find(it->second); if (f != flics[k].end() && f->second.ok) return &f->second; }
        return nullptr;
    };
    for (int p = 0; p < 4; p++) {
        for (int id : parts[p].always) if (const Flic *f = flicOf(p, id)) everywhere.insert(f);
        for (auto &room : parts[p].rooms) {
            std::set<const Flic *> f;
            for (int ob : room.second) for (int id : parts[p].uses[ob]) if (const Flic *x = flicOf(p, id)) f.insert(x);
            bool pic = false;
            for (int id : parts[p].uses[room.first]) {
                const Str n = parts[p].res.count(id) ? parts[p].res[id] : "";
                if (ext(n) != "BMP") continue;
                const int k = where(p, n).first;
                if (k < 0) continue;
                pic = true;
                over[{k, n}].insert(f.begin(), f.end());
            }
            if (!pic) pals.push_back({"PAL\\" + std::to_string(p) + "\\" + std::to_string(room.first) + ".PAL", f});
        }
    }
    auto sprites = [&](Hist &h, const std::set<const Flic *> &room, double total) {   // the room's, then everybody's
        double a = 0, b = 0;
        for (auto *f : room) a += std::sqrt(area(*f));
        for (auto *f : everywhere) b += std::sqrt(area(*f));
        for (auto *f : room) addHist(h, *f, total * std::sqrt(area(*f)) / a);
        for (auto *f : everywhere) addHist(h, *f, total * 0.35 * std::sqrt(area(*f)) / b);
    };
    std::vector<std::pair<int, Str>> bmps;
    for (int k = 0; k < 4; k++) for (auto &x : packs[k]) if (ext(x.first) == "BMP") bmps.push_back({k, x.first});
    std::vector<Bytes> bmpOut(bmps.size()), palOut(pals.size());
    parallel(bmps.size(), [&](size_t i) {
        Image im;
        if (!loadBmp(packs[bmps[i].first][bmps[i].second], im)) { printf("  not converted: %s\n", bmps[i].second.c_str()); return; }
        Hist h(65536);
        for (const Rgb &c : im.px) h[c565(c.r, c.g, c.b)]++;
        auto it = over.find(bmps[i]);
        sprites(h, it == over.end() ? std::set<const Flic *>() : it->second, im.px.size() * 0.45);
        uint8_t pal[768];
        makePalette(h, pal);
        bmpOut[i] = convertBmp(im, pal);
    });
    parallel(pals.size(), [&](size_t i) {
        Hist h(65536);
        sprites(h, pals[i].f, 300000);
        palOut[i].resize(768);
        makePalette(h, palOut[i].data());
    });
    printf("  %zu, mean error %.1f of 255 a channel; %zu palettes for scenes without one\n", bmps.size(), s_err / bmps.size(), pals.size());

    printf("packs...\n");
    for (size_t k = 0; k < plan.size(); k++) {
        std::vector<std::pair<Str, Span>> l;
        for (auto &x : packs[k]) {
            const Str e = ext(x.first);
            if (e != "MSK" && e != "BMP" && e != "ID" && e != "REC" && !(e == "FLC" && k < 4 && !flics[k][x.first].ok)) l.push_back(x);
        }
        size_t extra = 0;
        for (size_t i = 0; i < bmps.size(); i++) extra += bmps[i].first == (int)k && !bmpOut[i].empty();
        if (!k) extra += pals.size();
        Pack pk(out + "/" + plan[k].first, (uint32_t)(l.size() + extra));
        for (size_t i = 0; i < bmps.size(); i++) if (bmps[i].first == (int)k && !bmpOut[i].empty()) pk.add(bmps[i].second, bmpOut[i]);
        if (!k) for (size_t i = 0; i < pals.size(); i++) pk.add(pals[i].name, palOut[i]);
        parallel(l.size(), [&](size_t i) {
            const Str e = ext(l[i].first);
            if (e == "FLC" && k < 4) pk.add(l[i].first, flics[k][l[i].first].out);
            else if (e == "WAV") pk.add(l[i].first, convertWav(l[i].second));
            else pk.add(l[i].first, l[i].second.p, l[i].second.n);
        });
        pk.close();
    }
    return 0;
}

/* ---- the videos: MS Video 1 with a palette a scene, IMA ADPCM ---- */

static bool readAll(FILE *f, void *p, size_t n) { return fread(p, 1, n, f) == n; }
static Str quote(const Str &s) { Str o = "'"; for (char c : s) o += c == '\'' ? Str("'\\''") : Str(1, c); return o + "'"; }

static int convertVideo(const Str &out, const Str &in, double fps) {
    const int W = 640, H = 480, BW = W / 4, BH = H / 4;
    char vf[160];
    auto pipe = [&](const Str &args, bool quiet = false) {
        FILE *f = popen((Str("ffmpeg -v ") + (quiet ? "quiet" : "error") + " -nostdin -i " + quote(in) + " " + args + " -").c_str(), "r");
        if (!f) die("ffmpeg");
        return f;
    };
    // pass 1, small: the scenes and their colours
    snprintf(vf, sizeof vf, "-an -vf fps=%g,scale=160:120:flags=area -pix_fmt rgb24 -f rawvideo", fps);
    FILE *f = pipe(vf);
    std::vector<Hist> scenes; std::vector<int> start;
    std::vector<uint8_t> s(160 * 120 * 3), prev;
    int n = 0;
    std::vector<float> last(4096);
    for (; readAll(f, s.data(), s.size()); n++) {
        std::vector<float> c(4096);
        for (size_t i = 0; i < s.size(); i += 3) c[(s[i] >> 4) << 8 | (s[i + 1] >> 4) << 4 | s[i + 2] >> 4]++;
        double d = 0;
        for (int i = 0; i < 4096; i++) d += std::abs(c[i] - last[i]);
        last = c;
        if (scenes.empty() || (d > 0.9 * 160 * 120 && n - start.back() >= 3) || n - start.back() >= fps * 12) { scenes.push_back(Hist(65536)); start.push_back(n); }
        for (size_t i = 0; i < s.size(); i += 3) scenes.back()[c565(s[i], s[i + 1], s[i + 2])]++;
    }
    pclose(f);
    if (!n) die("no video in " + in);
    std::vector<std::vector<uint8_t>> pals(scenes.size(), std::vector<uint8_t>(768));
    std::vector<Nearest *> near(scenes.size());
    parallel(scenes.size(), [&](size_t i) { makePalette(scenes[i], pals[i].data()); near[i] = new Nearest(pals[i].data()); });
    // the sound
    f = pipe("-vn -ac 2 -ar 22050 -f s16le", true);   // there may be no sound in it
    std::vector<int16_t> pcm; int16_t buf[8192]; size_t got;
    while ((got = fread(buf, 2, 8192, f)) > 0) pcm.insert(pcm.end(), buf, buf + got);
    pclose(f);
    const Bytes ima = imaBlocks(pcm, 2);
    const uint32_t block = 2048;
    // pass 2
    snprintf(vf, sizeof vf, "-an -vf fps=%g,scale=640:480 -pix_fmt rgb24 -f rawvideo", fps);
    f = pipe(vf);
    Bytes movi, idx; uint32_t maxFrame = 0; size_t sent = 0;
    auto chunk = [&](const char *id, const uint8_t *d, size_t z, uint32_t flags) {
        wtag(idx, id); w32(idx, flags); w32(idx, (uint32_t)movi.size() + 4); w32(idx, (uint32_t)z);
        wtag(movi, id); w32(movi, (uint32_t)z); movi.insert(movi.end(), d, d + z); if (z & 1) w8(movi, 0);
    };
    std::vector<uint8_t> rgb(W * H * 3), scr(W * H);
    const float lambda = 60;   // squared error a byte is worth
    int sc = -1;
    for (int k = 0; k < n && readAll(f, rgb.data(), rgb.size()); k++) {
        const bool cut = sc + 1 < (int)start.size() && start[sc + 1] == k;
        if (cut) {
            sc++;
            Bytes p; w8(p, 0); w8(p, 0); w16(p, 0);
            for (int i = 0; i < 256; i++) { p.insert(p.end(), &pals[sc][i * 3], &pals[sc][i * 3] + 3); w8(p, 0); }
            chunk("00pc", p.data(), p.size(), 0x100);
        }
        const uint8_t *pal = pals[sc].data(); const Nearest &nr = *near[sc];
        std::vector<Bytes> rows(BH);
        std::vector<std::vector<uint8_t>> skips(BH, std::vector<uint8_t>(BW));
        std::vector<std::vector<Bytes>> code(BH, std::vector<Bytes>(BW));
        parallel(BH, [&](size_t by) {
            for (int bx = 0; bx < BW; bx++) {
                int px[16][3]; uint8_t old[16];   // from the bottom row up, as the codec
                for (int i = 0; i < 16; i++) {
                    const int x = bx * 4 + i % 4, y = H - 1 - ((int)by * 4 + i / 4);
                    for (int c = 0; c < 3; c++) px[i][c] = rgb[(y * W + x) * 3 + c];
                    old[i] = scr[y * W + x];
                }
                auto err = [&](int i, int q) { float e = 0; for (int c = 0; c < 3; c++) { const float d = (float)(px[i][c] - pal[q * 3 + c]); e += d * d; } return e; };
                auto split = [&](const int *ix, int m, int q[2], int &bits) {   // two colours for these pixels
                    int lum[16], mean = 0, a[2][4] = {};
                    for (int i = 0; i < m; i++) { const int *p = px[ix[i]]; lum[i] = p[0] * 3 + p[1] * 6 + p[2]; mean += lum[i]; }
                    for (int i = 0; i < m; i++) { const int g = lum[i] * m > mean; for (int c = 0; c < 3; c++) a[g][c] += px[ix[i]][c]; a[g][3]++; }
                    for (int g = 0; g < 2; g++) q[g] = a[g][3] ? nr.at(a[g][0] / a[g][3], a[g][1] / a[g][3], a[g][2] / a[g][3]) : -1;
                    if (q[0] < 0) q[0] = q[1];
                    if (q[1] < 0) q[1] = q[0];
                    float e = 0; bits = 0;
                    for (int i = 0; i < m; i++) { const float e0 = err(ix[i], q[0]), e1 = err(ix[i], q[1]); if (e0 <= e1) { bits |= 1 << ix[i]; e += e0; } else e += e1; }
                    return e;   // bit set: q[0]
                };
                float es = 0; for (int i = 0; i < 16; i++) es += err(i, old[i]);
                int m[3] = {}; for (auto &p : px) for (int c = 0; c < 3; c++) m[c] += p[c];
                const int one = nr.at(m[0] / 16, m[1] / 16, m[2] / 16);
                float e1 = 0; for (int i = 0; i < 16; i++) e1 += err(i, one);
                int all[16]; for (int i = 0; i < 16; i++) all[i] = i;
                int q2[2], b2; const float e2 = split(all, 16, q2, b2);
                int q8[4][2], b8 = 0; float e8 = 0;
                for (int g = 0; g < 4; g++) {
                    const int o = (g & 1) * 2 + (g >> 1) * 8, ix[4] = {o, o + 1, o + 4, o + 5}; int bb;
                    e8 += split(ix, 4, q8[g], bb);
                    const int mask = 0x33 << o;
                    // the top bits tell the kinds apart: 9xxx-Fxxx
                    if ((g == 3 && !(bb & 0x8000)) || (g == 2 && !(bb & 0x3000))) { bb = ~bb & mask; std::swap(q8[g][0], q8[g][1]); }
                    b8 |= bb;
                }
                if (b2 & 0x8000) { b2 = ~b2 & 0xFFFF; std::swap(q2[0], q2[1]); }
                es += lambda * 0.2f; e1 += lambda * 2; const float c2 = e2 + lambda * 4, c8 = e8 + lambda * 10;
                Bytes &o = code[by][bx]; uint8_t nw[16];
                if (k && es <= e1 && es <= c2 && es <= c8) { skips[by][bx] = 1; continue; }
                if (e1 <= c2 && e1 <= c8) { w8(o, one); w8(o, 0x80); memset(nw, one, 16); }
                else if (c2 <= c8) { w16(o, b2); w8(o, q2[0]); w8(o, q2[1]); for (int i = 0; i < 16; i++) nw[i] = (uint8_t)q2[b2 >> i & 1 ? 0 : 1]; }
                else {
                    w16(o, b8); for (auto &q : q8) { w8(o, q[0]); w8(o, q[1]); }
                    for (int i = 0; i < 16; i++) nw[i] = (uint8_t)q8[(i / 8) * 2 + (i % 4) / 2][b8 >> i & 1 ? 0 : 1];
                }
                for (int i = 0; i < 16; i++) scr[(H - 1 - ((int)by * 4 + i / 4)) * W + bx * 4 + i % 4] = nw[i];
            }
        });
        Bytes fr; int skip = 0;
        auto flush = [&] { while (skip) { const int m = std::min(skip, 1023); w8(fr, m & 255); w8(fr, 0x84 + (m >> 8)); skip -= m; } };
        for (int y = 0; y < BH; y++) for (int x = 0; x < BW; x++) {
            if (skips[y][x]) { skip++; continue; }
            flush(); fr.insert(fr.end(), code[y][x].begin(), code[y][x].end());
        }
        flush(); w16(fr, 0);
        maxFrame = std::max<uint32_t>(maxFrame, (uint32_t)fr.size());
        const size_t due = (size_t)((k + 1) / fps * 22050 / 2040 + 6) * block;   // half a second ahead
        if (sent < std::min(due, ima.size())) { const size_t e = std::min(due, ima.size()); chunk("01wb", &ima[sent], e - sent, 0x10); sent = e; }
        chunk("00dc", fr.data(), fr.size(), k ? 0 : 0x10);
    }
    pclose(f);
    // the file
    const uint32_t scale = 1000, rate = (uint32_t)std::lround(fps * 1000), abps = (uint32_t)(22050 / 2040.0 * block);
    Bytes h, st;
    auto list = [](Bytes &o, const char *t, const Bytes &b) { wtag(o, "LIST"); w32(o, (uint32_t)b.size() + 4); wtag(o, t); o.insert(o.end(), b.begin(), b.end()); };
    Bytes hdrl;
    wtag(hdrl, "avih"); w32(hdrl, 56);
    for (uint32_t v : {(uint32_t)std::lround(1e6 / fps), (uint32_t)(movi.size() / (n / fps)), 0u, 0x110u, (uint32_t)n, 0u, pcm.empty() ? 1u : 2u, maxFrame, (uint32_t)W, (uint32_t)H, 0u, 0u, 0u, 0u}) w32(hdrl, v);
    wtag(st, "strh"); w32(st, 56); wtag(st, "vids"); wtag(st, "msvc");
    for (uint32_t v : {0u, 0u, 0u, scale, rate, 0u, (uint32_t)n, maxFrame, 0xFFFFFFFFu, 0u}) w32(st, v);
    w16(st, 0); w16(st, 0); w16(st, W); w16(st, H);
    wtag(st, "strf"); w32(st, 40 + 1024); w32(st, 40); w32(st, W); w32(st, H); w16(st, 1); w16(st, 8); wtag(st, "CRAM");
    for (uint32_t v : {(uint32_t)(W * H), 0u, 0u, 256u, 0u}) w32(st, v);
    for (int i = 0; i < 256; i++) { w8(st, pals[0][i * 3 + 2]); w8(st, pals[0][i * 3 + 1]); w8(st, pals[0][i * 3]); w8(st, 0); }
    list(hdrl, "strl", st);
    if (!pcm.empty()) {
        st.clear();
        wtag(st, "strh"); w32(st, 56); wtag(st, "auds"); w32(st, 0);
        for (uint32_t v : {0u, 0u, 0u, block, abps, 0u, (uint32_t)(ima.size() / block), block * 8, 0xFFFFFFFFu, block}) w32(st, v);
        w32(st, 0); w32(st, 0);
        wtag(st, "strf"); w32(st, 20); w16(st, 17); w16(st, 2); w32(st, 22050); w32(st, abps); w16(st, block); w16(st, 4); w16(st, 2); w16(st, 2041);
        list(hdrl, "strl", st);
    }
    list(h, "hdrl", hdrl);
    Bytes top; wtag(top, "RIFF"); w32(top, (uint32_t)(4 + h.size() + 12 + movi.size() + 8 + idx.size())); wtag(top, "AVI ");
    top.insert(top.end(), h.begin(), h.end());
    wtag(top, "LIST"); w32(top, (uint32_t)movi.size() + 4); wtag(top, "movi");
    FILE *o = fopen(out.c_str(), "wb");
    if (!o) die("cannot write " + out);
    Bytes tail; wtag(tail, "idx1"); w32(tail, (uint32_t)idx.size());
    const bool good = fwrite(top.data(), 1, top.size(), o) == top.size() && fwrite(movi.data(), 1, movi.size(), o) == movi.size() &&
                      fwrite(tail.data(), 1, tail.size(), o) == tail.size() && fwrite(idx.data(), 1, idx.size(), o) == idx.size();
    if (fclose(o) || !good) die("writing " + out);
    printf("%s: %d frames at %g, %zu scenes, %.1f MB, %.0f KB/s, the largest frame %u KB\n", out.c_str(), n, fps, scenes.size(), movi.size() / 1048576.0, movi.size() / 1024.0 / (n / fps), maxFrame >> 10);
    return 0;
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc >= 4 && !strcmp(argv[1], "-v")) return convertVideo(argv[2], argv[3], argc > 4 ? atof(argv[4]) : 12);
    if (argc >= 3 && argv[1][0] != '-') return convertGame(argc, argv);
    fprintf(stderr, "petka_convert OUT_DIR DIR... | petka_convert -v OUT.avi IN.avi [FPS]\n");
    return 2;
}
