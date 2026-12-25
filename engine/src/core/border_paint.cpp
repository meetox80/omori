#include "border_paint.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "image.h"

namespace border {

static int red(uint32_t c) { return (int)(c & 255); }
static int green(uint32_t c) { return (int)((c >> 8) & 255); }
static int blue(uint32_t c) { return (int)((c >> 16) & 255); }
static int alpha(uint32_t c) { return (int)(c >> 24); }

Sprite::Sprite(Sprite&& o) noexcept : px(o.px), w(o.w), h(o.h), ow(o.ow), oh(o.oh) { o.px = nullptr; }

Sprite& Sprite::operator=(Sprite&& o) noexcept {
    if (this != &o) {
        std::free(px);
        px = o.px;
        w = o.w;
        h = o.h;
        ow = o.ow;
        oh = o.oh;
        o.px = nullptr;
    }
    return *this;
}

Sprite::~Sprite() { std::free(px); }

bool Sprite::create(int width, int height) {
    std::free(px);
    px = nullptr;
    w = h = 0;
    ow = oh = 0;
    if (width <= 0 || height <= 0) return false;
    px = (uint32_t*)std::calloc((size_t)width * height, 4);
    if (!px) return false;
    w = width;
    h = height;
    ow = (float)width;
    oh = (float)height;
    return true;
}

static Image* border_copy(const char* folder, const char* name) {
    std::string path = std::string("border/") + folder;
    return images::exists(path, name) ? images::get(path, name) : nullptr;
}

Image* artwork(const char* folder, const char* name) {
    Image* img = border_copy(folder, name);
    return img ? img : images::get(folder, name);
}

static Sprite cut(Image* img, int x, int y, int w, int h) {
    Sprite s;
    if (!img || img->w <= 0 || img->h <= 0) return s;
    float fx = img->fx > 0 ? img->fx : 1, fy = img->fy > 0 ? img->fy : 1;
    int sx = (int)std::lround(x * fx), sy = (int)std::lround(y * fy);
    int sw = w ? (int)std::lround(w * fx) : img->w, sh = h ? (int)std::lround(h * fy) : img->h;
    sw = std::min(sw, img->w - sx);
    sh = std::min(sh, img->h - sy);
    if (!s.create(sw, sh)) return s;
    images::read_rect(img, sx, sy, sw, sh, s.px, (size_t)sw);
    s.ow = (float)sw / fx;
    s.oh = (float)sh / fy;
    return s;
}

Sprite load_sprite(const char* folder, const char* name, int x, int y, int w, int h) {
    Sprite s = cut(border_copy(folder, name), x, y, w, h);
    return s.empty() ? cut(images::get(folder, name), x, y, w, h) : std::move(s);
}

Sprite trimmed(Sprite s) {
    if (s.empty()) return s;
    int x0 = s.w, y0 = s.h, x1 = 0, y1 = 0;
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w; x++) {
            if (alpha(s.px[(size_t)y * s.w + x]) < 24) continue;
            x0 = std::min(x0, x);
            y0 = std::min(y0, y);
            x1 = std::max(x1, x + 1);
            y1 = std::max(y1, y + 1);
        }
    }
    if (x1 <= x0 || y1 <= y0) return s;
    Sprite t;
    if (!t.create(x1 - x0, y1 - y0)) return s;
    for (int y = y0; y < y1; y++) std::memcpy(t.px + (size_t)(y - y0) * t.w, s.px + (size_t)y * s.w + x0, (size_t)t.w * 4);
    t.ow = s.ow * (float)t.w / (float)s.w;
    t.oh = s.oh * (float)t.h / (float)s.h;
    return t;
}

static int coverage(uint32_t c) {
    int lum = (red(c) * 77 + green(c) * 150 + blue(c) * 29) >> 8;
    return std::clamp((lum - 24) * 7 / 4, 0, 255);
}

static uint32_t premultiplied(Rgb c, int a) { return gfx::rgba(c.r * a / 255, c.g * a / 255, c.b * a / 255, a); }

void ink(Sprite& s, Rgb color) {
    for (size_t i = 0; i < (size_t)s.w * s.h; i++) s.px[i] = premultiplied(color, coverage(s.px[i]));
}

