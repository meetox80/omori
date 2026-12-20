#include "../gfx.h"
#include "../common/border_tiles.h"

#include <SDL.h>
#include <SDL_opengles2_khrplatform.h>
#include <SDL_opengles2_gl2platform.h>
#include <SDL_opengles2_gl2.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../common/embedded_shaders.h"
#include "../platform.h"
#include "portmaster.h"

#define GL_CALLS(X)                                                                                                                                  \
    X(ActiveTexture) X(AttachShader) X(BindAttribLocation) X(BindBuffer) X(BindFramebuffer) X(BindRenderbuffer) X(BindTexture) X(BlendEquation)      \
    X(BlendFunc) X(BufferData) X(CheckFramebufferStatus) X(Clear) X(ClearColor) X(ColorMask) X(CompileShader) X(CreateProgram) X(CreateShader)       \
    X(DeleteFramebuffers) X(DeleteShader) X(DeleteTextures) X(Disable) X(DrawArrays) X(DrawElements) X(Enable) X(EnableVertexAttribArray)            \
    X(FramebufferRenderbuffer) X(FramebufferTexture2D) X(GenBuffers) X(GenFramebuffers) X(GenRenderbuffers) X(GenTextures) X(GetError)               \
    X(GetIntegerv) X(GetProgramInfoLog) X(GetProgramiv) X(GetShaderInfoLog) X(GetShaderiv) X(GetString) X(GetUniformLocation) X(LinkProgram)         \
    X(PixelStorei) X(ReadPixels) X(RenderbufferStorage) X(Scissor) X(ShaderSource) X(StencilFunc) X(StencilMask) X(StencilOp) X(TexImage2D)          \
    X(TexParameteri) X(Uniform1i) X(Uniform4f) X(UseProgram) X(VertexAttribPointer) X(Viewport)

