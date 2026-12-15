#include <emmintrin.h>
#include "gfx.hpp"
#include "session.hpp"

namespace gfx {
int width, height;
namespace {
constexpr int max_w = 1440, max_h = 900;
[[gnu::section(".pixels")]] alignas(64) Color previous[max_w * max_h];
[[gnu::section(".pixels")]] alignas(64) Color panes[max_w * max_h];
[[gnu::section(".pixels")]] alignas(64) Color background[max_w * max_h], surface[max_w * max_h];
[[gnu::section(".pixels")]] alignas(64) Color reduced[max_w * max_h / 16], horizontal[max_w * max_h / 16];
abi::Screen screen;
Rect regions[32];
unsigned count;
struct [[gnu::packed]] Glyph {
    int16_t w, h, dx, dy, advance;
};
extern "C" const uint8_t fonts[];
const Glyph* atlas[10][95];

Color blend(Color a, Color b, int opacity) {
    unsigned t = opacity + 1, s = 256 - t;
    auto rb = ((a & 0xff00ff) * s + (b & 0xff00ff) * t) & 0xff00ff00;
    auto g = ((a & 0xff00) * s + (b & 0xff00) * t) & 0xff0000;
    return (rb | g) >> 8;
}
Rect clip(Rect r) {
    int x = max(0, r.x), y = max(0, r.y);
    return {x, y, min(width, r.right()) - x, min(height, r.bottom()) - y};
}
void pixel(int x, int y, Color c, int a) {
    if (unsigned(x) >= unsigned(width) || unsigned(y) >= unsigned(height) || !a) return;
    auto& p = surface[y * width + x];
    p = a >= 255 ? c : blend(p, c, a);
}
unsigned noise(unsigned n) {
    n ^= n >> 16;
    n *= 0x7feb352d;
    n ^= n >> 15;
    n *= 0x846ca68b;
    return n ^ (n >> 16);
}
float square(float a) { return a * a; }
int glow(float d, float radius, int power) { return int(power / (1.f + square(d / radius))); }

// Separable box blur in the quarter-size wallpaper. Cache until the wallpaper changes.
void blur() {
    int w = width / 4, h = height / 4;
    for (int pass = 0; pass < 2; ++pass) {
        auto* src = pass ? horizontal : reduced;
        auto* dst = pass ? reduced : horizontal;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                unsigned r = 0, g = 0, b = 0;
                for (int k = -5; k <= 5; ++k) {
                    auto c = src[clamp(y + (pass ? k : 0), 0, h-1)*w +
                                 clamp(x + (pass ? 0 : k), 0, w-1)];
                    r += c >> 16;
                    g += (c >> 8) & 255;
                    b += c & 255;
                }
                dst[y*w + x] = ((r/11) << 16) | ((g/11) << 8) | (b/11);
            }
        }
    }
}

void rounded(Rect r, int radius, Color c, int alpha, Color rim, int border, bool glass) {
    Rect visible = clip(r);
    const int lx = r.x + radius, rx = r.right() - radius - 1;
    const int top = r.y + radius, bottom = r.bottom() - radius - 1;
    for (int y = visible.y; y < visible.bottom(); ++y) {
        int dy = max(top-y, y-bottom);
        for (int x = visible.x; x < visible.right(); ++x) {
            int dx = max(lx-x, x-rx);
            float dist = (dx > 0 && dy > 0 ? __builtin_sqrtf(float(dx*dx + dy*dy)) :
                          float(max(dx,dy))) - radius;
            if (dist >= 1) continue;
            auto& dest = surface[y*width+x];
            Color base = glass ? reduced[(y/4)*(width/4)+x/4] : dest;
            auto fill = blend(base, c, alpha);
            if (border && dist > -1)
                fill = blend(fill, rim, dist < 0 ? int(border*(1 + dist)) : border);
            dest = dist <= 0 ? fill : blend(dest, fill, int(255*(1 - dist)));
        }
    }
}
}

bool init() {
    if (sys::call(abi::Call::screen, abi::display, uint64_t(&screen))) return false;
    width = min(screen.width, max_w) & ~3;
    height = min(screen.height, max_h) & ~3;
    if (width < 960 || height < 640) return false;
    auto* cursor = fonts;
    for (auto& face : atlas) {
        for (auto& glyph : face) {
            glyph = reinterpret_cast<const Glyph*>(cursor);
            cursor += sizeof(Glyph) + glyph->w * glyph->h;
        }
    }
    return true;
}

