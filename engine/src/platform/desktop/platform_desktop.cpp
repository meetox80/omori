#include <malloc.h>
#include "../audio_out.h"
#include "../gfx.h"
#include "../platform.h"
#include "../common/testing.h"
#include "../../core/fs.h"

#include <SDL.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <fstream>
#include <mutex>
#include <thread>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace gfx {
const uint32_t* bottom_framebuffer();
}

namespace plat {

constexpr int BOTTOM_W = gfx::BOTTOM_W;
constexpr int VIEW_W = (int)(gfx::SCREEN_W * profile::SCALE_Y / profile::SCALE_X);
constexpr int VIEW_H = profile::BOTTOM_SCREEN ? gfx::SCREEN_H * 2 : gfx::SCREEN_H;
constexpr int BOTTOM_X = (VIEW_W - BOTTOM_W) / 2;
constexpr int BOTTOM_SPAN = (int)(profile::SCALE_X / gfx::BOTTOM_SCALE + 0.5f);
constexpr int BOTTOM_SRC_X = (gfx::SCREEN_W - BOTTOM_W * BOTTOM_SPAN) / 2;
constexpr int SHOT_BOTTOM_X = (gfx::SCREEN_W - BOTTOM_W) / 2;

static Options g_opt;
static bool g_running = true;
static uint32_t g_buttons = 0;
static uint64_t g_frame = 0;
static SDL_Window* g_window = nullptr;
static SDL_Renderer* g_renderer = nullptr;
static SDL_Texture* g_screen = nullptr;
static SDL_Texture* g_bottom = nullptr;
static bool g_touching = false;
static int g_touch_x = 0, g_touch_y = 0;
static SDL_GameController* g_pad = nullptr;
static uint64_t g_next_tick = 0;

bool init(int argc, char** argv) {
    g_opt.data_root = "data";
    g_opt.save_root = "saves";
    std::vector<std::string> args(argv + 1, argv + argc);
    testing::parse_args(g_opt, args);
    if (g_opt.shot_prefix.empty()) g_opt.shot_prefix = "shot";
    testing::setup(g_opt);
    fs::init_data(g_opt.data_root);
    Uint32 flags = SDL_INIT_TIMER;
    if (!g_opt.headless) flags |= SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO;
    if (g_opt.headless && std::getenv("OMORI_AUDIO")) flags |= SDL_INIT_AUDIO;
    if (SDL_Init(flags) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return false;
    }
    if (!g_opt.headless) {
        g_window = SDL_CreateWindow("omori", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, VIEW_W * g_opt.scale,
                                    VIEW_H * g_opt.scale, SDL_WINDOW_RESIZABLE);
        g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED | (g_opt.fast ? 0 : SDL_RENDERER_PRESENTVSYNC));
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
        SDL_RenderSetLogicalSize(g_renderer, VIEW_W, VIEW_H);
        g_screen = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, gfx::SCREEN_W, gfx::SCREEN_H);
        if (profile::BOTTOM_SCREEN)
            g_bottom = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, BOTTOM_W, gfx::SCREEN_H);
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (SDL_IsGameController(i)) {
                g_pad = SDL_GameControllerOpen(i);
                break;
            }
        }
    }
    make_dir(g_opt.save_root);
    gfx::init();
    g_next_tick = SDL_GetPerformanceCounter();
    return true;
}

void shutdown() {
    audio_out::stop();
    gfx::shutdown();
    if (g_pad) SDL_GameControllerClose(g_pad);
    if (g_screen) SDL_DestroyTexture(g_screen);
    if (g_bottom) SDL_DestroyTexture(g_bottom);
    if (g_renderer) SDL_DestroyRenderer(g_renderer);
    if (g_window) SDL_DestroyWindow(g_window);
    SDL_Quit();
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(0);
}

bool running() { return g_running; }
void request_exit() { g_running = false; }

static uint32_t stick(int x, int y) {
    if (!stick_enabled()) return 0;
    if (x * x + y * y < 16384 * 16384) return 0;
    uint32_t b = 0;
    if (std::abs(x) * 5 > std::abs(y) * 2) b |= x < 0 ? BTN_LEFT : BTN_RIGHT;
    if (std::abs(y) * 5 > std::abs(x) * 2) b |= y < 0 ? BTN_UP : BTN_DOWN;
    return b;
}