namespace gfx {

constexpr int MAX_VTX = 4096;
constexpr int SURFACES = 6;
constexpr int LUTS = 128;
constexpr int WINDOW = -1;
constexpr GLenum EQUATION_MIN = 0x8007;
constexpr GLenum EQUATION_MAX = 0x8008;
constexpr GLenum UNPACK_ROW_LENGTH = 0x0CF2;
constexpr GLenum DEPTH24_STENCIL8 = 0x88F0;
constexpr int MASK_R = 1, MASK_G = 2, MASK_B = 4, MASK_RGBA = 15;

struct Calls {
#define X(name) decltype(&::gl##name) name;
    GL_CALLS(X)
#undef X
};

struct Texture {
    GLuint id = 0;
    int w = 0;
    int h = 0;
    size_t report = 0;
    const uint32_t* cpu = nullptr;
    int cpu_stride = 0;
    int surface = -1;
    int smooth = -1;
    int repeat = -1;
    std::vector<uint32_t> shadow;
};

struct Vtx {
    float x, y, u, v;
    uint32_t color;
};

enum Program { PROG_COLOR, PROG_TEXTURE, PROG_FLAT, PROG_LUT, PROG_GRAY, PROG_PRESENT, PROG_COUNT };
enum StencilState { ST_OFF, ST_WRITE, ST_TEST, ST_CLEAR, ST_UNKNOWN };

static const char* const PIXEL_NAMES[PROG_COUNT] = {"color_f", "texture_f", "flat_f", "lut_f", "gray_f", "present_f"};

struct Uniform {
    GLint at = -1;
    float v[4] = {0, 0, 0, 0};
};

struct Linked {
    GLuint id = 0;
    Uniform transform, param, size;
};

struct SurfaceInfo {
    int w = 0;
    int h = 0;
    GLuint fbo = 0;
    GLuint stencil = 0;
    Texture tex;
    uint32_t version = 0;
    uint32_t staging_version = 0;
    std::vector<uint32_t> staging;
};

struct Lut {
    GLuint id = 0;
    uint64_t hash = 0;
    uint64_t used = 0;
    uint32_t data[256];
};

static Calls gl;
static SDL_Window* g_window = nullptr;
static SDL_GLContext g_context = nullptr;
static bool g_ready = false;
static bool g_minmax = false;
static bool g_row_length = false;
static int g_max_tex = 2048;

static Linked g_programs[PROG_COUNT][2];
static Lut g_luts[LUTS];
static uint64_t g_lut_clock = 0;
static SurfaceInfo g_surface[SURFACES];
static Surface g_target = Surface::Screen;
static GLuint g_indices = 0;

static Vtx g_batch[MAX_VTX];
static int g_count = 0;
static bool g_quads = true;
static Texture* g_tex = nullptr;
static Blend g_blend = Blend::Normal;
static bool g_smooth = false;
static bool g_flat = false;
static int g_batches = 0;

static int g_bound = WINDOW;
static GLuint g_bound_tex[2] = {0, 0};
static int g_active_unit = 0;
static const Linked* g_applied_program = nullptr;
static int g_applied_stencil = ST_UNKNOWN;
static int g_applied_blend[3] = {-1, -1, -1};
static int g_applied_blending = -1;
static int g_applied_mask = -1;

static float g_param[4] = {0, 0, 0, 0};
static float g_size[4] = {0, 0, 0, 0};

static bool g_frame_open = false;
static bool g_frame_pending = false;
static uint32_t g_protect = 0;
static bool g_wrap = false;
static Stencil g_stencil = Stencil::Off;
static int g_sx0 = 0, g_sy0 = 0, g_sx1 = SCREEN_W, g_sy1 = SCREEN_H;
static std::vector<Texture*> g_garbage;

void* alloc(size_t bytes) {
    void* p = nullptr;
    return posix_memalign(&p, 64, bytes ? bytes : 64) == 0 ? p : nullptr;
}

void release(void* p) { std::free(p); }

size_t arena_free_bytes() { return 0; }

void* arena_try_alloc(size_t) { return nullptr; }

static void flush();

static void bind_texture(int unit, GLuint id) {
    if (g_bound_tex[unit] == id) return;
    if (g_active_unit != unit) {
        gl.ActiveTexture(GL_TEXTURE0 + (GLenum)unit);
        g_active_unit = unit;
    }
    gl.BindTexture(GL_TEXTURE_2D, id);
    g_bound_tex[unit] = id;
}

static void edit_texture(GLuint id) {
    if (g_active_unit != 0) {
        gl.ActiveTexture(GL_TEXTURE0);
        g_active_unit = 0;
    }
    bind_texture(0, id);
}

static void delete_texture(GLuint id) {
    if (!id) return;
    for (GLuint& bound : g_bound_tex) {
        if (bound == id) bound = 0;
    }
    gl.DeleteTextures(1, &id);
}

static void sampling(Texture* t, bool smooth, bool repeat) {
    if (t->smooth == (int)smooth && t->repeat == (int)repeat) return;
    edit_texture(t->id);
    if (t->smooth != (int)smooth) {
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
        t->smooth = smooth;
    }
    if (t->repeat != (int)repeat) {
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        t->repeat = repeat;
    }
}

static bool upload(Texture* t, const uint32_t* px, int stride) {
    edit_texture(t->id);
    std::vector<uint32_t> tight;
    bool skip = stride != t->w && g_row_length;
    if (stride != t->w && !skip) {
        tight.resize((size_t)t->w * t->h);
        for (int y = 0; y < t->h; y++) std::memcpy(&tight[(size_t)y * t->w], px + (size_t)y * stride, (size_t)t->w * 4);
        px = tight.data();
    }
    if (skip) gl.PixelStorei(UNPACK_ROW_LENGTH, stride);
    while (gl.GetError() != GL_NO_ERROR) {
    }
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->w, t->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    bool ok = gl.GetError() == GL_NO_ERROR;
    if (skip) gl.PixelStorei(UNPACK_ROW_LENGTH, 0);
    return ok;
}

static Texture* texture_new(int w, int h, const uint32_t* px, int stride) {
    if (!g_ready) return nullptr;
    Texture* t = new Texture();
    t->w = w;
    t->h = h;
    t->report = (size_t)w * h * 4;
    gl.GenTextures(1, &t->id);
    sampling(t, false, false);
    if (upload(t, px, stride)) return t;
    plat::log("gfx: no room for a %dx%d texture", w, h);
    delete_texture(t->id);
    delete t;
    return nullptr;
}

static void collect_garbage() {
    for (Texture* t : g_garbage) {
        if (g_tex == t) g_tex = nullptr;
        delete_texture(t->id);
        delete t;
    }
    g_garbage.clear();
}

static int bpp_of(Format f) {
    switch (f) {
        case Format::RGBA8888: return 4;
        case Format::T8: return 1;
        default: return 2;
    }
}

static uint32_t expand(Format f, const uint8_t* p, const uint32_t* pal) {
    switch (f) {
        case Format::RGBA8888: return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        case Format::T8: return pal ? pal[p[0]] : 0;
        case Format::RGBA4444: {
            int v = p[0] | (p[1] << 8);
            return rgba((v & 15) * 17, ((v >> 4) & 15) * 17, ((v >> 8) & 15) * 17, ((v >> 12) & 15) * 17);
        }
        case Format::RGB565: {
            int v = p[0] | (p[1] << 8);
            return rgba((v & 31) * 255 / 31, ((v >> 5) & 63) * 255 / 63, ((v >> 11) & 31) * 255 / 31, 255);
        }
        case Format::RGBA5551: {
            int v = p[0] | (p[1] << 8);
            return rgba((v & 31) * 255 / 31, ((v >> 5) & 31) * 255 / 31, ((v >> 10) & 31) * 255 / 31, (v >> 15) ? 255 : 0);
        }
    }
    return 0;
}

Texture* texture_create(int w, int h, int stride, int rows, Format fmt, bool swizzled, void* pixels, uint32_t* palette) {
    (void)swizzled;
    (void)rows;
    Texture* t = nullptr;
    if (fmt == Format::RGBA8888) {
        t = texture_new(w, h, (const uint32_t*)pixels, stride);
    } else {
        const uint8_t* src = (const uint8_t*)pixels;
        int bpp = bpp_of(fmt);
        std::vector<uint32_t> px((size_t)w * h);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) px[(size_t)y * w + x] = expand(fmt, src + ((size_t)y * stride + x) * bpp, palette);
        }
        t = texture_new(w, h, px.data(), w);
    }
    release(pixels);
    release(palette);
    return t;
}

Texture* texture_wrap(int w, int h, int stride, uint32_t* pixels) {
    Texture* t = texture_new(w, h, pixels, stride);
    if (!t) return nullptr;
    t->cpu = pixels;
    t->cpu_stride = stride;
    return t;
}

void texture_touch(Texture* t) {
    if (!t || !t->cpu || !g_ready) return;
    if (g_count && g_tex == t) flush();
    upload(t, t->cpu, t->cpu_stride);
}

static void bind_framebuffer(int i) {
    if (g_bound == i) return;
    gl.BindFramebuffer(GL_FRAMEBUFFER, i == WINDOW ? 0 : g_surface[i].fbo);
    g_bound = i;
}

static void read_framebuffer(int w, int h, std::vector<uint32_t>& out) {
    out.resize((size_t)w * h);
    gl.ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
}

static const uint32_t* read_surface(int i) {
    SurfaceInfo& si = g_surface[i];
    if (si.staging.empty() || si.staging_version != si.version) {
        int bound = g_bound;
        bind_framebuffer(i);
        read_framebuffer(si.w, si.h, si.staging);
        bind_framebuffer(bound);
        si.staging_version = si.version;
    }
    return si.staging.data();
}

