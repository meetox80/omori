#include "border_themes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

#include "image.h"
#include "value.h"

namespace border {

static const Rgb WHITE{255, 255, 255}, BLACK{0, 0, 0};

struct Sides {
    float left, right, top, bottom, column, xl, xr, height;
};

static Sides sides(const Painter& p) {
    Sides s;
    s.left = p.left();
    s.right = p.right();
    s.top = p.top();
    s.bottom = p.bottom();
    s.column = std::min(-p.left(), p.right() - 640);
    s.xl = p.left() * 0.5f;
    s.xr = (640 + p.right()) * 0.5f;
    s.height = p.bottom() - p.top();
    return s;
}

static float noise(int seed) {
    uint32_t x = (uint32_t)seed * 2654435761u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    return (float)(x & 0xFFFF) / 65536.0f;
}

static Sprite chalk(const char* sheet, int col, int row) { return load_sprite("img/system", sheet, col * 108, row * 108, 108, 108); }

static Sprite inked(const char* sheet, int col, int row, Rgb color) {
    Sprite s = chalk(sheet, col, row);
    ink(s, color);
    return trimmed(std::move(s));
}

static Sprite filled(const char* sheet, int col, int row, Rgb fill, Rgb line) {
    Sprite s = chalk(sheet, col, row);
    sticker(s, fill, line);
    return trimmed(std::move(s));
}

static Sprite object(const char* name, int col, int row, int w = 32, int h = 32) {
    return trimmed(load_sprite("img/characters", name, col * w, row * h, w, h));
}

static void pixel(Painter& p, const Sprite& s, float x, float y, float unit, float angle = 0) {
    p.draw(s, x, y, s.ow * unit, s.oh * unit, angle, true);
}

static void frame(Painter& p, float grow, Rgb c) { p.rect(-grow, -grow, 640 + grow, 480 + grow, c); }

static void sketch_side(Painter& p, float x0, float y0, float x1, float y1, float width, Rgb c, int seed) {
    float length = std::fabs(x1 - x0) + std::fabs(y1 - y0);
    int steps = std::max(1, (int)(length / 28));
    float px = x0, py = y0;
    for (int i = 1; i <= steps; i++) {
        float t = (float)i / steps, wobble = i < steps ? 2.4f : 0.0f;
        float nx = x0 + (x1 - x0) * t + (noise(seed + i) - 0.5f) * wobble;
        float ny = y0 + (y1 - y0) * t + (noise(seed + 500 + i) - 0.5f) * wobble;
        p.line(px, py, nx, ny, width, c);
        px = nx;
        py = ny;
    }
}

static void sketch_frame(Painter& p, float grow, float width, Rgb c) {
    float x0 = -grow, y0 = -grow, x1 = 640 + grow, y1 = 480 + grow;
    sketch_side(p, x0, y0, x1, y0, width, c, 10);
    sketch_side(p, x1, y0, x1, y1, width, c, 80);
    sketch_side(p, x1, y1, x0, y1, width, c, 150);
    sketch_side(p, x0, y1, x0, y0, width, c, 220);
}

static void sparkle(Painter& p, float x, float y, float r, Rgb c) {
    for (int i = -8; i <= 8; i++) {
        float t = (float)i / 8.0f, k = 1.0f - std::fabs(t);
        float size = r * 0.3f * k * k + 0.7f;
        p.disc(x + t * r, y, size, size, c);
        p.disc(x, y + t * r, size, size, c);
    }
}

static void red_hands(Painter& p, const Sides& s) {
    Sprite down = object("dw_objects_wsnb", 9, 0), leftward = object("dw_objects_wsnb", 9, 1);
    Sprite rightward = object("dw_objects_wsnb", 9, 2), up = object("dw_objects_wsnb", 9, 3);
    float reach = std::min(s.column * 0.9f, 120.0f), unit = reach / 29.0f;
    for (int i = 0; i < 6; i++) {
        float y = s.top + s.height * (i + 0.1f) / 6.0f;
        pixel(p, rightward, s.left + reach * (0.2f + 0.35f * noise(i + 3)), y, unit, (noise(i + 11) - 0.5f) * 0.9f);
        pixel(p, leftward, s.right - reach * (0.2f + 0.35f * noise(i + 23)), y + s.height / 12.0f, unit, (noise(i + 31) - 0.5f) * 0.9f);
    }
    for (int i = 0; i < 5; i++) {
        float x = 40 + i * 140.0f;
        pixel(p, down, x, s.top + 4, unit * 0.6f, (noise(i + 41) - 0.5f) * 0.6f);
        pixel(p, up, x + 70, s.bottom - 4, unit * 0.6f, (noise(i + 53) - 0.5f) * 0.6f);
    }
}

static void omori(Painter& p, const Sides& s, bool hands) {
    p.clear(WHITE);
    if (hands) red_hands(p, s);
    sketch_frame(p, 5, 3.5f, BLACK);
    Sprite rose = inked("itemimportant", 0, 8, BLACK);
    Sprite bulb = object("dw_objects_wsnb", 9, 4), laptop = object("dw_objects_wsnb", 0, 0), mewo = object("dw_objects_wsnb", 6, 1);
    Sprite tissue = object("dw_objects_wsnb", 3, 4), knife = object("dw_objects_wsnb", 0, 4);
    float item = std::min(s.column * 0.6f, 74.0f), unit = item / 25.0f, step = s.height / 6.0f;
    for (float x : {s.xl, s.xr}) {
        float y = s.top + step * 0.5f;
        p.fit(rose, x, y, item);
        pixel(p, bulb, x, y + step, std::min(unit, step / bulb.oh));
        pixel(p, laptop, x, y + step * 2, unit);
        pixel(p, mewo, x, y + step * 3, unit);
        pixel(p, tissue, x, y + step * 4, unit);
        pixel(p, knife, x, y + step * 5, unit);
    }
}

static void aubrey(Painter& p, const Sides& s) {
    const Rgb line{158, 58, 196}, rim{196, 88, 222}, cream{255, 244, 190}, pink{255, 170, 228};
    p.gradient({150, 222, 255}, {250, 192, 242});
    float band = std::clamp(s.column * 0.15f, 10.0f, 24.0f), r = band * 0.8f, pitch = r * 1.75f;
    int across = std::max(1, (int)std::lround((640 + band * 2) / pitch)), down = std::max(1, (int)std::lround((480 + band * 2) / pitch));
    auto scallops = [&](float radius, Rgb c) {
        for (int i = 0; i <= across; i++) {
            float x = -band + (640 + band * 2) * i / across;
            p.disc(x, -band, radius, radius, c);
            p.disc(x, 480 + band, radius, radius, c);
        }
        for (int i = 0; i <= down; i++) {
            float y = -band + (480 + band * 2) * i / down;
            p.disc(-band, y, radius, radius, c);
            p.disc(640 + band, y, radius, radius, c);
        }
    };
    scallops(r + 2.5f, rim);
    frame(p, band + 2.5f, rim);
    scallops(r, cream);
    frame(p, band, cream);
    Sprite icons[6] = {filled("itemweapon", 4, 3, {255, 232, 170}, line), filled("itemweapon", 2, 2, {204, 172, 255}, line),
                       filled("itemcharms", 5, 0, pink, line),            filled("itemcharms", 3, 4, {255, 140, 190}, line),
                       filled("itemcharms", 2, 0, WHITE, line),           filled("itemcharms", 1, 0, {255, 232, 170}, line)};
    float room = -s.left - band - r - 4, size = std::min(room * 0.95f, 66.0f), centre = (s.left - band - r) * 0.5f, step = s.height / 5.0f;
    for (int i = 0; i < 5; i++) {
        float y = s.top + step * (i + 0.5f), lean = (i & 1) ? 0.28f : -0.28f;
        p.fit(icons[i], centre + (noise(i + 2) - 0.5f) * room * 0.2f, y, size, lean);
        p.fit(icons[(i + 3) % 6], 640 - centre + (noise(i + 9) - 0.5f) * room * 0.2f, y, size, -lean);
    }
    for (int i = 0; i < 12; i++) {
        float x = (i & 1) ? 640 - centre : centre;
        x += (noise(i + 60) - 0.5f) * room;
        sparkle(p, x, s.top + s.height * ((float)(i / 2) + 0.95f) / 6.0f, 4 + noise(i + 70) * 5, (i % 3) ? WHITE : Rgb{255, 240, 150});
    }
}

static void kel(Painter& p, const Sides& s) {
    static const Rgb colors[6] = {{158, 200, 246}, {96, 84, 222}, {206, 245, 204}, {255, 230, 188}, {240, 182, 250}, {252, 250, 255}};
    const Rgb ruling{112, 72, 214};
    float cell = s.column >= 140 ? s.column / 3 : s.column / 2;
    int i0 = (int)std::floor(s.left / cell), i1 = (int)std::ceil(s.right / cell);
    int j0 = (int)std::floor(s.top / cell), j1 = (int)std::ceil(s.bottom / cell);
    auto color_of = [](int i, int j) { return ((i * 2 + j * 3 + (int)(noise(i * 31 + j * 57) * 2)) % 6 + 6) % 6; };
    for (int j = j0; j < j1; j++)
        for (int i = i0; i < i1; i++) p.rect(i * cell, j * cell, (i + 1) * cell, (j + 1) * cell, colors[color_of(i, j)]);
    for (int i = i0; i <= i1; i++) p.rect(i * cell - 1, s.top, i * cell + 1, s.bottom, ruling);
    for (int j = j0; j <= j1; j++) p.rect(s.left, j * cell - 1, s.right, j * cell + 1, ruling);
    static const struct {
        const char* sheet;
        int col, row;
    } list[8] = {{"itemweapon", 2, 1},      {"itemweapon", 0, 3}, {"itemconsumables", 3, 0}, {"itemconsumables", 0, 4},
                 {"itemconsumables", 1, 1}, {"itemcharms", 1, 1}, {"itemcharms", 5, 5},      {"itemweapon", 1, 1}};
    Sprite light[8], dark[8];
    for (int k = 0; k < 8; k++) {
        light[k] = inked(list[k].sheet, list[k].col, list[k].row, WHITE);
        dark[k] = inked(list[k].sheet, list[k].col, list[k].row, ruling);
    }
    int next = 0;
    for (int j = j0; j < j1; j++) {
        for (int i = i0; i < i1; i++) {
            if ((((i + j * 2) % 3) + 3) % 3 != 0) continue;
            float cx = (i + 0.5f) * cell, cy = (j + 0.5f) * cell;
            if (cx > -cell * 0.5f && cx < 640 + cell * 0.5f && cy > -cell * 0.5f && cy < 480 + cell * 0.5f) continue;
            int k = next++ % 8;
            p.fit(color_of(i, j) == 1 ? light[k] : dark[k], cx, cy, cell * 0.78f, (noise(i * 7 + j * 13) - 0.5f) * 0.6f);
        }
    }
    frame(p, 8, ruling);
    frame(p, 6, WHITE);
}

static void hero(Painter& p, const Sides& s) {
    const Rgb edge{196, 92, 52}, gold{246, 188, 92}, shine{255, 222, 140}, carve{214, 118, 58}, pale{255, 236, 178}, red{220, 84, 96};
    p.clear({251, 249, 255});
    for (float x = std::floor(s.left / 18) * 18; x < s.right; x += 18) {
        p.rect(x, s.top, x + 3, s.bottom, {196, 228, 250});
        p.rect(x + 9, s.top, x + 10, s.bottom, {255, 208, 224});
    }
    float band = std::clamp(s.column * 0.2f, 14.0f, 30.0f);
    frame(p, band + 2, edge);
    frame(p, band, gold);
    frame(p, band * 0.68f, shine);
    frame(p, band * 0.5f, carve);
    frame(p, band * 0.4f, gold);
    frame(p, band * 0.18f, pale);
    for (float x = 10; x < 640; x += 20) {
        p.disc(x, -band * 0.84f, band * 0.11f, band * 0.11f, carve);
        p.disc(x, 480 + band * 0.84f, band * 0.11f, band * 0.11f, carve);
    }
    for (float y = 10; y < 480; y += 20) {
        p.disc(-band * 0.84f, y, band * 0.11f, band * 0.11f, carve);
        p.disc(640 + band * 0.84f, y, band * 0.11f, band * 0.11f, carve);
    }
    Sprite mirror = trimmed(load_sprite("img/characters", "dw_mirror", 0, 0, 32, 56));
    Sprite letter = object("dw_objects", 6, 7), portrait = object("dw_objects", 8, 7);
    Sprite trophy = filled("itemweapon", 4, 0, {255, 214, 90}, {164, 82, 40});
    float room = -s.left - band - 4, centre = (s.left - band) * 0.5f, right = 640 - centre;
    float unit = std::min(room / 32.0f, 2.6f), tall = std::min(room * 1.9f, s.height * 0.3f);
    pixel(p, mirror, centre, s.top + s.height * 0.42f, tall / mirror.oh);
    pixel(p, letter, centre, s.top + s.height * 0.73f, unit, -0.12f);
    p.fit(trophy, centre, s.top + s.height * 0.13f, std::min(room * 0.95f, 82.0f), -0.1f);
    pixel(p, mirror, right, s.top + s.height * 0.6f, tall / mirror.oh);
    pixel(p, portrait, right, s.top + s.height * 0.26f, unit, 0.1f);
    p.fit(trophy, right, s.top + s.height * 0.88f, std::min(room * 0.95f, 82.0f), 0.1f);
    for (int i = 0; i < 14; i++) {
        float x = (i & 1) ? right : centre;
        x += (noise(i + 5) - 0.5f) * room;
        sparkle(p, x, s.top + s.height * ((float)(i / 2) + 0.3f) / 7.0f, 4 + noise(i + 15) * 4, red);
    }
    const Rgb line{176, 52, 84};
    Sprite roses[3] = {filled("itemimportant", 0, 8, {240, 112, 132}, line), filled("itemimportant", 0, 8, {255, 210, 90}, line),
                       filled("itemimportant", 0, 8, {134, 192, 240}, {60, 92, 170})};
    float size = std::min(band * 2.6f, 74.0f);
    float ys[4] = {-band * 0.5f, 160, 330, 480 + band * 0.5f};
    for (int i = 0; i < 4; i++) {
        p.fit(roses[i % 3], -band * 0.7f, ys[i], size, -0.7f + i * 0.45f);
        p.fit(roses[(i + 1) % 3], 640 + band * 0.7f, ys[i], size, 0.7f - i * 0.45f);
    }
}

static void mari(Painter& p, const Sides& s) {
    const Rgb grass{92, 178, 140}, outline{178, 62, 92}, red{250, 112, 102}, cloth{255, 251, 248};
    p.clear({196, 242, 218});
    for (int i = 0; i < 160; i++) {
        float x = (i & 1) ? -noise(i + 1) * -s.left : 640 + noise(i + 1) * (s.right - 640);
        float y = s.top + noise(i + 201) * s.height;
        for (int k = -1; k <= 1; k++) p.line(x, y, x + k * 4.0f, y - 7 + std::abs(k) * 2.0f, 1.4f, grass);
    }
    float w = std::clamp(s.column * 0.32f, 16.0f, 50.0f);
    frame(p, w + 2.5f, outline);
    int across = std::max(1, (int)std::lround((640 + w * 2) / w)) | 1, down = std::max(1, (int)std::lround((480 + w * 2) / w)) | 1;
    float cw = (640 + w * 2) / across, ch = (480 + w * 2) / down;
    for (int j = 0; j < down; j++)
        for (int i = 0; i < across; i++)
            p.rect(-w + i * cw, -w + j * ch, -w + (i + 1) * cw, -w + (j + 1) * ch, ((i + j) & 1) ? cloth : red);
    Sprite basket = object("!fa_objects_2", 1, 4), melon = object("dw_objects", 0, 3), sandwich = object("!fa_objects_2", 4, 5);
    Sprite orange = filled("itemweapon", 0, 1, {255, 164, 66}, {170, 82, 40});
    Sprite berries = filled("itemimportant", 3, 13, {244, 88, 104}, {140, 40, 80});
    Sprite drink = filled("itemconsumables", 3, 4, {255, 232, 120}, {150, 100, 40});
    Sprite flowers = filled("itemimportant", 0, 7, WHITE, {60, 110, 140});
    float room = -s.left - w - 4, size = std::min(room * 0.95f, 70.0f), unit = size / 30.0f;
    float centre = (s.left - w) * 0.5f, right = 640 - centre;
    pixel(p, basket, centre + 6, s.top + s.height * 0.13f, unit * 1.25f, -0.08f);
    pixel(p, melon, centre - 4, s.top + s.height * 0.38f, unit);
    p.fit(orange, centre + 10, s.top + s.height * 0.56f, size * 0.85f, 0.2f);
    p.fit(flowers, centre, s.top + s.height * 0.82f, size * 1.35f, -0.25f);
    p.fit(drink, right, s.top + s.height * 0.13f, size * 1.1f, 0.12f);
    pixel(p, sandwich, right - 4, s.top + s.height * 0.38f, unit);
    p.fit(berries, right + 4, s.top + s.height * 0.62f, size, -0.2f);
    pixel(p, basket, right - 6, s.top + s.height * 0.85f, unit * 1.25f, 0.08f);
}

static void basil(Painter& p, const Sides& s) {
    const Rgb rim{122, 70, 188}, page{250, 236, 204}, crease{208, 184, 150}, leaf{124, 196, 152}, stem{74, 100, 150};
    p.clear({206, 238, 222});
    for (int i = 0; i < 90; i++) {
        float x = (i & 1) ? -noise(i + 7) * -s.left : 640 + noise(i + 7) * (s.right - 640);
        float y = s.top + noise(i + 307) * s.height, a = noise(i + 607) * 6.2832f, cs = std::cos(a), sn = std::sin(a);
        for (int k = 0; k <= 10; k++) {
            float t = k / 10.0f, r = 0.6f + 3.2f * std::sin(t * 3.14159f);
            p.disc(x + cs * 13 * t, y + sn * 13 * t, r, r, leaf, 0.85f);
        }
    }
    float band = std::clamp(s.column * 0.14f, 11.0f, 22.0f);
    frame(p, band + 2.5f, rim);
    frame(p, band, page);
    frame(p, band * 0.45f + 1.5f, crease);
    frame(p, band * 0.45f, page);
    for (float y : {-band - 2.5f, 480 + band + 2.5f}) {
        float dir = y < 0 ? 1.0f : -1.0f;
        p.line(304, y, 320, y + dir * band * 0.8f, 2.5f, rim);
        p.line(320, y + dir * band * 0.8f, 336, y, 2.5f, rim);
        p.line(320, y + dir * band * 0.8f, 320, y + dir * band, 2.0f, rim);
    }
    Sprite pots[4] = {object("fa_flowers", 0, 0), object("fa_flowers", 1, 0), object("fa_flowers", 6, 0), object("fa_flowers", 11, 0)};
    Sprite sunflower = filled("itemcharms", 2, 0, {255, 208, 72}, stem), tulip = filled("itemcharms", 6, 10, {255, 250, 252}, stem);
    Sprite rose = filled("itemimportant", 0, 8, {130, 182, 244}, stem), bouquet = filled("itemimportant", 0, 7, {216, 188, 250}, stem);
    Sprite cactus = filled("itemcharms", 1, 1, {150, 214, 140}, stem), can = filled("itemcharms", 0, 12, {170, 210, 246}, stem);
    Sprite crown = filled("itemcharms", 1, 12, {255, 190, 214}, stem);
    float room = -s.left - band - 4, size = std::min(room * 0.92f, 76.0f), unit = size / 34.0f;
    float centre = (s.left - band) * 0.5f, right = 640 - centre, step = s.height / 6.0f, y = s.top + step * 0.5f;
    p.fit(bouquet, centre, y, size, -0.35f);
    p.fit(sunflower, centre - 4, y + step, size * 1.1f, -0.15f);
    pixel(p, pots[0], centre + 4, y + step * 2, unit);
    p.fit(tulip, centre, y + step * 3, size, 0.25f);
    pixel(p, pots[1], centre - 4, y + step * 4, unit);
    p.fit(cactus, centre, y + step * 5, size);
    p.fit(can, right, y, size);
    pixel(p, pots[2], right - 4, y + step, unit);
    p.fit(rose, right, y + step * 2, size * 1.1f, 0.3f);
    pixel(p, pots[3], right + 4, y + step * 3, unit);
    p.fit(crown, right, y + step * 4, size, -0.2f);
    p.fit(sunflower, right, y + step * 5, size, 0.2f);
}

static uint16_t half(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static Sprite power_line() {
    constexpr int FIRST_ROW = 18, COLS = 14, ROWS = 12, TILE = 32;
    Sprite out = images::exists("border", "skyline") ? load_sprite("border", "skyline") : Sprite();
    if (!out.empty()) return out;
    Document doc;
    if (!doc.load_data("maps/map013.bin")) return out;
    const Value& t = doc.root()["tiled"];
    const Value &rects = t["rects"], &table = t["tiles"], &layers = t["layers"];
    int width = t["w"].as_int();
    Image* atlas = images::get_path("maps/map013");
    if (!atlas || width < COLS) return out;
    float k = 0;
    Sprite tile;
    for (size_t layer = 6; layer <= 8 && layer < layers.size(); layer++) {
        const Value& cells = layers[layer][6];
        for (int cy = 0; cy < ROWS; cy++) {
            for (int cx = 0; cx < COLS; cx++) {
                if (layer == 8 && cy < 7) continue;
                size_t at = ((size_t)(FIRST_ROW + cy) * width + cx) * 2;
                if (at + 2 > cells.size()) continue;
                int v = half(cells.bytes + at);
                if (!v || (size_t)v * 4 > table.size()) continue;
                int index = (int16_t)half(table.bytes + (size_t)(v - 1) * 4);
                if (index < 0 || (size_t)(index + 1) * 14 > rects.size()) continue;
                const uint8_t* r = rects.bytes + (size_t)index * 14;
                int page = (int16_t)half(r), x = (int16_t)half(r + 2), y = (int16_t)half(r + 4);
                int w = (int16_t)half(r + 6), h = (int16_t)half(r + 8), ow = (int16_t)half(r + 10);
                if (w <= 0 || h <= 0 || ow <= 0) continue;
                if (out.empty()) {
                    k = (float)w / (float)ow;
                    if (!out.create((int)std::lround(COLS * TILE * k), (int)std::lround(ROWS * TILE * k))) return out;
                    out.ow = COLS * TILE;
                    out.oh = ROWS * TILE;
                }
                if ((tile.w != w || tile.h != h) && !tile.create(w, h)) return out;
                images::read_rect(atlas, x, page * 512 + y, w, h, tile.px, (size_t)w);
                int dx = (int)std::lround(cx * TILE * k), dy = (int)std::lround(cy * TILE * k);
                for (int j = 0; j < h && dy + j < out.h; j++) {
                    for (int i = 0; i < w && dx + i < out.w; i++) {
                        uint32_t src = tile.px[(size_t)j * w + i];
                        uint32_t& dst = out.px[(size_t)(dy + j) * out.w + dx + i];
                        int inv = 255 - (int)(src >> 24);
                        uint32_t mixed = 0;
                        for (int shift = 0; shift < 32; shift += 8)
                            mixed |= (uint32_t)std::min(255, (int)((src >> shift) & 255) + (int)((dst >> shift) & 255) * inv / 255) << shift;
                        dst = mixed;
                    }
                }
            }
        }
    }
    return out;
}

static void skyline(Painter& p, const Sides& s, Rgb toward, float amount) {
    Sprite line = power_line();
    if (line.empty()) return;
    shade(line, toward, amount);
    Rgb ground{(int)(toward.r * amount), (int)(toward.g * amount), (int)(toward.b * amount)};
    float base = s.bottom + 32;
    p.rect(s.left, base - 130, s.right, s.bottom, ground);
    for (float x : {s.xl, s.xr}) p.draw(line, x - 16, base - line.oh * 0.5f, line.ow, line.oh, 0, true);
}

static void repaint(Sprite& s, float r, float g, float b) {
    for (size_t i = 0; i < (size_t)s.w * s.h; i++) {
        uint32_t c = s.px[i];
        int lum = (int)((c & 255) * 77 + ((c >> 8) & 255) * 150 + ((c >> 16) & 255) * 29) >> 8;
        s.px[i] = gfx::rgba(std::min(255, (int)(lum * r)), std::min(255, (int)(lum * g)), std::min(255, (int)(lum * b)), (int)(c >> 24));
    }
}

static void rain(Painter& p, const Sides& s, float alpha) {
    for (int i = 0; i < 260; i++) {
        float x = (i & 1) ? -noise(i + 9) * -s.left : 640 + noise(i + 9) * (s.right - 640);
        float y = s.top + noise(i + 409) * s.height, length = 10 + noise(i + 809) * 10;
        p.line(x, y, x - length * 0.3f, y + length, 1.1f, {232, 240, 250}, alpha);
    }
}

static void day(Painter& p, const Sides& s, bool raining) {
    p.clear({140, 196, 248});
    Sprite clouds = load_sprite("img/parallaxes", "!polaroidbg_fa_day");
    if (raining) repaint(clouds, 0.74f, 0.79f, 0.84f);
    p.tile(clouds, s.left, s.top, 600, 600);
    if (raining) rain(p, s, 0.55f);
    skyline(p, s, raining ? Rgb{56, 58, 78} : Rgb{66, 70, 104}, 0.62f);
}

static void sunset(Painter& p, const Sides& s) {
    p.clear({236, 160, 180});
    Sprite sky = load_sprite("img/parallaxes", "sunset_sky");
    if (!sky.empty()) {
        float width = s.height * sky.ow / sky.oh;
        p.tile(sky, 320 - width * 0.5f, s.top, width, s.height);
    }
    skyline(p, s, {76, 62, 104}, 0.62f);
}

static void night(Painter& p, const Sides& s, bool raining) {
    p.clear({5, 6, 10});
    Sprite sky = load_sprite("img/parallaxes", "fa_sky_night");
    if (!sky.empty()) {
        float width = std::max(s.right - s.left, s.height * sky.ow / sky.oh), height = width * sky.oh / sky.ow;
        p.tile(sky, 320 - width * 0.5f, s.bottom - height, width, height, raining ? Rgb{120, 130, 190} : Rgb{170, 180, 255});
    }
    if (raining) rain(p, s, 0.2f);
    skyline(p, s, {10, 12, 26}, 0.84f);
}

static void backdrop(Painter& p, const char* name, float scale, Rgb multiply) {
    p.clear(BLACK);
    Sprite s = load_sprite("img/parallaxes", name);
    if (!s.empty()) p.tile(s, p.left(), p.top(), s.ow * scale, s.oh * scale, multiply);
}

static void fear(Painter& p) {
    p.clear(BLACK);
    Sprite vines = load_sprite("img/parallaxes", "save_menu_bg");
    if (vines.empty()) return;
    repaint(vines, 0.06f, 0.3f, 2.4f);
    p.tile(vines, p.left(), p.top(), vines.ow, vines.oh);
}

void paint_theme(Theme theme, Painter& p) {
    Sides s = sides(p);
    switch (theme) {
        case Theme::Omori: omori(p, s, false); break;
        case Theme::RedHands: omori(p, s, true); break;
        case Theme::Aubrey: aubrey(p, s); break;
        case Theme::Kel: kel(p, s); break;
        case Theme::Hero: hero(p, s); break;
        case Theme::Mari: mari(p, s); break;
        case Theme::Basil: basil(p, s); break;
        case Theme::WhiteSpace: p.clear(WHITE); break;
        case Theme::BlackSpace: backdrop(p, "!bg_remina", 1.0f, {90, 90, 96}); break;
        case Theme::RedSpace: backdrop(p, "red_hands_parallax", 1.0f, {210, 190, 190}); break;
        case Theme::Fear: fear(p); break;
        case Theme::Day: day(p, s, false); break;
        case Theme::DayRain: day(p, s, true); break;
        case Theme::Sunset: sunset(p, s); break;
        case Theme::Night: night(p, s, false); break;
        case Theme::NightRain: night(p, s, true); break;
        default: p.clear(BLACK); break;
    }
}

}
