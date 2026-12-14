#include "border_area.h"

#include <algorithm>
#include <cstring>

#include "../core/border.h"
#include "../rpg/config.h"
#include "../rpg/data.h"
#include "../rpg/game.h"
#include "../rpg/scene.h"
#include "../rpg/screen.h"
#include "../rpg/state.h"

namespace ui {

enum class Area { Chosen, White, Black, Red, Fear, Town, Day, Sunset, Night, Rain };

constexpr int SUNSET_SWITCH = 159;
constexpr int RED_HANDS_SWITCH = 1623;
constexpr int MAX_DEPTH = 24;

static bool g_preview = false;
static int g_map = -1;
static Area g_area = Area::Chosen;

static bool has(const char* name, const char* part) { return std::strstr(name, part) != nullptr; }

static Area classify(int map_id) {
    const Value& infos = data::map_infos();
    const char* chain[MAX_DEPTH];
    int depth = 0;
    for (int id = map_id; id > 0 && id < (int)infos.size() && depth < MAX_DEPTH; id = infos[(size_t)id]["parentId"].as_int())
        chain[depth++] = infos[(size_t)id]["name"].str();
    if (!depth) return Area::Chosen;
    auto any = [&](const char* part) {
        for (int i = 0; i < depth; i++)
            if (has(chain[i], part)) return true;
        return false;
    };
    if (any("WHITE SPACE") || any("WHITESPACE")) return Area::White;
    if (any("RED SPACE") || any("RED ROOM")) return Area::Red;
    if (any("HALLUCINATION") || any("FEAR OF")) return Area::Fear;
    if (has(chain[0], "RAINY")) return Area::Rain;
    if (any("BLACKSPACE")) return Area::Black;
    if (!any("FARAWAY") && !any("MINIGAMES")) return Area::Chosen;
    if (any("(NIGHT)")) return Area::Night;
    if (has(chain[0], "(SUNSET)")) return Area::Sunset;
    if (has(chain[0], "(DAY)")) return Area::Day;
    return Area::Town;
}

static border::Theme area_theme(border::Theme chosen) {
    using border::Theme;
    int map_id = rpg::game_map().map_id();
    if (map_id != g_map) {
        g_map = map_id;
        g_area = classify(map_id);
    }
    bool raining = rpg::game_screen().weather_type == "rain" || rpg::game_screen().weather_type == "storm";
    switch (g_area) {
        case Area::White: return Theme::WhiteSpace;
        case Area::Black: return Theme::BlackSpace;
        case Area::Red: return Theme::RedSpace;
        case Area::Fear: return Theme::Fear;
        case Area::Rain: return Theme::DayRain;
        case Area::Night: return raining ? Theme::NightRain : Theme::Night;
        case Area::Sunset: return raining ? Theme::DayRain : Theme::Sunset;
        case Area::Day: return raining ? Theme::DayRain : Theme::Day;
        case Area::Town:
            if (raining) return Theme::DayRain;
            return rpg::game_switches().value(SUNSET_SWITCH) ? Theme::Sunset : Theme::Day;
        default: return chosen;
    }
}

void preview_border() { g_preview = true; }

void update_border() {
    using border::Theme;
    int style = std::clamp(rpg::config().border_style, 0, border::CHOICES - 1);
    Theme chosen = (Theme)style;
    rpg::Scene* scene = rpg::scene_manager::scene();
    const char* name = scene ? scene->name() : "";
    if (std::strcmp(name, "Scene_OmoMenuOptions") != 0) g_preview = false;
    Theme theme = chosen;
    float brightness = 1;
    bool playing = rpg::game_objects_exist() && std::strcmp(name, "Scene_OmoriTitleScreen") != 0 && std::strcmp(name, "Scene_Boot") != 0 &&
                   std::strcmp(name, "Scene_SplashScreens") != 0;
    if (std::strcmp(name, "Scene_Gameover") == 0) {
        theme = Theme::Blackout;
    } else if (playing) {
        if (chosen == Theme::Omori && rpg::game_switches().value(RED_HANDS_SWITCH)) chosen = theme = Theme::RedHands;
        if (!g_preview) theme = area_theme(chosen);
        else theme = chosen;
        if (std::strcmp(name, "Scene_Map") == 0 || std::strcmp(name, "Scene_Battle") == 0)
            brightness = (float)(rpg::game_screen().brightness / 255.0);
    }
    border::set_theme(theme, brightness);
}

}
