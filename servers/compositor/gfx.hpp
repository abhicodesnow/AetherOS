#pragma once
#include <aether/session.hpp>
#include <aether/surface.hpp>

namespace gfx {
using Color = uint32_t;
constexpr Color cyan = 0x00f0ff, violet = 0x9983ff, white = 0xe6f1ff;
constexpr Color muted = 0x95a5c1, subtle = 0x657895, red = 0xff4878, green = 0x54e3af;
constexpr int min(int a, int b) { return a < b ? a : b; }
constexpr int max(int a, int b) { return a > b ? a : b; }
constexpr int clamp(int v, int l, int h) { return min(max(v, l), h); }
struct Rect {
    int x, y, w, h;
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool hit(int a, int b) const { return a >= x && b >= y && a < right() && b < bottom(); }
};

enum Font { tiny, small, body, title, header, large, hero, mono_s, mono, mono_l, display_l, display_xl };
extern int width, height;
bool init();
void backdrop(int style = 0);
void icon(int index, int x, int y, int size);
void glass(Rect r, int radius, Color tint, int opacity);
void shadow(Rect r, int radius, int lower=0, int upper=900);
void preview(Rect r,int style);
void capture(Rect r, Color* out, int w, int h);
void read_pixels(Rect r,Color* out);
void bitmap_region(Rect dest, const uint32_t* data, int stride, int rows, Rect region);
void bitmap(Rect dest, const uint32_t* data, int stride, int rows);
void remember_layer(Rect r);
void repaint_layer(Rect r);
void remember_window(Rect r);
void move_window(Rect r);
void flat(Rect r, Color color, int alpha = 255);
void box(Rect r, int radius, Color color, int alpha = 255, Color rim = 0, int border = 0);
void panel(Rect r, bool focus);
void dot(int x, int y, int radius, Color color, int alpha = 255);
void line(int x, int y, int end_x, int end_y, Color color, int alpha = 255);
int measure(const char* str, Font font);
void label(int x, int baseline, const char* str, Font font, Color color, int limit = 2000);
void right(int x, int baseline, const char* str, Font font, Color color);
void damage(Rect r);
void cache_panels();
void restore_panel(Rect r);
extern bool large_pointer;
void cursor(int x, int y);
void begin_fade(Rect area);
bool fading();
void cancel_fade();
void present();
void image(const abi::Surface& app, Rect dest);
void pulse(int x, int y, int size);
}