void sticker(Sprite& s, Rgb fill, Rgb line) {
    if (s.empty()) return;
    int w = s.w, h = s.h, grow = std::max(1, (int)std::lround(w / 48.0f));
    size_t n = (size_t)w * h;
    std::vector<uint8_t> cover(n), wall(n), outside(n);
    for (size_t i = 0; i < n; i++) cover[i] = (uint8_t)coverage(s.px[i]);
    auto dilate = [&](const std::vector<uint8_t>& in, std::vector<uint8_t>& out, int r, int limit) {
        std::vector<uint8_t> pass(n);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint8_t v = 0;
                for (int k = std::max(0, x - r); k <= std::min(w - 1, x + r); k++) v |= in[(size_t)y * w + k] > limit;
                pass[(size_t)y * w + x] = v;
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint8_t v = 0;
                for (int k = std::max(0, y - r); k <= std::min(h - 1, y + r); k++) v |= pass[(size_t)k * w + x];
                out[(size_t)y * w + x] = v;
            }
    };
    dilate(cover, wall, grow, 90);
    std::vector<int> stack;
    auto push = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        size_t i = (size_t)y * w + x;
        if (outside[i] || wall[i]) return;
        outside[i] = 1;
        stack.push_back((int)i);
    };
    for (int x = 0; x < w; x++) {
        push(x, 0);
        push(x, h - 1);
    }
    for (int y = 0; y < h; y++) {
        push(0, y);
        push(w - 1, y);
    }
    while (!stack.empty()) {
        int i = stack.back();
        stack.pop_back();
        int x = i % w, y = i / w;
        push(x - 1, y);
        push(x + 1, y);
        push(x, y - 1);
        push(x, y + 1);
    }
    std::vector<uint8_t> margin(n);
    dilate(outside, margin, grow, 0);
    for (size_t i = 0; i < n; i++) {
        int c = cover[i];
        if (!margin[i]) {
            Rgb m{(fill.r * (255 - c) + line.r * c) / 255, (fill.g * (255 - c) + line.g * c) / 255, (fill.b * (255 - c) + line.b * c) / 255};
            s.px[i] = premultiplied(m, 255);
        } else {
            s.px[i] = premultiplied(line, c);
        }
    }
}

void shade(Sprite& s, Rgb toward, float amount) {
    int k = (int)std::lround(std::clamp(amount, 0.0f, 1.0f) * 256);
    for (size_t i = 0; i < (size_t)s.w * s.h; i++) {
        uint32_t c = s.px[i];
        int a = alpha(c);
        int r = (red(c) * (256 - k) + toward.r * a / 255 * k) >> 8;
        int g = (green(c) * (256 - k) + toward.g * a / 255 * k) >> 8;
        int b = (blue(c) * (256 - k) + toward.b * a / 255 * k) >> 8;
        s.px[i] = gfx::rgba(r, g, b, a);
    }
}

Painter::Painter(const gfx::BorderRect& canvas, const gfx::BorderRect& window, float offset_x, float offset_y, float scale_x, float scale_y) {
    w_ = canvas.x1 - canvas.x0;
    h_ = canvas.y1 - canvas.y0;
    if (w_ <= 0 || h_ <= 0) return;
    kx_ = scale_x;
    ky_ = scale_y;
    ox_ = offset_x - (float)canvas.x0;
    oy_ = offset_y - (float)canvas.y0;
    hole_ = {window.x0 - canvas.x0, window.y0 - canvas.y0, window.x1 - canvas.x0, window.y1 - canvas.y0};
    left_ = -ox_ / kx_;
    top_ = -oy_ / ky_;
    right_ = ((float)w_ - ox_) / kx_;
    bottom_ = ((float)h_ - oy_) / ky_;
    px_ = (uint16_t*)std::calloc((size_t)w_ * h_, 2);
}

Painter::~Painter() { std::free(px_); }

