#include "border.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "../platform/gfx.h"
#include "../platform/platform.h"
#include "border_paint.h"
#include "border_themes.h"
#include "image.h"

namespace border {

static const char* const FOLDER = "img/parallaxes";
static const char* const NAME = "Space_parallax";
constexpr float FRAME = 4.0f;
constexpr float SPEED = 0.25f;
constexpr float FADE_STEP = 1.0f / 15.0f;
constexpr int NONE = -1;

struct Layout {
    gfx::BorderRect bars[4], canvas{}, window{};
    int nbars = 0;
};

struct Ready {
    int theme = NONE;
    uint8_t* pixels = nullptr;
    int w = 0, h = 0, ox = 0, oy = 0, period = 0;
    uint32_t palette[256] = {}, line = 0;
    std::vector<gfx::BorderRect> frame;
};

static bool g_on = false;
static Theme g_theme = Theme::Headspace;
static int g_built = NONE, g_failed = NONE;
static float g_brightness = 1, g_shade = 1;
static float g_scroll = 0;
static int g_period = 0;
static Ready g_ready;

static Layout layout() {
    Layout l;
    float cx0, cy0, cx1, cy1;
    gfx::border_canvas(cx0, cy0, cx1, cy1);
    gfx::BorderRect g{(int)images::OFFSET_X, (int)images::OFFSET_Y, 0, 0};
    g.x1 = g.x0 + (int)std::lround(640 * images::SCALE_X);
    g.y1 = g.y0 + (int)std::lround(480 * images::SCALE_Y);
    gfx::BorderRect c{(int)std::floor(cx0), (int)std::floor(cy0), (int)std::ceil(cx1), (int)std::ceil(cy1)};
    c.y0 = std::min(c.y0, g.y0);
    c.y1 = std::max(c.y1, g.y1);
    if (c.x0 < g.x0) l.bars[l.nbars++] = {c.x0, c.y0, g.x0, c.y1};
    if (c.x1 > g.x1) l.bars[l.nbars++] = {g.x1, c.y0, c.x1, c.y1};
    if (c.y0 < g.y0) l.bars[l.nbars++] = {g.x0, c.y0, g.x1, g.y0};
    if (c.y1 > g.y1) l.bars[l.nbars++] = {g.x0, g.y1, g.x1, c.y1};
    l.canvas = c;
    l.window = g;
    return l;
}

static std::vector<gfx::BorderRect> dashed_frame(const Layout& l) {
    std::vector<gfx::BorderRect> out;
    const gfx::BorderRect &g = l.window, &c = l.canvas;
    int tx = std::max(1, (int)std::lround(FRAME * images::SCALE_X)), ty = std::max(1, (int)std::lround(FRAME * images::SCALE_Y));
    static const float dashes[6] = {46, 22, 38, 8, 54, 30};
    auto side = [&](bool horizontal, int fixed) {
        float scale = horizontal ? images::SCALE_X : images::SCALE_Y;
        float at = horizontal ? (float)(g.x0 - tx) : (float)g.y0, end = horizontal ? (float)(g.x1 + tx) : (float)g.y1;
        for (int i = fixed & 3; at < end; i++) {
            float next = std::min(end, at + dashes[i % 6] * scale);
            gfx::BorderRect r = horizontal ? gfx::BorderRect{(int)std::lround(at), fixed, (int)std::lround(next), fixed + ty}
                                           : gfx::BorderRect{fixed, (int)std::lround(at), fixed + tx, (int)std::lround(next)};
            r.x0 = std::max(r.x0, c.x0);
            r.y0 = std::max(r.y0, c.y0);
            r.x1 = std::min(r.x1, c.x1);
            r.y1 = std::min(r.y1, c.y1);
            if (r.x0 < r.x1 && r.y0 < r.y1) out.push_back(r);
            at = next + 10 * scale;
        }
    };
    side(true, g.y0 - ty);
    side(true, g.y1);
    side(false, g.x0 - tx);
    side(false, g.x1);
    return out;
}

static void add_faces(uint8_t* levels, int aw, int ah) {
    static const float spots[6][2] = {{0.05f, 0.16f}, {0.21f, 0.66f}, {0.38f, 0.30f}, {0.55f, 0.78f}, {0.71f, 0.22f}, {0.87f, 0.58f}};
    int w = (int)std::lround(64 * images::SCALE_X), h = (int)std::lround(64 * images::SCALE_Y);
    auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    for (int f = 0; f < 6; f++) {
        Sprite face = load_sprite("img/system", "iconset", 320 + f * 32, 160, 32, 32);
        if (face.empty()) continue;
        int x0 = (int)(spots[f][0] * aw), y0 = (int)(spots[f][1] * ah);
        for (int y = -h / 6; y < h + h / 6; y++) {
            for (int x = -w / 6; x < w + w / 6; x++) {
                float dx = (x + 0.5f) / w - 0.5f, dy = (y + 0.5f) / h - 0.5f;
                uint8_t& d = levels[(size_t)wrap(y0 + y, ah) * aw + wrap(x0 + x, aw)];
                if (dx * dx + dy * dy < 0.36f) d = 0;
                if (x < 0 || y < 0 || x >= w || y >= h) continue;
                int a = (int)(face.px[(size_t)(y * face.h / h) * face.w + x * face.w / w] >> 24);
                d = (uint8_t)(d + (255 - d) * a / 255);
            }
        }
    }
}

static bool compose_space(const Layout& l, Ready& out) {
    Image* img = images::get(FOLDER, NAME);
    if (!img || img->w <= 0 || img->h <= 0) return false;
    int kx = (int)render::span_x(img), ky = (int)render::span_y(img);
    int aw = img->w * kx, ah = img->h * ky;
    uint8_t* levels = (uint8_t*)std::calloc((size_t)aw * ah, 1);
    if (!levels) return false;
    const int back[3] = {108, 14, 255};
    uint8_t lut[256];
    for (int g = 0; g < 256; g++) lut[g] = (uint8_t)std::clamp((g - back[1]) * 255 / (255 - back[1]), 0, 255);
    for (size_t i = 0; i < img->chunks.size(); i++) {
        const ImageChunk& c = img->chunks[i];
        gfx::Texture* t = images::chunk_texture(img, i);
        if (!t) continue;
        int w = std::min(c.w, img->w - c.x), h = std::min(c.h, img->h - c.y);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                uint32_t px = 0;
                if (!gfx::texture_read(t, x, y, &px)) continue;
                uint8_t v = lut[(px >> 8) & 255];
                for (int j = 0; j < ky; j++) {
                    uint8_t* row = levels + (size_t)((c.y + y) * ky + j) * aw + (size_t)(c.x + x) * kx;
                    for (int k = 0; k < kx; k++) row[k] = v;
                }
            }
        }
    }
    add_faces(levels, aw, ah);
    for (int i = 0; i < 256; i++)
        out.palette[i] = gfx::rgba((back[0] * (255 - i) + 255 * i + 127) / 255, (back[1] * (255 - i) + 255 * i + 127) / 255,
                                   (back[2] * (255 - i) + 255 * i + 127) / 255);
    out.pixels = levels;
    out.w = out.period = aw;
    out.h = ah;
    out.ox = (int)std::lround(images::OFFSET_X + 320 * images::SCALE_X - aw * 0.5f);
    out.oy = (int)std::lround(images::OFFSET_Y + 240 * images::SCALE_Y - ah * 0.5f);
    out.line = gfx::rgba(255, 255, 255);
    out.frame = dashed_frame(l);
    return true;
}

