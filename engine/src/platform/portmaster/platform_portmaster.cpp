#include "../audio_out.h"
#include "../gfx.h"
#include "../platform.h"
#include "../common/testing.h"
#include "../../core/fs.h"
#include "portmaster.h"

#include <SDL.h>
#include <malloc.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace plat {

constexpr double TICK_US = 1000000.0 / 60.0;
constexpr int64_t SUSPEND_US = 500000;
constexpr int AXIS_HALF = 16384;

static Options g_opt;
static bool g_running = true;
static bool g_resumed = false;
static uint32_t g_buttons = 0;
static uint64_t g_frame = 0;
static uint64_t g_start = 0;
static double g_tick_at = -1;
static int64_t g_asleep = 0;
static std::vector<SDL_GameController*> g_pads;

static uint64_t clock_us(clockid_t id) {
    timespec ts;
    clock_gettime(id, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static int64_t asleep_us() { return (int64_t)(clock_us(CLOCK_BOOTTIME) - clock_us(CLOCK_MONOTONIC)); }

static bool scripted() { return g_opt.fast || g_opt.max_frames > 0 || !g_opt.input_script.empty() || !g_opt.shot_frames.empty(); }

bool init(int argc, char** argv) {
    g_start = clock_us(CLOCK_MONOTONIC);
    g_asleep = asleep_us();
    std::string base = "./";
    if (char* path = SDL_GetBasePath()) {
        base = path;
        SDL_free(path);
    }
    g_opt.data_root = base + "omori.pak";
    g_opt.save_root = base + "saves";
    g_opt.shot_prefix = base + "shot";
    std::vector<std::string> args = testing::read_args_file(base + "args.txt");
    args.insert(args.end(), argv + 1, argv + argc);
    testing::parse_args(g_opt, args);
    testing::setup(g_opt);
    make_dir(g_opt.save_root);
    log("data %s, saves %s", g_opt.data_root.c_str(), g_opt.save_root.c_str());
    fs::init_data(g_opt.data_root);
    if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_VIDEO) != 0) {
        log("video: %s", SDL_GetError());
        return false;
    }
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) log("controls: %s", SDL_GetError());
    gfx::init();
    if (!portmaster::video_ready()) {
        gfx::shutdown();
        SDL_Quit();
        return false;
    }
    SDL_ShowCursor(SDL_DISABLE);
    return true;
}

void shutdown() {
    audio_out::stop();
    gfx::shutdown();
    for (SDL_GameController* pad : g_pads) SDL_GameControllerClose(pad);
    g_pads.clear();
    SDL_Quit();
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(0);
}

bool running() { return g_running; }
void request_exit() { g_running = false; }

static void pad_added(int index) {
    if (!SDL_IsGameController(index)) {
        const char* name = SDL_JoystickNameForIndex(index);
        log("controls: no button mapping for %s", name ? name : "an unnamed pad");
        return;
    }
    SDL_GameController* pad = SDL_GameControllerOpen(index);
    if (!pad) return;
    if (std::find(g_pads.begin(), g_pads.end(), pad) != g_pads.end()) {
        SDL_GameControllerClose(pad);
        return;
    }
    g_pads.push_back(pad);
    const char* name = SDL_GameControllerName(pad);
    log("controls: %s", name ? name : "unnamed pad");
}

static void pad_removed(SDL_JoystickID id) {
    SDL_GameController* pad = SDL_GameControllerFromInstanceID(id);
    auto it = std::find(g_pads.begin(), g_pads.end(), pad);
    if (!pad || it == g_pads.end()) return;
    SDL_GameControllerClose(pad);
    g_pads.erase(it);
}

static uint32_t stick(int x, int y) {
    if (!stick_enabled()) return 0;
    if ((int64_t)x * x + (int64_t)y * y < (int64_t)AXIS_HALF * AXIS_HALF) return 0;
    uint32_t b = 0;
    if (std::abs(x) * 5 > std::abs(y) * 2) b |= x < 0 ? BTN_LEFT : BTN_RIGHT;
    if (std::abs(y) * 5 > std::abs(x) * 2) b |= y < 0 ? BTN_UP : BTN_DOWN;
    return b;
}