static void read_shadow(Texture* t) {
    GLuint fbo = 0;
    int bound = g_bound;
    gl.GenFramebuffers(1, &fbo);
    gl.BindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->id, 0);
    read_framebuffer(t->w, t->h, t->shadow);
    gl.BindFramebuffer(GL_FRAMEBUFFER, bound == WINDOW ? 0 : g_surface[bound].fbo);
    gl.DeleteFramebuffers(1, &fbo);
}

bool texture_read(const Texture* t, int x, int y, uint32_t* out) {
    if (!t || x < 0 || y < 0 || x >= t->w || y >= t->h) return false;
    if (t->cpu) {
        *out = t->cpu[(size_t)y * t->cpu_stride + x];
        return true;
    }
    if (t->surface >= 0) {
        flush();
        *out = read_surface(t->surface)[(size_t)y * t->w + x];
        return true;
    }
    if (t->shadow.empty()) read_shadow(const_cast<Texture*>(t));
    *out = t->shadow[(size_t)y * t->w + x];
    return true;
}

void texture_read_rect(const Texture* t, int x, int y, int w, int h, uint32_t* out, size_t stride) {
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) texture_read(t, x + i, y + j, out + (size_t)j * stride + i);
    }
}

void texture_destroy(Texture* t) {
    if (t) g_garbage.push_back(t);
}

size_t texture_bytes(const Texture* t) { return t ? t->report : 0; }
int texture_width(const Texture* t) { return t ? t->w : 0; }
int texture_height(const Texture* t) { return t ? t->h : 0; }

static GLuint compile(GLenum type, const char* name, const char* prefix) {
    const EmbeddedShader* s = embedded_shader(name);
    if (!s) return 0;
    GLuint id = gl.CreateShader(type);
    const GLchar* parts[2] = {prefix, (const GLchar*)s->data};
    GLint sizes[2] = {(GLint)std::strlen(prefix), (GLint)s->size};
    gl.ShaderSource(id, 2, parts, sizes);
    gl.CompileShader(id);
    GLint ok = 0;
    gl.GetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (ok) return id;
    char text[512] = "";
    gl.GetShaderInfoLog(id, sizeof(text), nullptr, text);
    plat::log("gfx: shader %s: %s", name, text);
    gl.DeleteShader(id);
    return 0;
}

static bool link(Linked& p, GLuint vs, const char* name, bool alpha_test) {
    static const char HEAD[] = "#version 100\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n";
    static const char HEAD_TEST[] =
        "#version 100\n#define ALPHA_TEST\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n";
    GLuint fs = compile(GL_FRAGMENT_SHADER, name, alpha_test ? HEAD_TEST : HEAD);
    if (!fs) return false;
    p.id = gl.CreateProgram();
    gl.AttachShader(p.id, vs);
    gl.AttachShader(p.id, fs);
    gl.BindAttribLocation(p.id, 0, "aPosition");
    gl.BindAttribLocation(p.id, 1, "aTexcoord");
    gl.BindAttribLocation(p.id, 2, "aColor");
    gl.LinkProgram(p.id);
    gl.DeleteShader(fs);
    GLint ok = 0;
    gl.GetProgramiv(p.id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char text[512] = "";
        gl.GetProgramInfoLog(p.id, sizeof(text), nullptr, text);
        plat::log("gfx: program %s: %s", name, text);
        return false;
    }
    p.transform.at = gl.GetUniformLocation(p.id, "uTransform");
    p.param.at = gl.GetUniformLocation(p.id, "uParam");
    p.size.at = gl.GetUniformLocation(p.id, "uSize");
    gl.UseProgram(p.id);
    GLint texture = gl.GetUniformLocation(p.id, "uTexture"), lut = gl.GetUniformLocation(p.id, "uLut");
    if (texture >= 0) gl.Uniform1i(texture, 0);
    if (lut >= 0) gl.Uniform1i(lut, 1);
    return true;
}

static bool setup_programs() {
    GLuint vs = compile(GL_VERTEX_SHADER, "sprite_v", "#version 100\nprecision highp float;\n");
    if (!vs) return false;
    for (int p = 0; p < PROG_COUNT; p++) {
        for (int t = 0; t < 2; t++) {
            if (!link(g_programs[p][t], vs, PIXEL_NAMES[p], t != 0)) return false;
        }
    }
    gl.DeleteShader(vs);
    return true;
}

static bool setup_surface(Surface s, int w, int h) {
    SurfaceInfo& si = g_surface[(int)s];
    si.w = w;
    si.h = h;
    Texture& t = si.tex;
    t.w = w;
    t.h = h;
    t.surface = (int)s;
    t.report = (size_t)w * h * 4;
    gl.GenTextures(1, &t.id);
    sampling(&t, false, false);
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl.GenFramebuffers(1, &si.fbo);
    bind_framebuffer((int)s);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.id, 0);
    gl.GenRenderbuffers(1, &si.stencil);
    gl.BindRenderbuffer(GL_RENDERBUFFER, si.stencil);
    gl.RenderbufferStorage(GL_RENDERBUFFER, DEPTH24_STENCIL8, w, h);
    gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, si.stencil);
    gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, si.stencil);
    if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
        gl.RenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, w, h);
        GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            plat::log("gfx: %dx%d framebuffer incomplete (0x%x)", w, h, (unsigned)status);
            return false;
        }
    }
    gl.Clear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    si.version = 1;
    return true;
}

static bool open_window(int major) {
    const plat::Options& opt = plat::options();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    Uint32 flags = SDL_WINDOW_OPENGL | (opt.headless ? SDL_WINDOW_HIDDEN : SDL_WINDOW_FULLSCREEN_DESKTOP);
    g_window = SDL_CreateWindow("OMORI", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_W, SCREEN_H, flags);
    if (g_window) g_context = SDL_GL_CreateContext(g_window);
    if (g_context) return true;
    plat::log("gfx: no OpenGL ES %d window: %s", major, SDL_GetError());
    if (g_window) SDL_DestroyWindow(g_window);
    g_window = nullptr;
    return false;
}