void poll() {
    uint32_t b = 0;
    if (!g_opt.headless) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) g_running = false;
            if (e.type == SDL_CONTROLLERDEVICEADDED && !g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
        }
        const Uint8* k = SDL_GetKeyboardState(nullptr);
        if (k[SDL_SCANCODE_UP]) b |= BTN_UP;
        if (k[SDL_SCANCODE_DOWN]) b |= BTN_DOWN;
        if (k[SDL_SCANCODE_LEFT]) b |= BTN_LEFT;
        if (k[SDL_SCANCODE_RIGHT]) b |= BTN_RIGHT;
        if (k[SDL_SCANCODE_Z] || k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_SPACE]) b |= BTN_OK;
        if (k[SDL_SCANCODE_X] || k[SDL_SCANCODE_ESCAPE] || k[SDL_SCANCODE_BACKSPACE]) b |= BTN_CANCEL;
        if (k[SDL_SCANCODE_A] || k[SDL_SCANCODE_TAB]) b |= BTN_MENU;
        if (k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT]) b |= BTN_DASH;
        if (k[SDL_SCANCODE_Q] || k[SDL_SCANCODE_PAGEUP]) b |= BTN_PAGEUP;
        if (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_PAGEDOWN]) b |= BTN_PAGEDOWN;
        if (k[SDL_SCANCODE_S]) b |= BTN_START;
        if (k[SDL_SCANCODE_D]) b |= BTN_SELECT;
        if (g_pad) {
            auto pb = [&](SDL_GameControllerButton btn) { return SDL_GameControllerGetButton(g_pad, btn) != 0; };
            if (pb(SDL_CONTROLLER_BUTTON_DPAD_UP)) b |= BTN_UP;
            if (pb(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) b |= BTN_DOWN;
            if (pb(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) b |= BTN_LEFT;
            if (pb(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) b |= BTN_RIGHT;
            if (!(b & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT))) b |= stick(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX), SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY));
            if (pb(SDL_CONTROLLER_BUTTON_A)) b |= BTN_OK;
            if (pb(SDL_CONTROLLER_BUTTON_B)) b |= BTN_CANCEL;
            if (pb(SDL_CONTROLLER_BUTTON_Y)) b |= BTN_MENU;
            if (pb(SDL_CONTROLLER_BUTTON_X)) b |= BTN_DASH;
            if (pb(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) b |= BTN_PAGEUP;
            if (pb(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) b |= BTN_PAGEDOWN;
            if (pb(SDL_CONTROLLER_BUTTON_START)) b |= BTN_START;
            if (pb(SDL_CONTROLLER_BUTTON_BACK)) b |= BTN_SELECT;
        }
    }
    b |= testing::buttons(g_frame);
    g_buttons = b;
    g_touching = false;
    if (profile::BOTTOM_SCREEN && g_renderer) {
        int wx = 0, wy = 0;
        if (SDL_GetMouseState(&wx, &wy) & SDL_BUTTON(SDL_BUTTON_LEFT)) {
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(g_renderer, wx, wy, &lx, &ly);
            int tx = (int)lx - BOTTOM_X, ty = (int)ly - gfx::SCREEN_H;
            if (tx >= 0 && tx < BOTTOM_W && ty >= 0 && ty < gfx::SCREEN_H) {
                g_touch_x = tx;
                g_touch_y = ty;
                g_touching = true;
            }
        }
    }
    if (testing::touch(g_frame, g_touch_x, g_touch_y)) g_touching = true;
}

uint32_t buttons() { return g_buttons; }

bool touch(int& x, int& y) {
    if (!g_touching) return false;
    x = g_touch_x;
    y = g_touch_y;
    return true;
}
uint64_t frame_count() { return g_frame; }

double time_seconds() { return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }

uint64_t time_us() { return SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency(); }

size_t heap_used() {
    struct mallinfo2 mi = mallinfo2();
    return mi.uordblks + mi.hblkhd;
}

size_t heap_limit() { return 0; }

void set_low_memory_handler(void (*)()) {}

static std::vector<uint32_t> bottom_view() {
    std::vector<uint32_t> out((size_t)BOTTOM_W * gfx::SCREEN_H);
    const uint32_t* src = gfx::bottom_framebuffer();
    for (int y = 0; y < gfx::SCREEN_H; y++) {
        const uint32_t* row = src + (size_t)y * gfx::SCREEN_W + BOTTOM_SRC_X;
        for (int x = 0; x < BOTTOM_W; x++) {
            uint32_t sum[4] = {0, 0, 0, 0};
            for (int k = 0; k < BOTTOM_SPAN; k++) {
                uint32_t p = row[x * BOTTOM_SPAN + k];
                for (int c = 0; c < 4; c++) sum[c] += (p >> (c * 8)) & 255;
            }
            uint32_t v = 0;
            for (int c = 0; c < 4; c++) v |= ((sum[c] + BOTTOM_SPAN / 2) / BOTTOM_SPAN) << (c * 8);
            out[(size_t)y * BOTTOM_W + x] = v;
        }
    }
    return out;
}