void backdrop() {
    // The limb of an illuminated planet. Layer narrow scattering bands over
    // two broad glows, with an oblique ring and a deterministic star field.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            float u = float(x) / width, v = float(y) / height;
            auto seed = noise(y*width+x);
            float d = v - (.145f + .81f*square(u - 1.12f));
            float band = v - (.39f + .85f*square(u - .12f));
            auto rgb = blend(0x07090f, 0x132b4f, glow(u+v-.4f, .39f, 134));
            rgb = blend(rgb, 0x473493, glow(band, .15f, 139));
            rgb = blend(rgb, 0x3c8fee, glow(d, .13f, 138));
            if (d < 0 && seed % 471 == 0) rgb = blend(rgb, 0xe6f1ff, 36 + (seed >> 25));
            if (d >= 0) {
                rgb = blend(0x060915, 0x1d2055, glow(d, .083f, 176));
                rgb = blend(rgb, 0x482885, glow(band, .18f, 105));
            }
            rgb = blend(rgb, 0x23beff, glow(d, .013f, 112));
            rgb = blend(rgb, 0xa4ecff, glow(d, .0013f, 189));
            rgb = blend(rgb, 0x8f7cff, glow(band, .028f, 50));
            rgb = blend(rgb, 0xffffff, seed & 3);
            background[y*width+x] = rgb;
            if (!(x%4) && !(y%4)) reduced[(y/4)*(width/4)+x/4] = rgb;
        }
    }
    blur();
    restore({0,0,width,height});
}
void restore(Rect area) {
    auto r = clip(area);
    if (r.w <= 0) return;
    for (int y = r.y; y < r.bottom(); ++y) {
        unsigned i = y*width + r.x;
        __builtin_memcpy(surface+i, background+i, 4*r.w);
    }
}

void flat(Rect area, Color color, int alpha) {
    auto r = clip(area);
    for (int y = r.y; y < r.bottom(); ++y) {
        auto* row = surface + y * width;
        for (int x = r.x; x < r.right(); ++x)
            row[x] = alpha == 255 ? color : blend(row[x], color, alpha);
    }
}
void box(Rect area, int radius, Color color, int alpha, Color rim, int border) {
    rounded(area, radius, color, alpha, rim, border, false);
}
void panel(Rect r, bool focus) {
    for (int offset = 8; offset > 0; offset -= 2)
        box({r.x-offset, r.y+3-offset, r.w+2*offset, r.h+2*offset}, 18+offset, 0x040712, 20);
    rounded(r, 18, focus ? 0x0c1526 : 0x0c1221, focus ? 194 : 176,
            focus ? 0x60d9ff : white, focus ? 77 : 43, true);
}
void dot(int x, int y, int r, Color color, int alpha) {
    box({x-r,y-r,2*r+1,2*r+1}, r, color, alpha);
}
void line(int x, int y, int x1, int y1, Color c, int a) {
    int dx = x1 - x, dy = y1 - y;
    int n = max(max(dx,-dx),max(dy,-dy));
    if (!n) { pixel(x,y,c,a); return; }
    for (int i = 0; i <= n; ++i) {
        int p = (x*256) + (dx*256*i)/n, q = (y*256) + (dy*256*i)/n;
        int frac = ((dx*dx > dy*dy ? q : p) & 255);
        pixel(p >> 8, q >> 8, c, a - frac*a/256);
        if (frac) pixel((p>>8) + (dx*dx <= dy*dy), (q>>8) + (dx*dx > dy*dy), c, frac*a/256);
    }
}

int measure(const char* s, Font f) {
    int w = 0;
    while (*s) {
        unsigned c = uint8_t(*s++);
        w += atlas[f][c < 32 || c >= 127 ? 0 : c - 32]->advance;
    }
    return (w + 32) / 64;
}
void label(int x, int baseline, const char* str, Font f, Color c, int limit) {
    int pen = 0;
    while (*str) {
        unsigned index = uint8_t(*str++);
        const auto* g = atlas[f][index < 32 || index >= 127 ? 0 : index - 32];
        int left = (pen + 32)/64 + g->dx;
        if (left + g->w > limit) return;
        auto* coverage = reinterpret_cast<const uint8_t*>(g + 1);
        for (int row = 0; row < g->h; ++row)
            for (int col = 0; col < g->w; ++col)
                pixel(x + left + col, baseline + g->dy + row, c, *coverage++);
        pen += g->advance;
    }
}
void right(int x, int y, const char* s, Font f, Color c) {
    label(x - measure(s, f), y, s, f, c);
}
void damage(Rect r) {
    r = clip(r);
    if (r.w <= 0 || r.h <= 0) return;
    if (count == 32) { count = 1; regions[0] = {0,0,width,height}; }
    else regions[count++] = r;
}

void cache_panels() {
    __builtin_memcpy(panes, surface, width * height * sizeof(Color));
}
void restore_panel(Rect area) {
    auto r = clip(area);
    if (r.w <= 0) return;
    for (int y = r.y; y < r.bottom(); ++y) {
        unsigned i = y*width + r.x;
        __builtin_memcpy(surface+i, panes+i, r.w*4);
    }
}
namespace {
Rect mouse{-30,-30,17,23};
}
// Snapshot the old surface before changing scenes. The steady-state path
// never copies this buffer or reads back uncached framebuffer memory.
Rect transition_region;
int slide;
bool transitioning;
void transition(Rect region, int direction) {
    region = clip(region);
    transition_region = region;
    slide = direction;
    transitioning = true;
    for (int y = region.y; y < region.bottom(); ++y) {
        int pos = y*width+region.x;
        __builtin_memcpy(previous+pos,surface+pos,region.w*4);
    }
}