static bool load_calls() {
#define X(name)                                                                  \
    gl.name = (decltype(gl.name))SDL_GL_GetProcAddress("gl" #name);              \
    if (!gl.name) {                                                              \
        plat::log("gfx: gl" #name " is missing from the OpenGL ES driver");      \
        return false;                                                            \
    }
    GL_CALLS(X)
#undef X
    return true;
}

void init() {
    if (!open_window(3) && !open_window(2)) return;
    if (!load_calls()) return;
    const char* version = (const char*)gl.GetString(GL_VERSION);
    const char* renderer = (const char*)gl.GetString(GL_RENDERER);
    const char* extensions = (const char*)gl.GetString(GL_EXTENSIONS);
    if (!version) version = "";
    if (!extensions) extensions = "";
    int major = 2;
    std::sscanf(version, "OpenGL ES %d", &major);
    g_minmax = major >= 3 || std::strstr(extensions, "GL_EXT_blend_minmax");
    g_row_length = major >= 3 || std::strstr(extensions, "GL_EXT_unpack_subimage");
    gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &g_max_tex);
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    plat::log("gfx: %s, %s, screen %dx%d, textures up to %d", renderer ? renderer : "unknown GPU", version, dw, dh, g_max_tex);
    if (!g_minmax) plat::log("gfx: this GPU can't blend with min and max, so a few effects are drawn with normal blending");
    if (SDL_GL_SetSwapInterval(plat::options().fast || plat::options().headless ? 0 : 1) != 0) plat::log("gfx: swap interval: %s", SDL_GetError());

    gl.Disable(GL_DEPTH_TEST);
    gl.Disable(GL_CULL_FACE);
    gl.Disable(GL_DITHER);
    gl.Disable(GL_SCISSOR_TEST);
    gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    if (!setup_programs()) return;
    bool ok = setup_surface(Surface::Screen, SCREEN_W, SCREEN_H) && setup_surface(Surface::Grab, SCREEN_W, SCREEN_H) &&
              setup_surface(Surface::Half0, HALF_W, HALF_H) && setup_surface(Surface::Half1, HALF_W, HALF_H) &&
              setup_surface(Surface::Half2, HALF_W, HALF_H) && setup_surface(Surface::Wide, SCREEN_W, SCREEN_H);
    if (!ok) return;

    std::vector<uint16_t> indices;
    indices.reserve(MAX_VTX / 4 * 6);
    for (int q = 0; q < MAX_VTX / 4; q++) {
        for (int k : {0, 1, 2, 0, 2, 3}) indices.push_back((uint16_t)(q * 4 + k));
    }
    gl.GenBuffers(1, &g_indices);
    gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_indices);
    gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(indices.size() * 2), indices.data(), GL_STATIC_DRAW);
    for (GLuint i = 0; i < 3; i++) gl.EnableVertexAttribArray(i);
    gl.Enable(GL_SCISSOR_TEST);
    g_ready = true;
}

static void set_uniform(Uniform& u, const float v[4]) {
    if (u.at < 0 || !std::memcmp(u.v, v, sizeof(u.v))) return;
    std::memcpy(u.v, v, sizeof(u.v));
    gl.Uniform4f(u.at, v[0], v[1], v[2], v[3]);
}

static void apply_blend(Blend b, bool flat) {
    bool blending = flat || b != Blend::Copy;
    if ((int)blending != g_applied_blending) {
        g_applied_blending = blending;
        if (blending) gl.Enable(GL_BLEND);
        else gl.Disable(GL_BLEND);
    }
    if (!blending) return;
    GLenum op = GL_FUNC_ADD, src = GL_ONE, dst = GL_ONE;
    if (flat) {
        src = GL_SRC_ALPHA;
        if (b == Blend::Subtract) op = GL_FUNC_REVERSE_SUBTRACT;
        else if (b != Blend::Add) dst = GL_ONE_MINUS_SRC_ALPHA;
    } else {
        switch (b) {
            case Blend::Normal: dst = GL_ONE_MINUS_SRC_ALPHA; break;
            case Blend::Multiply:
                src = GL_DST_COLOR;
                dst = GL_ONE_MINUS_SRC_ALPHA;
                break;
            case Blend::Screen: dst = GL_ONE_MINUS_SRC_COLOR; break;
            case Blend::Subtract: op = GL_FUNC_REVERSE_SUBTRACT; break;
            case Blend::MulSrc:
                src = GL_ZERO;
                dst = GL_SRC_COLOR;
                break;
            case Blend::MulAdd: src = GL_DST_COLOR; break;
            case Blend::MulSub:
                op = GL_FUNC_REVERSE_SUBTRACT;
                src = GL_DST_COLOR;
                break;
            case Blend::Max:
            case Blend::Min:
                if (g_minmax) op = b == Blend::Max ? EQUATION_MAX : EQUATION_MIN;
                else dst = GL_ONE_MINUS_SRC_ALPHA;
                break;
            default: break;
        }
    }
    if (g_applied_blend[0] != (int)op) {
        gl.BlendEquation(op);
        g_applied_blend[0] = (int)op;
    }
    if (g_applied_blend[1] != (int)src || g_applied_blend[2] != (int)dst) {
        gl.BlendFunc(src, dst);
        g_applied_blend[1] = (int)src;
        g_applied_blend[2] = (int)dst;
    }
}