static uint16_t pack(int r, int g, int b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

void Painter::blend(int x, int y, int r, int g, int b, int a) {
    uint16_t& d = px_[(size_t)y * w_ + x];
    if (a < 255) {
        int v = d, dr = v >> 11, dg = (v >> 5) & 63, db = v & 31;
        int inv = 255 - a;
        r = std::min(255, r + ((dr << 3) | (dr >> 2)) * inv / 255);
        g = std::min(255, g + ((dg << 2) | (dg >> 4)) * inv / 255);
        b = std::min(255, b + ((db << 3) | (db >> 2)) * inv / 255);
    }
    d = pack(r, g, b);
}

bool Painter::bounds(float x0, float y0, float x1, float y1, int& ax, int& ay, int& bx, int& by) const {
    ax = std::max(0, (int)std::floor(x0 * kx_ + ox_));
    ay = std::max(0, (int)std::floor(y0 * ky_ + oy_));
    bx = std::min(w_, (int)std::ceil(x1 * kx_ + ox_));
    by = std::min(h_, (int)std::ceil(y1 * ky_ + oy_));
    return ax < bx && ay < by;
}

void Painter::clear(Rgb c) { std::fill(px_, px_ + (size_t)w_ * h_, pack(c.r, c.g, c.b)); }

void Painter::gradient(Rgb from, Rgb to) {
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = 0; y < h_; y++) {
        float t = h_ > 1 ? (float)y / (float)(h_ - 1) : 0;
        int r = (int)std::lround(from.r + (to.r - from.r) * t), g = (int)std::lround(from.g + (to.g - from.g) * t),
            b = (int)std::lround(from.b + (to.b - from.b) * t);
        for (int x = 0; x < w_; x++) {
            int d = bayer[y & 3][x & 3] / 2;
            px_[(size_t)y * w_ + x] = pack(std::min(255, r + d), std::min(255, g + d / 2), std::min(255, b + d));
        }
    }
}

void Painter::rect(float x0, float y0, float x1, float y1, Rgb c, float a) {
    int ax, ay, bx, by;
    if (!bounds(x0, y0, x1, y1, ax, ay, bx, by)) return;
    for (int y = ay; y < by; y++) {
        float cy = std::min((float)y + 1.0f, y1 * ky_ + oy_) - std::max((float)y, y0 * ky_ + oy_);
        if (cy <= 0) continue;
        for (int x = ax; x < bx; x++) {
            if (covered(x, y)) continue;
            float cx = std::min((float)x + 1.0f, x1 * kx_ + ox_) - std::max((float)x, x0 * kx_ + ox_);
            int v = (int)(a * std::min(cx, 1.0f) * std::min(cy, 1.0f) * 255.0f + 0.5f);
            if (v > 0) blend(x, y, c.r * v / 255, c.g * v / 255, c.b * v / 255, v);
        }
    }
}

void Painter::disc(float cx, float cy, float rx, float ry, Rgb c, float a) {
    int ax, ay, bx, by;
    if (rx <= 0 || ry <= 0 || !bounds(cx - rx, cy - ry, cx + rx, cy + ry, ax, ay, bx, by)) return;
    float soft = 1.0f / std::max(1.0f, std::min(rx * kx_, ry * ky_));
    for (int y = ay; y < by; y++) {
        float dy = (gy(y) - cy) / ry;
        for (int x = ax; x < bx; x++) {
            if (covered(x, y)) continue;
            float dx = (gx(x) - cx) / rx;
            float edge = (1.0f - std::sqrt(dx * dx + dy * dy)) / soft + 0.5f;
            int v = (int)(a * std::clamp(edge, 0.0f, 1.0f) * 255.0f + 0.5f);
            if (v > 0) blend(x, y, c.r * v / 255, c.g * v / 255, c.b * v / 255, v);
        }
    }
}

void Painter::line(float x0, float y0, float x1, float y1, float width, Rgb c, float a) {
    float half = width * 0.5f;
    int ax, ay, bx, by;
    if (!bounds(std::min(x0, x1) - half, std::min(y0, y1) - half, std::max(x0, x1) + half, std::max(y0, y1) + half, ax, ay, bx, by)) return;
    float dx = x1 - x0, dy = y1 - y0, len = dx * dx + dy * dy, k = std::min(kx_, ky_);
    for (int y = ay; y < by; y++) {
        float py = gy(y);
        for (int x = ax; x < bx; x++) {
            if (covered(x, y)) continue;
            float px = gx(x);
            float t = len > 0 ? std::clamp(((px - x0) * dx + (py - y0) * dy) / len, 0.0f, 1.0f) : 0;
            float ex = px - (x0 + dx * t), ey = py - (y0 + dy * t);
            float edge = (half - std::sqrt(ex * ex + ey * ey)) * k + 0.5f;
            int v = (int)(a * std::clamp(edge, 0.0f, 1.0f) * 255.0f + 0.5f);
            if (v > 0) blend(x, y, c.r * v / 255, c.g * v / 255, c.b * v / 255, v);
        }
    }
}

