#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace wess::native {

struct Rgb {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

struct ThemePalette {
    std::string id;
    std::string name;
    Rgb bg;        // самый глубокий фон (background-base-lowest)
    Rgb surface;   // основной фон панелей/чата (background-base-lower / low)
    Rgb elevated;  // карточки, модалки, всплывающие меню (background-surface-high..highest)
    Rgb accent;    // главный акцент вместо Blurple (#5865f2)
    Rgb text;      // основной текст
    Rgb muted;     // вторичный текст и иконки
    Rgb border;    // оттенок полупрозрачных бордеров и ховеров

    // Параметры из Classic (применяются вместе с пресетом при клике)
    std::string default_fx = "none";       // none / matrix / sakura / snow / fireflies
    std::string default_bg_style = "glow"; // flat / glow / aurora / grid
    int default_tint = 10;                 // 0..16
    bool default_live_glow = false;
    bool default_cursor_light = false;
};

struct NativeConfig {
    bool enabled = true;
    std::string preset = "sakura";
    std::string fx = "none";         // "none", "matrix", "sakura", "snow", "fireflies"
    float fx_opacity = 0.55f;        // 0.15 .. 1.0
    std::string bg_style = "flat";   // "flat", "glow", "aurora", "grid"
    bool live_glow = false;          // плавающие световые пятна
    bool cursor_light = false;       // мягкий свет за курсором
    int tint = 10;                   // насыщенность оттенка тёмных фонов (0..16)

    // Обои и прозрачность панелей (как в Classic)
    bool wallpaper = false;          // включены ли обои под полупрозрачными панелями
    int panel_alpha = 38;            // непрозрачность панелей поверх обоев (5..100%)
    int wallpaper_dim = 18;          // затемнение обоев (0..90%)
    bool auto_accent = false;        // подбирать акцент по доминирующему цвету обоев
    std::string wallpaper_path = ""; // пусто = автопоиск ~/.config/lss-ds/wallpaper.{jpg,png}
    std::string font = "discord";    // discord / sans / mono / serif / custom

    // Режим отображения панели «by wess»:
    //   "settings" — пилюля скрыта на основном экране и появляется только внутри Настроек Discord
    //   "pill"     — всегда видна в правом верхнем углу (запасной режим, работает всегда)
    std::string ui_mode = "pill";

    // Скрытие лишних вкладок/панелей через GPUI Display::None (как в Classic)
    bool hide_nitro = false;
    bool hide_shop = false;
    bool hide_quests = false;
    bool hide_active_now = false;
    bool hide_friends = false;
    bool hide_message_requests = false;
    bool hide_gift_button = false;

    // Расписание день / ночь (как в Classic)
    bool schedule_enabled = false;
    int day_start = 7;               // 0..23
    int night_start = 21;            // 0..23
    std::string day_preset = "sakura";
    std::string night_preset = "matrix";
    std::string schedule_last = "";  // "", "day", "night"

    ThemePalette palette;
    bool has_custom_palette = false;
    // Точечные переопределения любых из 752 токенов Mana ("background-base-low" -> "#1a0e18ff")
    std::unordered_map<std::string, std::string> token_overrides;
};

const std::vector<ThemePalette>& builtin_presets();
const ThemePalette* find_preset(const std::string& id);
void apply_preset_to_config(NativeConfig& cfg, const ThemePalette& preset, bool apply_fx = true);

std::string default_config_path();
std::string user_profile_path(int slot = 1);
std::string resolve_wallpaper_path(const NativeConfig& cfg);
NativeConfig load_config(const std::string& path);
bool save_config(const std::string& path, const NativeConfig& cfg);
bool save_default_config_if_missing(const std::string& path);

bool parse_hex_rgb(const std::string& hex, Rgb& out);
std::string format_hex_rgb(Rgb c);
bool parse_hex_rgba(const char* hex8, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a);
void format_hex_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a, char out8[8]);

}  // namespace wess::native