static void fade(Color* dest, Color* before, Color* after, int n, int opacity) {
    auto lo = _mm_setzero_si128();
    auto a = _mm_set1_epi16(opacity), b = _mm_set1_epi16(256-opacity);
    for (int i = 0; i < n; i += 4) {
        auto src = _mm_loadu_si128(reinterpret_cast<const __m128i*>(after+i));
        auto old = _mm_loadu_si128(reinterpret_cast<const __m128i*>(before+i));
        auto mix = [&](auto x, auto y) {
            return _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(x,a),_mm_mullo_epi16(y,b)),8);
        };
        auto value = _mm_packus_epi16(mix(_mm_unpacklo_epi8(src,lo), _mm_unpacklo_epi8(old,lo)),
                                       mix(_mm_unpackhi_epi8(src,lo), _mm_unpackhi_epi8(old,lo)));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dest+i), value);
    }
}

static void animate(Color* vram) {
    Rect r = transition_region;
    // Positions sampled from a critically damped step. Use time rather than
    // frame count to skip missed presents under software emulation.
    constexpr int progression[] = {0,23,63,105,142,172,196,214,227,236,243,248,252,254,256};
    auto start = sys::now();
    for (unsigned step = 1; step < 14;) {
        int a = progression[step];
        int moved = r.w * a / 256;
        for (int y = r.y; y < r.bottom(); ++y) {
            auto* dest = vram + y*(screen.pitch/4) + r.x;
            auto* old = previous + y*width + r.x;
            auto* next = surface + y*width + r.x;
            if (!slide) fade(dest,old,next,r.w,a);
            else if (slide > 0) {
                __builtin_memcpy(dest,old+moved,(r.w-moved)*4);
                __builtin_memcpy(dest+r.w-moved,next,moved*4);
            } else {
                __builtin_memcpy(dest,next+r.w-moved,moved*4);
                __builtin_memcpy(dest+moved,old,(r.w-moved)*4);
            }
        }
        sys::call(abi::Call::wait_frame,abi::display);
        step = max(step+1,1+(sys::now()-start)*3/5);
    }
    transitioning = false;
}

void cursor(int x, int y) {
    damage(mouse);
    mouse.x = x;
    mouse.y = y;
    damage(mouse);
}
void present() {
    Color saved[23][17];
    auto r = clip(mouse);
    if (r.w > 0 && r.h > 0) {
        damage(r);
        for (int j = 0; j < r.h; ++j)
            __builtin_memcpy(saved[j], surface+(j+r.y)*width+r.x, r.w*4);
        for (int j = 0; j < 20; ++j) {
            int w = j < 14 ? j+1 : (20-j);
            for (int i = 0; i < w; ++i)
                pixel(r.x+i,r.y+j,(i == 0 || i == w-1 || j == 13) ? 0x020712 : white,255);
        }
        for (int i = 0; i < 3; ++i) line(r.x+5+i,r.y+12,r.x+9+i,r.y+20,cyan);
    }
    auto* vram = reinterpret_cast<Color*>(abi::display_va);
    if (transitioning) animate(vram);
    for (unsigned i = 0; i < count; ++i) {
        auto r = regions[i];
        for (int y = r.y; y < r.bottom(); ++y) {
            auto* dest = vram + y*(screen.pitch/4) + r.x;
            auto* source = surface + y*width + r.x;
            __builtin_memcpy(dest, source, r.w*4);
        }
    }
    if (r.w > 0 && r.h > 0)
        for (int j = 0; j < r.h; ++j)
            __builtin_memcpy(surface+(j+r.y)*width+r.x,saved[j],r.w*4);
    count = 0;
}
void image(const abi::Surface& app, Rect dest) {
    auto bounds = clip(dest);
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto seq = __atomic_load_n(&app.sequence,__ATOMIC_ACQUIRE);
        auto& source = app.pixels[(seq/2)&1];
        for (int y = bounds.y; y < bounds.bottom(); ++y) {
            auto& row = source[(y-dest.y)*abi::surface_h/dest.h];
            for (int x = bounds.x; x < bounds.right(); ++x)
                surface[y*width+x] = __atomic_load_n(row + (x-dest.x)*abi::surface_w/dest.w,
                                                     __ATOMIC_RELAXED);
        }
        if (seq == __atomic_load_n(&app.sequence,__ATOMIC_ACQUIRE)) break;
    }
}
void pulse(int x, int y, int s) {
    constexpr int points[][2] = {{0,0},{6,0},{11,-10},{17,11},{22,-3},{25,0},{31,0}};
    for (unsigned i = 1; i < 7; ++i) {
        for (int j = -1; j <= 1; ++j)
            line(x+points[i-1][0]*s/31,y+points[i-1][1]*s/31+j,
                 x+points[i][0]*s/31,y+points[i][1]*s/31+j, cyan, j ? 168 : 255);
    }
}
}