static void apply_stencil(int mode) {
    if (mode == g_applied_stencil) return;
    if (mode == ST_OFF) {
        gl.Disable(GL_STENCIL_TEST);
    } else {
        if (g_applied_stencil == ST_OFF || g_applied_stencil == ST_UNKNOWN) gl.Enable(GL_STENCIL_TEST);
        gl.StencilMask(mode == ST_TEST ? 0x00 : 0xFF);
        gl.StencilFunc(mode == ST_TEST ? GL_EQUAL : GL_ALWAYS, mode == ST_CLEAR ? 0 : 0xFF, 0xFF);
        gl.StencilOp(GL_KEEP, GL_KEEP, mode == ST_TEST ? GL_KEEP : GL_REPLACE);
    }
    g_applied_stencil = mode;
}

static void apply_mask(int mask) {
    if (mask == g_applied_mask) return;
    g_applied_mask = mask;
    gl.ColorMask((mask & MASK_R) != 0, (mask & MASK_G) != 0, (mask & MASK_B) != 0, (mask & 8) != 0);
}

static void emit(Program prog, bool alpha_test, Texture* tex, bool smooth, bool repeat, GLuint lut, Blend blend, int mask, int stencil, const Vtx* v, int n,
                 bool quads, int w, int h) {
    if (n <= 0) return;
    Linked& p = g_programs[prog][alpha_test ? 1 : 0];
    if (tex) {
        sampling(tex, smooth, repeat);
        bind_texture(0, tex->id);
    }
    if (lut) bind_texture(1, lut);
    if (g_applied_program != &p) {
        gl.UseProgram(p.id);
        g_applied_program = &p;
    }
    bool window = g_bound == WINDOW;
    const float transform[4] = {2.0f / w, (window ? -2.0f : 2.0f) / h, -1.0f, window ? 1.0f : -1.0f};
    set_uniform(p.transform, transform);
    set_uniform(p.param, g_param);
    set_uniform(p.size, g_size);
    apply_blend(blend, prog == PROG_FLAT);
    apply_stencil(stencil);
    apply_mask(mask);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), &v->x);
    gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), &v->u);
    gl.VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), &v->color);
    if (quads) gl.DrawElements(GL_TRIANGLES, n / 4 * 6, GL_UNSIGNED_SHORT, nullptr);
    else gl.DrawArrays(GL_TRIANGLES, 0, n);
    g_batches++;
}

static inline Vtx vtx(float x, float y, float u, float v, uint32_t c) { return {x, y, u, v, c}; }

static void full_quad(Vtx q[4], float w, float h, uint32_t color) {
    q[0] = vtx(0, 0, 0, 0, color);
    q[1] = vtx(w, 0, 1, 0, color);
    q[2] = vtx(w, h, 1, 1, color);
    q[3] = vtx(0, h, 0, 1, color);
}

static int stencil_state() {
    switch (g_stencil) {
        case Stencil::Write: return ST_WRITE;
        case Stencil::Test: return ST_TEST;
        default: return ST_OFF;
    }
}

static int write_mask() {
    int m = 0;
    if (!(g_protect & 0x0000FFu)) m |= MASK_R;
    if (!(g_protect & 0x00FF00u)) m |= MASK_G;
    if (!(g_protect & 0xFF0000u)) m |= MASK_B;
    return m;
}

static void scissor_now() {
    if (g_sx1 > g_sx0 && g_sy1 > g_sy0) gl.Scissor(g_sx0, g_sy0, g_sx1 - g_sx0, g_sy1 - g_sy0);
}

static void bind_surface(int i) {
    bind_framebuffer(i);
    gl.Viewport(0, 0, g_surface[i].w, g_surface[i].h);
}

static void draw_now(Program prog, Texture* tex, GLuint lut, Blend blend, bool smooth, bool repeat, int mask, int stencil, const Vtx* v, int n, bool quads) {
    if (n <= 0) return;
    SurfaceInfo& si = g_surface[(int)g_target];
    emit(prog, stencil == ST_WRITE, tex, smooth, repeat, lut, blend, mask, stencil, v, n, quads, si.w, si.h);
    si.version++;
}

static bool scissor_empty() { return g_sx1 <= g_sx0 || g_sy1 <= g_sy0; }

static void flush() {
    if (!g_count) return;
    int n = g_count;
    g_count = 0;
    if (!g_frame_open || scissor_empty()) return;
    Program p = g_tex ? (g_flat ? PROG_FLAT : PROG_TEXTURE) : PROG_COLOR;
    draw_now(p, g_tex, 0, g_blend, g_smooth, g_wrap, write_mask(), stencil_state(), g_batch, n, g_quads);
}

static void prepare(Texture* tex, Blend blend, bool smooth, bool quads, int verts, bool flat) {
    if (g_count && (g_tex != tex || g_blend != blend || g_smooth != smooth || g_quads != quads || g_flat != flat || g_count + verts > MAX_VTX)) flush();
    g_tex = tex;
    g_blend = blend;
    g_smooth = smooth;
    g_quads = quads;
    g_flat = flat;
}

static std::vector<Texture*> g_border;
static BorderTiles g_border_tiles;
static std::vector<BorderRect> g_border_bars, g_border_frame;
static uint32_t g_border_line = 0;
static float g_border_scroll = 0;
static int g_border_dim = 0;

struct PresentRect {
    float x0, y0, w, h;
};

static PresentRect present_rect(int dw, int dh) {
    float w = (float)dw, h = (float)dh;
    if (w * 3 > h * 4) w = std::round(h * 4.0f / 3.0f);
    else h = std::round(w * 0.75f);
    return {std::floor((dw - w) * 0.5f), std::floor((dh - h) * 0.5f), w, h};
}

void border_canvas(float& x0, float& y0, float& x1, float& y1) {
    x0 = 0;
    y0 = 0;
    x1 = (float)SCREEN_W;
    y1 = (float)SCREEN_H;
    int dw = 0, dh = 0;
    if (g_window) SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    if (dw <= 0 || dh <= 0) return;
    PresentRect r = present_rect(dw, dh);
    float sx = r.w / SCREEN_W, sy = r.h / SCREEN_H;
    x0 = std::min(x0, -r.x0 / sx);
    y0 = std::min(y0, -r.y0 / sy);
    x1 = std::max(x1, (dw - r.x0) / sx);
    y1 = std::max(y1, (dh - r.y0) / sy);
}

