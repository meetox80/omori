#pragma once

namespace border {

enum class Theme {
    Headspace,
    Omori,
    Aubrey,
    Kel,
    Hero,
    Mari,
    Basil,
    RedHands,
    WhiteSpace,
    BlackSpace,
    RedSpace,
    Fear,
    Day,
    Sunset,
    Night,
    DayRain,
    NightRain,
    Blackout,
};

constexpr int CHOICES = 7;

bool available();
void set_enabled(bool on);
void set_theme(Theme theme, float brightness = 1.0f);
void update();

}