static uint32_t pad_buttons(SDL_GameController* pad) {
    static const struct {
        SDL_GameControllerButton from;
        uint32_t to;
    } MAP[] = {
        {SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP},          {SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT},      {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT},
        {SDL_CONTROLLER_BUTTON_A, BTN_OK},                {SDL_CONTROLLER_BUTTON_B, BTN_CANCEL},
        {SDL_CONTROLLER_BUTTON_X, BTN_MENU},              {SDL_CONTROLLER_BUTTON_Y, BTN_DASH},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, BTN_PAGEUP}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, BTN_PAGEDOWN},
        {SDL_CONTROLLER_BUTTON_START, BTN_START},         {SDL_CONTROLLER_BUTTON_BACK, BTN_SELECT},
    };
    uint32_t b = 0;
    for (const auto& m : MAP) {
        if (SDL_GameControllerGetButton(pad, m.from)) b |= m.to;
    }
    if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > AXIS_HALF) b |= BTN_PAGEUP;
    if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > AXIS_HALF) b |= BTN_PAGEDOWN;
    if (!(b & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)))
        b |= stick(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX), SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY));
    return b;
}

void poll() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) g_running = false;
        if (e.type == SDL_CONTROLLERDEVICEREMOVED) pad_removed(e.cdevice.which);
        if (e.type == SDL_JOYDEVICEADDED) pad_added(e.jdevice.which);
    }
    int64_t asleep = asleep_us();
    if (asleep - g_asleep > SUSPEND_US) g_resumed = true;
    g_asleep = asleep;
    uint32_t b = testing::buttons(g_frame);
    for (SDL_GameController* pad : g_pads) b |= pad_buttons(pad);
    g_buttons = b;
}

uint32_t buttons() { return g_buttons; }

bool touch(int&, int&) { return false; }

uint64_t frame_count() { return g_frame; }
uint64_t time_us() { return clock_us(CLOCK_MONOTONIC) - g_start; }
double time_seconds() { return (double)time_us() / 1000000.0; }

int pending_ticks() {
    if (scripted()) return 1;
    double now = (double)time_us();
    if (g_tick_at < 0) {
        g_tick_at = now;
        return 1;
    }
    double behind = (now - g_tick_at) / TICK_US;
    if (behind < 0.5) {
        std::this_thread::sleep_for(std::chrono::microseconds((int64_t)((0.5 - behind) * TICK_US)));
        behind = 0.5;
    }
    int ticks = std::max(1, (int)(behind + 0.1));
    if (ticks > 4) {
        g_tick_at = now - TICK_US;
        ticks = 1;
    }
    g_tick_at += ticks * TICK_US;
    return ticks;
}

size_t heap_used() {
    struct mallinfo mi = mallinfo();
    return (size_t)(unsigned)mi.uordblks + (size_t)(unsigned)mi.hblkhd;
}

size_t heap_limit() { return 0; }

void set_low_memory_handler(void (*)()) {}

size_t free_memory() { return (size_t)sysconf(_SC_AVPHYS_PAGES) * (size_t)sysconf(_SC_PAGESIZE); }

static void write_shot() {
    std::vector<uint32_t> px((size_t)gfx::SCREEN_W * gfx::SCREEN_H);
    if (!gfx::capture(px.data(), gfx::SCREEN_W)) return;
    testing::write_bmp(testing::shot_path(g_opt, g_frame, "bmp"), px.data(), gfx::SCREEN_W, gfx::SCREEN_H, gfx::SCREEN_W);
}

void frame_end() {
    gfx::end_frame();
    if (testing::shot_due(g_frame)) write_shot();
    gfx::present();
    g_frame++;
    if (g_opt.max_frames > 0 && g_frame >= (uint64_t)g_opt.max_frames) g_running = false;
    if (testing::exit_due(g_frame)) g_running = false;
}

void frame_show() {
    gfx::end_frame();
    gfx::present();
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

bool debug_warp(int& map, int& x, int& y, int& d) { return testing::warp_due(g_frame, map, x, y, d); }
bool debug_battle(int& troop) { return testing::battle_due(g_frame, troop); }
bool debug_eval(std::string& src) { return testing::eval_due(g_frame, src); }
bool debug_reset() { return testing::reset_due(g_frame); }

bool consume_resume() {
    bool resumed = g_resumed;
    g_resumed = false;
    return resumed;
}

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
    else std::memset(stream, 0, (size_t)len);
}

bool start(MixFn fn) {
    g_fn = fn;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        plat::log("audio: %s", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = BLOCK;
    want.callback = callback;
    g_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!g_dev) {
        plat::log("audio: %s", SDL_GetError());
        return false;
    }
    plat::log("audio: %s, %d Hz", SDL_GetCurrentAudioDriver(), have.freq);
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