static bool compose_painted(const Layout& l, Theme theme, Ready& out) {
    Painter p(l.canvas, l.window, images::OFFSET_X, images::OFFSET_Y, images::SCALE_X, images::SCALE_Y);
    if (!p.valid()) return false;
    paint_theme(theme, p);
    out.pixels = p.quantize(out.palette);
    out.w = p.width();
    out.h = p.height();
    out.ox = l.canvas.x0;
    out.oy = l.canvas.y0;
    out.period = 0;
    out.line = 0;
    out.frame.clear();
    return out.pixels != nullptr;
}

static void discard() {
    std::free(g_ready.pixels);
    g_ready.pixels = nullptr;
    g_ready.theme = NONE;
}

static void prepare() {
    if (g_ready.theme == (int)g_theme) return;
    discard();
    Layout l = layout();
    if (!l.nbars) {
        g_failed = (int)g_theme;
        return;
    }
    bool ok = g_theme == Theme::Headspace ? compose_space(l, g_ready) : compose_painted(l, g_theme, g_ready);
    if (ok) {
        g_ready.theme = (int)g_theme;
        return;
    }
    plat::log("border %d: could not be built", (int)g_theme);
    g_failed = (int)g_theme;
}

static void commit() {
    Layout l = layout();
    gfx::BorderArt art{g_ready.pixels, g_ready.w, g_ready.h, g_ready.ox, g_ready.oy, g_ready.palette, g_ready.line};
    if (gfx::set_border(&art, l.bars, l.nbars, g_ready.frame.data(), (int)g_ready.frame.size())) {
        g_built = g_ready.theme;
        g_failed = NONE;
        g_period = g_ready.period;
        if (g_scroll >= g_period) g_scroll = 0;
        gfx::set_border_scroll(g_scroll);
    } else {
        gfx::set_border(nullptr, nullptr, 0, nullptr, 0);
        plat::log("border %d: could not be shown", g_ready.theme);
        g_built = NONE;
        g_failed = g_ready.theme;
    }
    discard();
}

static void apply_dim() { gfx::set_border_dim(255 - (int)std::lround(g_shade * g_brightness * 255)); }

bool available() {
    Layout l = layout();
    return l.nbars > 0 && images::exists(FOLDER, NAME);
}

void set_enabled(bool on) {
    if (on == g_on) return;
    g_on = on;
    g_built = g_failed = NONE;
    discard();
    if (!on) {
        gfx::set_border(nullptr, nullptr, 0, nullptr, 0);
        return;
    }
    prepare();
    if (g_ready.theme != NONE) commit();
    g_shade = 1;
    apply_dim();
}

void set_theme(Theme theme, float brightness) {
    g_theme = theme;
    g_brightness = std::clamp(brightness, 0.0f, 1.0f);
}

void update() {
    if (!g_on) return;
    if (g_built != (int)g_theme && g_failed != (int)g_theme) {
        prepare();
        if (g_built != NONE && g_shade > 0) g_shade = std::max(0.0f, g_shade - FADE_STEP);
        else if (g_ready.theme != NONE) {
            commit();
            g_shade = 0;
        }
    } else {
        discard();
        if (g_shade < 1) g_shade = std::min(1.0f, g_shade + FADE_STEP);
    }
    if (g_built == (int)Theme::Headspace && g_period > 0) {
        g_scroll += SPEED * images::SCALE_X;
        if (g_scroll >= g_period) g_scroll -= g_period;
        gfx::set_border_scroll(g_scroll);
    }
    apply_dim();
}

}