static void clear_border() {
    for (Texture* t : g_border) texture_destroy(t);
    g_border.clear();
    g_border_bars.clear();
    g_border_frame.clear();
}

bool set_border(const BorderArt* art, const BorderRect* bars, int nbars, const BorderRect* frame, int nframe) {
    clear_border();
    if (!art) return true;
    g_border_tiles = border_tiles(*art, bars, nbars, std::min(g_max_tex, 4096), 1);
    for (int k = 0; k < g_border_tiles.chunks; k++) {
        uint32_t* px = border_chunk_rgba(*art, g_border_tiles, k);
        int w = border_chunk_width(g_border_tiles, k);
        Texture* t = px ? texture_new(w, g_border_tiles.rows, px, w) : nullptr;
        release(px);
        if (!t) {
            clear_border();
            return false;
        }
        g_border.push_back(t);
    }
    g_border_bars.assign(bars, bars + nbars);
    g_border_frame.assign(frame, frame + nframe);
    g_border_line = art->line;
    return true;
}

void set_border_scroll(float x) { g_border_scroll = x; }
void set_border_dim(int alpha) { g_border_dim = alpha; }

static void present_source(float w, float h) {
    g_size[0] = w;
    g_size[1] = h;
    g_size[2] = 1.0f / w;
    g_size[3] = 1.0f / h;
}

static void present_rects(const std::vector<BorderRect>& rects, const PresentRect& r, uint32_t color, Blend blend, int dw, int dh) {
    float sx = r.w / SCREEN_W, sy = r.h / SCREEN_H;
    for (const BorderRect& b : rects) {
        float x0 = r.x0 + b.x0 * sx, x1 = r.x0 + b.x1 * sx, y0 = r.y0 + b.y0 * sy, y1 = r.y0 + b.y1 * sy;
        Vtx q[4] = {vtx(x0, y0, 0, 0, color), vtx(x1, y0, 0, 0, color), vtx(x1, y1, 0, 0, color), vtx(x0, y1, 0, 0, color)};
        emit(PROG_COLOR, false, nullptr, false, false, 0, blend, MASK_RGBA, ST_OFF, q, 4, true, dw, dh);
    }
}

static void present_border(const PresentRect& r, int dw, int dh) {
    float sx = r.w / SCREEN_W, sy = r.h / SCREEN_H;
    BorderSpan spans[BORDER_SPANS];
    for (const BorderRect& b : g_border_bars) {
        float v0 = (float)(b.y0 - g_border_tiles.y0), v1 = v0 + (float)(b.y1 - b.y0), y0 = r.y0 + b.y0 * sy, y1 = r.y0 + b.y1 * sy;
        int n = border_spans(g_border_tiles, b, g_border_scroll, spans);
        for (int i = 0; i < n; i++) {
            const BorderSpan& p = spans[i];
            Texture* t = g_border[p.chunk];
            float tw = (float)t->w, th = (float)t->h;
            present_source(tw, th);
            float px0 = r.x0 + p.x0 * sx, px1 = r.x0 + p.x1 * sx;
            float u0 = p.u / tw, u1 = (p.u + p.x1 - p.x0) / tw, tv0 = v0 / th, tv1 = v1 / th;
            Vtx q[4] = {vtx(px0, y0, u0, tv0, 0xFFFFFFFFu), vtx(px1, y0, u1, tv0, 0xFFFFFFFFu), vtx(px1, y1, u1, tv1, 0xFFFFFFFFu), vtx(px0, y1, u0, tv1, 0xFFFFFFFFu)};
            emit(PROG_PRESENT, false, t, true, false, 0, Blend::Copy, MASK_RGBA, ST_OFF, q, 4, true, dw, dh);
        }
    }
    present_rects(g_border_frame, r, g_border_line, Blend::Copy, dw, dh);
    if (g_border_dim > 0) present_rects(g_border_bars, r, rgba(0, 0, 0, g_border_dim), Blend::Normal, dw, dh);
}

static void present_frame() {
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_window, &dw, &dh);
    if (dw <= 0 || dh <= 0) return;
    bind_framebuffer(WINDOW);
    gl.Viewport(0, 0, dw, dh);
    gl.Scissor(0, 0, dw, dh);
    apply_mask(MASK_RGBA);
    gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT);
    PresentRect r = present_rect(dw, dh);
    float scale = std::max(1.0f, r.h / SCREEN_H);
    g_param[0] = scale;
    g_param[1] = 0.5f - 0.5f / scale;
    if (!g_border.empty()) present_border(r, dw, dh);
    present_source((float)SCREEN_W, (float)SCREEN_H);
    Vtx q[4] = {vtx(r.x0, r.y0, 0, 0, 0xFFFFFFFFu), vtx(r.x0 + r.w, r.y0, 1, 0, 0xFFFFFFFFu), vtx(r.x0 + r.w, r.y0 + r.h, 1, 1, 0xFFFFFFFFu),
                vtx(r.x0, r.y0 + r.h, 0, 1, 0xFFFFFFFFu)};
    emit(PROG_PRESENT, false, &g_surface[(int)Surface::Screen].tex, true, false, 0, Blend::Copy, MASK_RGBA, ST_OFF, q, 4, true, dw, dh);
    SDL_GL_SwapWindow(g_window);
}

void present() {
    if (!g_frame_pending || !g_ready) return;
    present_frame();
    g_frame_pending = false;
}

void shutdown() {
    g_ready = false;
    if (g_context) SDL_GL_DeleteContext(g_context);
    if (g_window) SDL_DestroyWindow(g_window);
    g_context = nullptr;
    g_window = nullptr;
}