static uint32_t sample(const Sprite& s, float u, float v, bool crisp) {
    if (crisp) return s.px[(size_t)std::clamp((int)v, 0, s.h - 1) * s.w + std::clamp((int)u, 0, s.w - 1)];
    u -= 0.5f;
    v -= 0.5f;
    int x = (int)std::floor(u), y = (int)std::floor(v);
    int fx = (int)((u - x) * 256), fy = (int)((v - y) * 256);
    int x0 = std::clamp(x, 0, s.w - 1), x1 = std::clamp(x + 1, 0, s.w - 1);
    int y0 = std::clamp(y, 0, s.h - 1), y1 = std::clamp(y + 1, 0, s.h - 1);
    uint32_t q[4] = {s.px[(size_t)y0 * s.w + x0], s.px[(size_t)y0 * s.w + x1], s.px[(size_t)y1 * s.w + x0], s.px[(size_t)y1 * s.w + x1]};
    int weight[4] = {(256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy};
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        int sum = 0;
        for (int i = 0; i < 4; i++) sum += (int)((q[i] >> shift) & 255) * weight[i];
        out |= (uint32_t)((sum + 32768) >> 16) << shift;
    }
    return out;
}

void Painter::draw(const Sprite& s, float cx, float cy, float w, float h, float angle, bool crisp) {
    if (s.empty() || w <= 0 || h <= 0) return;
    float cs = std::cos(angle), sn = std::sin(angle);
    float ex = (std::fabs(cs) * w + std::fabs(sn) * h) * 0.5f, ey = (std::fabs(sn) * w + std::fabs(cs) * h) * 0.5f;
    int ax, ay, bx, by;
    if (!bounds(cx - ex, cy - ey, cx + ex, cy + ey, ax, ay, bx, by)) return;
    float ratio = std::max((float)s.w / (w * kx_), (float)s.h / (h * ky_));
    int n = std::clamp((int)std::ceil(ratio), 2, 3);
    float step = 1.0f / n;
    for (int y = ay; y < by; y++) {
        for (int x = ax; x < bx; x++) {
            if (covered(x, y)) continue;
            int sum[4] = {0, 0, 0, 0};
            for (int j = 0; j < n; j++) {
                float ly = ((float)y + (j + 0.5f) * step - oy_) / ky_ - cy;
                for (int i = 0; i < n; i++) {
                    float lx = ((float)x + (i + 0.5f) * step - ox_) / kx_ - cx;
                    float u = ((lx * cs + ly * sn) / w + 0.5f) * s.w, v = ((ly * cs - lx * sn) / h + 0.5f) * s.h;
                    if (u < 0 || v < 0 || u >= s.w || v >= s.h) continue;
                    uint32_t c = sample(s, u, v, crisp);
                    sum[0] += red(c);
                    sum[1] += green(c);
                    sum[2] += blue(c);
                    sum[3] += alpha(c);
                }
            }
            int a = sum[3] / (n * n);
            if (a > 0) blend(x, y, sum[0] / (n * n), sum[1] / (n * n), sum[2] / (n * n), a);
        }
    }
}

void Painter::fit(const Sprite& s, float cx, float cy, float size, float angle, bool crisp) {
    if (s.empty()) return;
    float longest = std::max(s.ow, s.oh);
    draw(s, cx, cy, size * s.ow / longest, size * s.oh / longest, angle, crisp);
}

void Painter::tile(const Sprite& s, float x, float y, float w, float h, Rgb multiply) {
    if (s.empty() || w <= 0 || h <= 0) return;
    for (int py = 0; py < h_; py++) {
        float v = (gy(py) - y) / h;
        v = (v - std::floor(v)) * s.h;
        for (int px = 0; px < w_; px++) {
            if (covered(px, py)) continue;
            float u = (gx(px) - x) / w;
            u = (u - std::floor(u)) * s.w;
            uint32_t c = sample(s, u, v, false);
            int a = alpha(c);
            if (a > 0) blend(px, py, red(c) * multiply.r / 255, green(c) * multiply.g / 255, blue(c) * multiply.b / 255, a);
        }
    }
}

