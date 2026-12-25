#pragma once
#include <cstddef>
#include <cstdint>

#include "../platform/gfx.h"

struct Image;

namespace border {

struct Rgb {
    int r, g, b;
};

struct Sprite {
    uint32_t* px = nullptr;
    int w = 0, h = 0;
    float ow = 0, oh = 0;

    Sprite() = default;
    Sprite(Sprite&& o) noexcept;
    Sprite& operator=(Sprite&& o) noexcept;
    Sprite(const Sprite&) = delete;
    Sprite& operator=(const Sprite&) = delete;
    ~Sprite();
    bool create(int width, int height);
    bool empty() const { return !px; }
};

Image* artwork(const char* folder, const char* name);
Sprite load_sprite(const char* folder, const char* name, int x = 0, int y = 0, int w = 0, int h = 0);
Sprite trimmed(Sprite s);
void ink(Sprite& s, Rgb color);
void sticker(Sprite& s, Rgb fill, Rgb line);
void shade(Sprite& s, Rgb toward, float amount);

class Painter {
public:
    Painter(const gfx::BorderRect& canvas, const gfx::BorderRect& window, float offset_x, float offset_y, float scale_x, float scale_y);
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    bool valid() const { return px_ != nullptr; }
    float left() const { return left_; }
    float right() const { return right_; }
    float top() const { return top_; }
    float bottom() const { return bottom_; }

    void clear(Rgb c);
    void gradient(Rgb from, Rgb to);
    void rect(float x0, float y0, float x1, float y1, Rgb c, float alpha = 1);
    void disc(float cx, float cy, float rx, float ry, Rgb c, float alpha = 1);
    void line(float x0, float y0, float x1, float y1, float width, Rgb c, float alpha = 1);
    void draw(const Sprite& s, float cx, float cy, float w, float h, float angle = 0, bool crisp = false);
    void fit(const Sprite& s, float cx, float cy, float size, float angle = 0, bool crisp = false);
    void tile(const Sprite& s, float x, float y, float w, float h, Rgb multiply = {255, 255, 255});

    uint8_t* quantize(uint32_t* palette) const;
    int width() const { return w_; }
    int height() const { return h_; }

private:
    uint16_t* px_ = nullptr;
    int w_ = 0, h_ = 0;
    gfx::BorderRect hole_{};
    float kx_ = 1, ky_ = 1, ox_ = 0, oy_ = 0;
    float left_ = 0, right_ = 0, top_ = 0, bottom_ = 0;

    float gx(int x) const { return ((float)x + 0.5f - ox_) / kx_; }
    float gy(int y) const { return ((float)y + 0.5f - oy_) / ky_; }
    bool covered(int x, int y) const { return x >= hole_.x0 && x < hole_.x1 && y >= hole_.y0 && y < hole_.y1; }
    bool bounds(float x0, float y0, float x1, float y1, int& ax, int& ay, int& bx, int& by) const;
    void blend(int x, int y, int r, int g, int b, int a);
};

}