void begin_frame(uint32_t clear_color) {
    if (!g_ready) return;
    present();
    collect_garbage();
    g_count = 0;
    g_tex = nullptr;
    g_target = Surface::Screen;
    g_protect = 0;
    g_wrap = false;
    g_stencil = Stencil::Off;
    g_frame_open = true;
    g_sx0 = g_sy0 = 0;
    g_sx1 = SCREEN_W;
    g_sy1 = SCREEN_H;
    bind_surface((int)Surface::Screen);
    scissor_now();
    apply_mask(MASK_RGBA);
    gl.StencilMask(0xFF);
    g_applied_stencil = ST_UNKNOWN;
    gl.ClearColor((float)(clear_color & 255) / 255.0f, (float)((clear_color >> 8) & 255) / 255.0f, (float)((clear_color >> 16) & 255) / 255.0f, 1.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    g_surface[(int)Surface::Screen].version++;
}

void end_frame() {
    if (!g_frame_open) return;
    flush();
    if (g_target != Surface::Screen) set_target(Surface::Screen);
    if (g_stencil != Stencil::Off) set_stencil(Stencil::Off);
    if (g_protect) set_color_mask(0);
    g_frame_open = false;
    g_frame_pending = true;
}

int list_peak_bytes() { return 0; }

bool reclaim_memory() {
    if (g_frame_open || !g_ready) return false;
    collect_garbage();
    return true;
}

void set_evict_handler(bool (*)()) {}

double take_batch_count() {
    double n = g_batches;
    g_batches = 0;
    return n;
}

const uint32_t* framebuffer() { return nullptr; }

bool capture_row(int y, int x, int w, uint32_t* out) {
    if (!g_ready || y < 0 || y >= SCREEN_H || x < 0 || x + w > SCREEN_W) return false;
    flush();
    std::memcpy(out, read_surface((int)Surface::Screen) + (size_t)y * SCREEN_W + x, (size_t)w * 4);
    return true;
}

bool capture(uint32_t* out, int out_stride) {
    for (int y = 0; y < SCREEN_H; y++) {
        if (!capture_row(y, 0, SCREEN_W, out + (size_t)y * out_stride)) return false;
    }
    return true;
}

void set_scissor(int x, int y, int w, int h) {
    flush();
    const SurfaceInfo& si = g_surface[(int)g_target];
    g_sx0 = std::max(0, x);
    g_sy0 = std::max(0, y);
    g_sx1 = std::min(si.w, x + w);
    g_sy1 = std::min(si.h, y + h);
    if (g_ready && g_frame_open) scissor_now();
}

void reset_scissor() {
    const SurfaceInfo& si = g_surface[(int)g_target];
    set_scissor(0, 0, si.w, si.h);
}

static inline float nu(const Texture* t, float u) { return t ? u / (float)t->w : 0.0f; }
static inline float nv(const Texture* t, float v) { return t ? v / (float)t->h : 0.0f; }

static void push_rect(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t color) {
    Vtx* v = &g_batch[g_count];
    v[0] = vtx(x0, y0, u0, v0, color);
    v[1] = vtx(x1, y0, u1, v0, color);
    v[2] = vtx(x1, y1, u1, v1, color);
    v[3] = vtx(x0, y1, u0, v1, color);
    g_count += 4;
}

void sprite(Texture* tex, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, uint32_t color, Blend blend, bool smooth) {
    if (!tex) return;
    prepare(tex, blend, smooth, true, 4, false);
    push_rect(x0, y0, x1, y1, nu(tex, u0), nv(tex, v0), nu(tex, u1), nv(tex, v1), color);
}

static void quad_common(Texture* tex, const float uv[8], const float xy[8], uint32_t color, Blend blend, bool smooth, bool flat) {
    prepare(tex, blend, smooth, true, 4, flat);
    for (int k = 0; k < 4; k++) g_batch[g_count++] = vtx(xy[k * 2], xy[k * 2 + 1], nu(tex, uv[k * 2]), nv(tex, uv[k * 2 + 1]), color);
}

void draw_quad(Texture* tex, const float uv[8], const float xy[8], uint32_t color, Blend blend, bool smooth) {
    if (!tex) return;
    quad_common(tex, uv, xy, color, blend, smooth, false);
}

static uint32_t flat_color(uint32_t rgb, int alpha) { return (rgb & 0xFFFFFFu) | ((uint32_t)std::min(alpha, 255) << 24); }

void sprite_flat(Texture* tex, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, uint32_t rgb, int alpha, Blend blend,
                 bool smooth) {
    if (!tex || alpha <= 0) return;
    prepare(tex, blend, smooth, true, 4, true);
    push_rect(x0, y0, x1, y1, nu(tex, u0), nv(tex, v0), nu(tex, u1), nv(tex, v1), flat_color(rgb, alpha));
}

void quad_flat(Texture* tex, const float uv[8], const float xy[8], uint32_t rgb, int alpha, Blend blend, bool smooth) {
    if (!tex || alpha <= 0) return;
    quad_common(tex, uv, xy, flat_color(rgb, alpha), blend, smooth, true);
}

void fill(float x0, float y0, float x1, float y1, uint32_t color, Blend blend) {
    if (x1 < x0) std::swap(x0, x1);
    if (y1 < y0) std::swap(y0, y1);
    prepare(nullptr, blend, false, true, 4, false);
    push_rect(x0, y0, x1, y1, 0, 0, 0, 0, color);
}

static void copy_screen_to_grab() {
    SurfaceInfo& grab = g_surface[(int)Surface::Grab];
    bind_surface((int)Surface::Grab);
    gl.Scissor(0, 0, SCREEN_W, SCREEN_H);
    Vtx q[4];
    full_quad(q, (float)SCREEN_W, (float)SCREEN_H, 0xFFFFFFFFu);
    emit(PROG_TEXTURE, false, &g_surface[(int)Surface::Screen].tex, false, false, 0, Blend::Copy, MASK_RGBA, ST_OFF, q, 4, true, SCREEN_W, SCREEN_H);
    grab.version++;
    bind_surface((int)g_target);
    scissor_now();
}

void desaturate(float amount) {
    if (amount <= 0 || !g_frame_open || scissor_empty()) return;
    flush();
    copy_screen_to_grab();
    g_param[0] = (float)(int)(std::min(amount, 1.0f) * 255.0f + 0.5f) / 255.0f;
    Vtx q[4];
    full_quad(q, (float)SCREEN_W, (float)SCREEN_H, 0xFFFFFFFFu);
    draw_now(PROG_GRAY, &g_surface[(int)Surface::Grab].tex, 0, Blend::Copy, false, false, write_mask(), stencil_state(), q, 4, true);
}

Texture* grab_screen() {
    flush();
    if (g_frame_open) copy_screen_to_grab();
    return &g_surface[(int)Surface::Grab].tex;
}

void set_target(Surface s) {
    flush();
    g_target = s;
    g_sx0 = 0;
    g_sy0 = 0;
    g_sx1 = g_surface[(int)s].w;
    g_sy1 = g_surface[(int)s].h;
    if (!g_frame_open) return;
    bind_surface((int)s);
    scissor_now();
}

Surface current_target() { return g_target; }

Texture* surface_texture(Surface s) { return &g_surface[(int)s].tex; }
int surface_width(Surface s) { return g_surface[(int)s].w; }
int surface_height(Surface s) { return g_surface[(int)s].h; }

void set_color_mask(uint32_t protect_rgb) {
    flush();
    g_protect = protect_rgb & 0xFFFFFFu;
}

void set_wrap(bool repeat) {
    if (repeat == g_wrap) return;
    flush();
    g_wrap = repeat;
}

void set_stencil(Stencil mode) {
    flush();
    g_stencil = mode;
}

void stencil_clear(int x0, int y0, int x1, int y1) {
    if (x1 <= x0 || y1 <= y0 || !g_frame_open || scissor_empty()) return;
    flush();
    Vtx q[4] = {vtx((float)x0, (float)y0, 0, 0, 0xFFFFFFFFu), vtx((float)x1, (float)y0, 0, 0, 0xFFFFFFFFu), vtx((float)x1, (float)y1, 0, 0, 0xFFFFFFFFu),
                vtx((float)x0, (float)y1, 0, 0, 0xFFFFFFFFu)};
    draw_now(PROG_COLOR, nullptr, 0, Blend::Copy, false, false, 0, ST_CLEAR, q, 4, true);
}

void draw_triangles(Texture* tex, const Vertex* v, int count, Blend blend, bool smooth) {
    count -= count % 3;
    for (int i = 0; i < count; i += 3) {
        prepare(tex, blend, smooth, false, 3, false);
        for (int k = 0; k < 3; k++) g_batch[g_count++] = vtx(v[i + k].x, v[i + k].y, nu(tex, v[i + k].u), nv(tex, v[i + k].v), v[i + k].color);
    }
}

void draw_grid(Texture* tex, const Vertex* v, int cols, int rows, Blend blend, bool smooth) {
    if (cols <= 0 || rows <= 0) return;
    int stride = cols + 1;
    auto at = [&](int c, int r) {
        const Vertex& s = v[(size_t)r * stride + c];
        return vtx(s.x, s.y, nu(tex, s.u), nv(tex, s.v), s.color);
    };
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            prepare(tex, blend, smooth, true, 4, false);
            g_batch[g_count++] = at(c + 1, r);
            g_batch[g_count++] = at(c, r);
            g_batch[g_count++] = at(c, r + 1);
            g_batch[g_count++] = at(c + 1, r + 1);
        }
    }
}