struct Box {
    size_t begin, end;
    uint64_t weight;
    int axis, range;
};

static int channel(uint16_t bin, int axis) { return (bin >> (10 - axis * 5)) & 31; }

static void measure(Box& box, const std::vector<uint16_t>& bins, const uint32_t* count) {
    int lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
    box.weight = 0;
    for (size_t i = box.begin; i < box.end; i++) {
        box.weight += count[bins[i]];
        for (int a = 0; a < 3; a++) {
            int v = channel(bins[i], a);
            lo[a] = std::min(lo[a], v);
            hi[a] = std::max(hi[a], v);
        }
    }
    box.axis = 0;
    box.range = 0;
    for (int a = 0; a < 3; a++) {
        if (hi[a] - lo[a] > box.range) {
            box.range = hi[a] - lo[a];
            box.axis = a;
        }
    }
}

static uint16_t bin_of(uint16_t v) { return (uint16_t)(((v >> 1) & 0x7FE0) | (v & 31)); }

uint8_t* Painter::quantize(uint32_t* palette) const {
    size_t n = (size_t)w_ * h_;
    uint8_t* out = (uint8_t*)std::calloc(n, 1);
    uint32_t* count = (uint32_t*)std::calloc(32768, 4);
    uint8_t* index = (uint8_t*)std::calloc(32768, 1);
    if (!out || !count || !index) {
        std::free(out);
        std::free(count);
        std::free(index);
        return nullptr;
    }
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++)
            if (!covered(x, y)) count[bin_of(px_[(size_t)y * w_ + x])]++;
    std::vector<uint16_t> bins;
    for (int i = 0; i < 32768; i++)
        if (count[i]) bins.push_back((uint16_t)i);
    std::vector<Box> boxes;
    boxes.push_back({0, bins.size(), 0, 0, 0});
    measure(boxes[0], bins, count);
    while (boxes.size() < 256) {
        size_t pick = boxes.size();
        double best = 0;
        for (size_t i = 0; i < boxes.size(); i++) {
            double score = (double)boxes[i].range * boxes[i].range * std::sqrt((double)boxes[i].weight);
            if (score > best) {
                best = score;
                pick = i;
            }
        }
        if (pick == boxes.size()) break;
        Box box = boxes[pick];
        int axis = box.axis;
        std::sort(bins.begin() + box.begin, bins.begin() + box.end, [axis](uint16_t a, uint16_t b) { return channel(a, axis) < channel(b, axis); });
        uint64_t half = 0;
        size_t cut = box.begin;
        while (cut < box.end - 1 && half + count[bins[cut]] <= box.weight / 2) half += count[bins[cut++]];
        cut = std::max(cut, box.begin + 1);
        Box low{box.begin, cut, 0, 0, 0}, high{cut, box.end, 0, 0, 0};
        measure(low, bins, count);
        measure(high, bins, count);
        boxes[pick] = low;
        boxes.push_back(high);
    }
    for (int i = 0; i < 256; i++) palette[i] = gfx::rgba(0, 0, 0);
    for (size_t b = 0; b < boxes.size(); b++) {
        uint64_t sum[3] = {0, 0, 0}, total = 0;
        for (size_t i = boxes[b].begin; i < boxes[b].end; i++) {
            uint32_t k = count[bins[i]];
            for (int a = 0; a < 3; a++) {
                int v = channel(bins[i], a);
                sum[a] += (uint64_t)((v << 3) | (v >> 2)) * k;
            }
            total += k;
            index[bins[i]] = (uint8_t)b;
        }
        if (total) palette[b] = gfx::rgba((int)((sum[0] + total / 2) / total), (int)((sum[1] + total / 2) / total), (int)((sum[2] + total / 2) / total));
    }
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++)
            if (!covered(x, y)) out[(size_t)y * w_ + x] = index[bin_of(px_[(size_t)y * w_ + x])];
    std::free(count);
    std::free(index);
    return out;
}

}