static void write_shot(uint64_t frame) {
    std::string path = testing::shot_path(g_opt, frame, "png");
    const char* name = path.c_str();
    std::vector<uint32_t> px((size_t)gfx::SCREEN_W * VIEW_H, 0xFF000000u);
    std::copy(gfx::framebuffer(), gfx::framebuffer() + gfx::SCREEN_W * gfx::SCREEN_H, px.begin());
    if (profile::BOTTOM_SCREEN) {
        std::vector<uint32_t> bottom = bottom_view();
        for (int y = 0; y < gfx::SCREEN_H; y++)
            std::copy(bottom.begin() + (size_t)y * BOTTOM_W, bottom.begin() + (size_t)(y + 1) * BOTTOM_W,
                      px.begin() + (size_t)(gfx::SCREEN_H + y) * gfx::SCREEN_W + SHOT_BOTTOM_X);
    }
    for (auto& p : px) p |= 0xFF000000u;
    stbi_write_png(name, gfx::SCREEN_W, VIEW_H, 4, px.data(), gfx::SCREEN_W * 4);
    std::printf("shot %s\n", name);
    std::fflush(stdout);
}

int pending_ticks() { return 1; }

static void show() {
    if (!g_renderer) return;
    SDL_UpdateTexture(g_screen, nullptr, gfx::framebuffer(), gfx::SCREEN_W * 4);
    SDL_RenderClear(g_renderer);
    SDL_Rect top{0, 0, VIEW_W, gfx::SCREEN_H};
    SDL_RenderCopy(g_renderer, g_screen, nullptr, &top);
    if (g_bottom) {
        std::vector<uint32_t> view = bottom_view();
        SDL_UpdateTexture(g_bottom, nullptr, view.data(), BOTTOM_W * 4);
        SDL_Rect bottom{BOTTOM_X, gfx::SCREEN_H, BOTTOM_W, gfx::SCREEN_H};
        SDL_RenderCopy(g_renderer, g_bottom, nullptr, &bottom);
    }
    SDL_RenderPresent(g_renderer);
}

void frame_end() {
    gfx::end_frame();
    if (testing::shot_due(g_frame)) write_shot(g_frame);
    show();
    if (!g_opt.fast) {
        uint64_t freq = SDL_GetPerformanceFrequency();
        g_next_tick += freq / 60;
        uint64_t now = SDL_GetPerformanceCounter();
        if (now < g_next_tick) {
            SDL_Delay((Uint32)((g_next_tick - now) * 1000 / freq));
        } else if (now - g_next_tick > freq / 4) {
            g_next_tick = now;
        }
    }
    g_frame++;
    if (g_opt.max_frames > 0 && g_frame >= (uint64_t)g_opt.max_frames) g_running = false;
    if (testing::exit_due(g_frame)) g_running = false;
}

void frame_show() {
    gfx::end_frame();
    show();
}

const Options& options() { return g_opt; }
const std::string& data_root() { return g_opt.data_root; }
const std::string& save_root() { return g_opt.save_root; }

bool make_dir(const std::string& path) { return mkdir(path.c_str(), 0755) == 0; }

void log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

size_t free_memory() { return 64u << 20; }

bool debug_warp(int& map, int& x, int& y, int& d) { return testing::warp_due(g_frame, map, x, y, d); }
bool debug_battle(int& troop) { return testing::battle_due(g_frame, troop); }
bool debug_eval(std::string& src) { return testing::eval_due(g_frame, src); }
bool debug_reset() { return testing::reset_due(g_frame); }

bool consume_resume() { return false; }

bool circle_confirms() { return false; }

struct Mutex {
    std::mutex m;
};

bool start_thread(ThreadFn fn) {
    std::thread(fn).detach();
    return true;
}

Mutex* mutex_create() { return new Mutex(); }
void mutex_lock(Mutex* m) { m->m.lock(); }
void mutex_unlock(Mutex* m) { m->m.unlock(); }
void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

}

namespace audio_out {

static SDL_AudioDeviceID g_dev = 0;
static MixFn g_fn = nullptr;

static void callback(void*, Uint8* stream, int len) {
    if (g_fn) g_fn((int16_t*)stream, len / 4);
    else std::memset(stream, 0, len);
}

bool start(MixFn fn) {
    g_fn = fn;
    if (plat::options().headless && !std::getenv("OMORI_AUDIO")) return true;
    SDL_AudioSpec want{}, have{};
    want.freq = RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = BLOCK;
    want.callback = callback;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!g_dev) return false;
    SDL_PauseAudioDevice(g_dev, 0);
    return true;
}

bool start_feeder(void (*fn)()) { return plat::start_thread(fn); }

void stop() {
    if (g_dev) SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
}

void lock() {
    if (g_dev) SDL_LockAudioDevice(g_dev);
}

void unlock() {
    if (g_dev) SDL_UnlockAudioDevice(g_dev);
}

}
