#pragma once

#include <cstddef>

#include "../layout.h"

namespace profile {

constexpr int SCREEN_W = 640;
constexpr int SCREEN_H = 480;
constexpr int HALF_W = 322;
constexpr int HALF_H = 242;
constexpr float SCALE_X = 1.0f;
constexpr float SCALE_Y = 1.0f;
constexpr float OFFSET_X = 0.0f;
constexpr float OFFSET_Y = 0.0f;
constexpr bool WIDE_565 = false;
constexpr int MOVIE_MAX = 1024;
constexpr TexLayout TEX_LAYOUT = TexLayout::GxTiled;
constexpr bool NINTENDO_BUTTONS = true;
constexpr bool CONFIRM_SWAP = false;
constexpr const char* STICK_HEADER = "CONTROL STICK:";
constexpr const char* STICK_HELP = "Walk and move through menus with the Control Stick.";
constexpr bool BOTTOM_SCREEN = false;
constexpr bool CANVAS_HEAP = false;
constexpr bool GPU_TINT = true;
constexpr bool BACKGROUND_DECODE = true;
constexpr bool FIXED_REFRESH = false;
constexpr int INFLATE_PACE_MS = 0;
constexpr size_t HEAP_RESERVE = 5u << 20;
constexpr int AUDIO_RATE = 44100;
constexpr int AUDIO_AHEAD = 0;

}