static GLuint lut_texture(const uint32_t* lut) {
    uint64_t hash = 14695981039346656037ull;
    for (int i = 0; i < 256; i++) hash = (hash ^ lut[i]) * 1099511628211ull;
    Lut* slot = &g_luts[0];
    for (Lut& l : g_luts) {
        if (l.id && l.hash == hash && !std::memcmp(l.data, lut, sizeof(l.data))) {
            l.used = ++g_lut_clock;
            return l.id;
        }
        if (l.used < slot->used) slot = &l;
    }
    bool fresh = !slot->id;
    if (fresh) gl.GenTextures(1, &slot->id);
    edit_texture(slot->id);
    if (fresh) {
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, lut);
    std::memcpy(slot->data, lut, sizeof(slot->data));
    slot->hash = hash;
    slot->used = ++g_lut_clock;
    return slot->id;
}

void sprite_lut(Texture* tex, int channel, const uint32_t* lut, float u0, float v0, float u1, float v1, float x0, float y0, float x1, float y1, Blend blend) {
    if (!tex || !lut || !g_frame_open) return;
    flush();
    if (scissor_empty()) return;
    GLuint table = lut_texture(lut);
    for (int i = 0; i < 4; i++) g_param[i] = i == std::clamp(channel, 0, 3) ? 1.0f : 0.0f;
    Vtx q[4] = {vtx(x0, y0, nu(tex, u0), nv(tex, v0), 0xFFFFFFFFu), vtx(x1, y0, nu(tex, u1), nv(tex, v0), 0xFFFFFFFFu),
                vtx(x1, y1, nu(tex, u1), nv(tex, v1), 0xFFFFFFFFu), vtx(x0, y1, nu(tex, u0), nv(tex, v1), 0xFFFFFFFFu)};
    draw_now(PROG_LUT, tex, table, blend, false, g_wrap, write_mask(), stencil_state(), q, 4, true);
}

}

bool portmaster::video_ready() { return gfx::g_ready; }
