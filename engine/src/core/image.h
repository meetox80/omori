#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../platform/gfx.h"

struct ImageChunk {
    int x, y, w, h;
    gfx::Texture* tex;
    uint32_t offset, csize, rsize;
    uint16_t stride, rows;
    uint16_t src_stride, src_rows, sx, sy;
    uint64_t retry;
};

struct Image {
    int ow = 0, oh = 0;
    int w = 0, h = 0;
    float fx = 1, fy = 1;
    size_t bytes = 0;
    std::vector<ImageChunk> chunks;
    std::string source;
    int fmt = 0;
    bool swizzled = false;
    bool lazy = false;
    bool packed = false;
    bool sheet = false;
    std::vector<uint32_t> palette;
    ~Image();
};

namespace images {

constexpr float SCALE_X = profile::SCALE_X;
constexpr float SCALE_Y = profile::SCALE_Y;
constexpr float OFFSET_X = profile::OFFSET_X;
constexpr float OFFSET_Y = profile::OFFSET_Y;

Image* load_data(const std::string& rel);
std::string resolve(const std::string& folder, const std::string& name, const char* ext);
std::string lower(const std::string& s);
bool exists(const std::string& folder, const std::string& name);
bool read_pixel(const Image* img, int px, int py, uint32_t* out);
void read_rect(const Image* img, int x0, int y0, int w, int h, uint32_t* out, size_t stride);
gfx::Texture* chunk_texture(const Image* img, size_t index);
Image* get(const std::string& folder, const std::string& name);
Image* get_path(const std::string& rel);
struct CacheHandle {
    void* entry = nullptr;
    uint64_t generation = 0;
};
Image* get_path_cached(const std::string& rel, CacheHandle& handle);
uint64_t generation();
void forget_recent();
void release_memory();
void* alloc_pixels(size_t bytes);
void preload(const std::string& folder, const std::string& name);
void warm_path(const std::string& rel);
void prefetch(const std::string& folder, const std::string& name);
void prefetch_path(const std::string& rel);
bool loading(const std::string& rel);
void set_budget(size_t bytes);
void set_compact(bool on);
void trim();
bool evict_lru();
bool waiting_for_memory(const std::string& rel);
void tick();
void clear();
size_t used_bytes();
void pin(const std::string& folder, const std::string& name, bool pinned);
void drop(const std::string& folder, const std::string& name);
bool logical_size(const std::string& folder, const std::string& name, int& w, int& h);
bool logical_size_path(const std::string& rel, int& w, int& h);

}

namespace render {

inline float sx(float x) { return x * images::SCALE_X + images::OFFSET_X; }
inline float sy(float y) { return y * images::SCALE_Y + images::OFFSET_Y; }
inline float span_x(const Image* img) { return std::fmax(1.0f, std::round(images::SCALE_X / img->fx)); }
inline float span_y(const Image* img) { return std::fmax(1.0f, std::round(images::SCALE_Y / img->fy)); }

void blit(const Image* img, float srcx, float srcy, float srcw, float srch, float dx, float dy, float scalex, float scaley, uint32_t color,
          gfx::Blend blend = gfx::Blend::Normal);
void blit_rotated(const Image* img, float srcx, float srcy, float srcw, float srch, float dx, float dy, float ox, float oy, float scalex,
                  float scaley, float angle, uint32_t color, gfx::Blend blend = gfx::Blend::Normal);
void blit_screen(const Image* img, float srcx, float srcy, float srcw, float srch, float x0, float y0, float x1, float y1, uint32_t color,
                 gfx::Blend blend, bool smooth);
void fill(float x, float y, float w, float h, uint32_t color, gfx::Blend blend = gfx::Blend::Normal);
void fill_screen(uint32_t color, gfx::Blend blend = gfx::Blend::Normal);
void tone(int r, int g, int b, int gray = 0);
uint32_t color(int alpha);
uint32_t color_rgba(int r, int g, int b, int a);

}
