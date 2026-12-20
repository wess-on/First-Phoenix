#include "theme_presets.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace wess::native {

namespace {

int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::string trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string escape_json(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\' || c == '"') out.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
    }
    return out;
}

bool find_json_value_start(const std::string& src, const std::string& key, size_t& out_pos) {
    const std::string pat = "\"" + key + "\"";
    size_t pos = src.find(pat);
    while (pos != std::string::npos) {
        size_t p = pos + pat.size();
        while (p < src.size() && std::isspace(static_cast<unsigned char>(src[p]))) ++p;
        if (p < src.size() && src[p] == ':') {
            ++p;
            while (p < src.size() && std::isspace(static_cast<unsigned char>(src[p]))) ++p;
            out_pos = p;
            return true;
        }
        pos = src.find(pat, pos + 1);
    }
    return false;
}

bool extract_json_string(const std::string& src, const std::string& key, std::string& out) {
    size_t p = 0;
    if (!find_json_value_start(src, key, p)) return false;
    if (p >= src.size() || src[p] != '"') return false;
    ++p;
    std::string val;
    while (p < src.size() && src[p] != '"') {
        if (src[p] == '\\' && p + 1 < src.size()) ++p;
        val.push_back(src[p++]);
    }
    out = val;
    return true;
}

bool extract_json_bool(const std::string& src, const std::string& key, bool& out) {
    size_t p = 0;
    if (!find_json_value_start(src, key, p)) return false;
    if (src.compare(p, 4, "true") == 0) { out = true; return true; }
    if (src.compare(p, 5, "false") == 0) { out = false; return true; }
    return false;
}

bool extract_json_number(const std::string& src, const std::string& key, double& out) {
    size_t p = 0;
    if (!find_json_value_start(src, key, p)) return false;
    char* end = nullptr;
    double v = std::strtod(src.c_str() + p, &end);
    if (end == src.c_str() + p) return false;
    out = v;
    return true;
}

void extract_tokens_map(const std::string& src, std::unordered_map<std::string, std::string>& out) {
    size_t pos = src.find("\"tokens\"");
    if (pos == std::string::npos) return;
    size_t brace = src.find('{', pos);
    if (brace == std::string::npos) return;
    size_t end = src.find('}', brace);
    if (end == std::string::npos) return;

    size_t p = brace + 1;
    while (p < end) {
        size_t k1 = src.find('"', p);
        if (k1 == std::string::npos || k1 >= end) break;
        size_t k2 = src.find('"', k1 + 1);
        if (k2 == std::string::npos || k2 >= end) break;
        size_t colon = src.find(':', k2 + 1);
        if (colon == std::string::npos || colon >= end) break;
        size_t v1 = src.find('"', colon + 1);
        if (v1 == std::string::npos || v1 >= end) break;
        size_t v2 = src.find('"', v1 + 1);
        if (v2 == std::string::npos || v2 >= end) break;

        std::string key = src.substr(k1 + 1, k2 - k1 - 1);
        std::string val = src.substr(v1 + 1, v2 - v1 - 1);
        if (!key.empty() && !val.empty()) {
            out[key] = val;
        }
        p = v2 + 1;
    }
}

}  // namespace

const std::vector<ThemePalette>& builtin_presets() {
    static const std::vector<ThemePalette> kPresets = {
        {
            "sakura", "Sakura",
            {0x13, 0x0b, 0x12}, {0x1c, 0x11, 0x1b}, {0x2b, 0x1b, 0x29},
            {0xf4, 0x72, 0xb6}, {0xfd, 0xf2, 0xf8}, {0xc4, 0x9b, 0xb3}, {0xf4, 0x72, 0xb6},
            "sakura", "aurora", 10, true, false,
        },
        {
            "matrix", "Matrix",
            {0x05, 0x0d, 0x09}, {0x09, 0x16, 0x10}, {0x0f, 0x24, 0x1a},
            {0x00, 0xe0, 0x8a}, {0xe6, 0xff, 0xf4}, {0x7e, 0xb8, 0x9f}, {0x00, 0xe0, 0x8a},
            "matrix", "grid", 11, false, true,
        },
        {
            "cyberpunk", "Cyberpunk",
            {0x0e, 0x0c, 0x16}, {0x16, 0x12, 0x22}, {0x24, 0x1c, 0x36},
            {0xfa, 0xcc, 0x15}, {0xfe, 0xf9, 0xc3}, {0xb5, 0xaa, 0x82}, {0xfa, 0xcc, 0x15},
            "none", "grid", 10, true, true,
        },
        {
            "ocean", "Ocean",
            {0x09, 0x11, 0x1c}, {0x0f, 0x1a, 0x2b}, {0x17, 0x28, 0x40},
            {0x22, 0xd3, 0xee}, {0xf0, 0xf9, 0xff}, {0x8d, 0xb4, 0xcf}, {0x22, 0xd3, 0xee},
            "fireflies", "aurora", 12, true, true,
        },
        {
            "winter", "Winter",
            {0x0e, 0x13, 0x1a}, {0x15, 0x1c, 0x26}, {0x20, 0x2a, 0x38},
            {0xe5, 0xe7, 0xeb}, {0xf8, 0xfa, 0xfc}, {0x9d, 0xad, 0xc4}, {0xcb, 0xd5, 0xe1},
            "snow", "glow", 6, false, false,
        },
        {
            "sunset", "Sunset",
            {0x16, 0x0d, 0x09}, {0x22, 0x14, 0x0e}, {0x33, 0x1e, 0x14},
            {0xfb, 0x92, 0x3c}, {0xff, 0xf7, 0xed}, {0xc9, 0x9d, 0x7e}, {0xfb, 0x92, 0x3c},
            "none", "aurora", 12, true, false,
        },
        {
            "crimson", "Crimson",
            {0x15, 0x09, 0x0c}, {0x20, 0x0f, 0x14}, {0x31, 0x17, 0x1e},
            {0xf4, 0x3f, 0x5e}, {0xff, 0xf1, 0xf2}, {0xc4, 0x8e, 0x97}, {0xf4, 0x3f, 0x5e},
            "fireflies", "glow", 11, true, false,
        },
        {
            "clean", "Чистый",
            {0x0c, 0x10, 0x0f}, {0x13, 0x18, 0x17}, {0x1d, 0x24, 0x22},
            {0x00, 0xe0, 0x8a}, {0xf1, 0xf5, 0xf4}, {0x90, 0xa3, 0x9c}, {0x00, 0xe0, 0x8a},
            "none", "flat", 4, false, false,
        },
    };
    return kPresets;
}

const ThemePalette* find_preset(const std::string& id) {
    const std::string key = to_lower(trim(id));
    for (const auto& p : builtin_presets()) {
        if (p.id == key) return &p;
    }
    return nullptr;
}

void apply_preset_to_config(NativeConfig& cfg, const ThemePalette& preset, bool apply_fx) {
    cfg.enabled = true;
    cfg.preset = preset.id;
    cfg.palette = preset;
    cfg.has_custom_palette = false;
    cfg.tint = preset.default_tint;
    if (apply_fx) {
        cfg.fx = preset.default_fx;
        cfg.bg_style = preset.default_bg_style;
        cfg.live_glow = preset.default_live_glow;
        cfg.cursor_light = preset.default_cursor_light;
    }
}

bool parse_hex_rgb(const std::string& hex, Rgb& out) {
    std::string s = trim(hex);
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() != 6 && s.size() != 8) return false;
    int v[6];
    for (int i = 0; i < 6; ++i) {
        v[i] = hex_val(s[i]);
        if (v[i] < 0) return false;
    }
    out.r = static_cast<uint8_t>((v[0] << 4) | v[1]);
    out.g = static_cast<uint8_t>((v[2] << 4) | v[3]);
    out.b = static_cast<uint8_t>((v[4] << 4) | v[5]);
    return true;
}

bool parse_hex_rgba(const char* hex8, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
    int v[8];
    for (int i = 0; i < 8; ++i) {
        v[i] = hex_val(hex8[i]);
        if (v[i] < 0) return false;
    }
    r = static_cast<uint8_t>((v[0] << 4) | v[1]);
    g = static_cast<uint8_t>((v[2] << 4) | v[3]);
    b = static_cast<uint8_t>((v[4] << 4) | v[5]);
    a = static_cast<uint8_t>((v[6] << 4) | v[7]);
    return true;
}

void format_hex_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a, char out8[8]) {
    static constexpr char kHex[] = "0123456789abcdef";
    out8[0] = kHex[(r >> 4) & 0xf];
    out8[1] = kHex[r & 0xf];
    out8[2] = kHex[(g >> 4) & 0xf];
    out8[3] = kHex[g & 0xf];
    out8[4] = kHex[(b >> 4) & 0xf];
    out8[5] = kHex[b & 0xf];
    out8[6] = kHex[(a >> 4) & 0xf];
    out8[7] = kHex[a & 0xf];
}

std::string format_hex_rgb(Rgb c) {
    char hex8[8];
    format_hex_rgba(c.r, c.g, c.b, 0xff, hex8);
    std::string out = "#";
    out.append(hex8, 6);
    return out;
}

std::string default_config_path() {
    if (const char* env = std::getenv("WESS_NATIVE_CONFIG"); env && env[0]) {
        return std::string(env);
    }
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) {
        return std::string(xdg) + "/lss-ds/phoenix-native.json";
    }
    const char* home = std::getenv("HOME");
    if (home && home[0]) {
        return std::string(home) + "/.config/lss-ds/phoenix-native.json";
    }
    return "/tmp/lss-ds-phoenix-native.json";
}

std::string user_profile_path(int slot) {
    const std::filesystem::path cfg(default_config_path());
    slot = std::clamp(slot, 1, 3);
    return (cfg.parent_path() / ("phoenix-profile-slot" + std::to_string(slot) + ".json")).string();
}

std::string resolve_wallpaper_path(const NativeConfig& cfg) {
    std::error_code ec;
    if (!cfg.wallpaper_path.empty() && std::filesystem::exists(cfg.wallpaper_path, ec)) {
        return cfg.wallpaper_path;
    }
    const std::filesystem::path dir = std::filesystem::path(default_config_path()).parent_path();
    for (const char* name : {"wallpaper.jpg", "wallpaper.jpeg", "wallpaper.png"}) {
        std::filesystem::path p = dir / name;
        if (std::filesystem::exists(p, ec)) return p.string();
    }
    if (const char* env = std::getenv("WESS_DEFAULT_WALLPAPER"); env && env[0]) {
        if (std::filesystem::exists(env, ec)) return std::string(env);
    }
    return "";
}

bool save_config(const std::string& path, const NativeConfig& cfg) {
    std::error_code ec;
    const std::filesystem::path target(path);
    std::filesystem::create_directories(target.parent_path(), ec);
    std::string tmpl = path + ".tmp.XXXXXX";
    int fd = mkostemp(tmpl.data(), O_CLOEXEC);
    if (fd < 0) return false;
    fchmod(fd, 0600);
    std::ostringstream f;
    f << "{\n"
      << "  \"enabled\": " << (cfg.enabled ? "true" : "false") << ",\n"
      << "  \"preset\": \"" << escape_json(cfg.preset) << "\",\n"
      << "  \"fx\": \"" << escape_json(cfg.fx) << "\",\n"
      << "  \"fxOpacity\": " << cfg.fx_opacity << ",\n"
      << "  \"bgStyle\": \"" << escape_json(cfg.bg_style) << "\",\n"
      << "  \"liveGlow\": " << (cfg.live_glow ? "true" : "false") << ",\n"
      << "  \"cursorLight\": " << (cfg.cursor_light ? "true" : "false") << ",\n"
      << "  \"tint\": " << cfg.tint << ",\n"
      << "  \"wallpaper\": " << (cfg.wallpaper ? "true" : "false") << ",\n"
      << "  \"panelAlpha\": " << cfg.panel_alpha << ",\n"
      << "  \"wallpaperDim\": " << cfg.wallpaper_dim << ",\n"
      << "  \"autoAccent\": " << (cfg.auto_accent ? "true" : "false") << ",\n"
      << "  \"wallpaperPath\": \"" << escape_json(cfg.wallpaper_path) << "\",\n"
      << "  \"font\": \"" << escape_json(cfg.font) << "\",\n"
      << "  \"uiMode\": \"" << escape_json(cfg.ui_mode) << "\",\n"
      << "  \"hideNitro\": " << (cfg.hide_nitro ? "true" : "false") << ",\n"
      << "  \"hideShop\": " << (cfg.hide_shop ? "true" : "false") << ",\n"
      << "  \"hideQuests\": " << (cfg.hide_quests ? "true" : "false") << ",\n"
      << "  \"hideActiveNow\": " << (cfg.hide_active_now ? "true" : "false") << ",\n"
      << "  \"hideFriends\": " << (cfg.hide_friends ? "true" : "false") << ",\n"
      << "  \"hideMessageRequests\": " << (cfg.hide_message_requests ? "true" : "false") << ",\n"
      << "  \"hideGiftButton\": " << (cfg.hide_gift_button ? "true" : "false") << ",\n"
      << "  \"schedule\": " << (cfg.schedule_enabled ? "true" : "false") << ",\n"
      << "  \"dayStart\": " << cfg.day_start << ",\n"
      << "  \"nightStart\": " << cfg.night_start << ",\n"
      << "  \"dayPreset\": \"" << escape_json(cfg.day_preset) << "\",\n"
      << "  \"nightPreset\": \"" << escape_json(cfg.night_preset) << "\",\n"
      << "  \"scheduleLast\": \"" << escape_json(cfg.schedule_last) << "\"";
    if (cfg.has_custom_palette) {
        f << ",\n  \"accent\": \"" << format_hex_rgb(cfg.palette.accent) << "\""
          << ",\n  \"border\": \"" << format_hex_rgb(cfg.palette.border) << "\"";
    }
    f << ",\n  \"tokens\": {";
    bool first = true;
    for (const auto& [k, v] : cfg.token_overrides) {
        if (!first) f << ",";
        first = false;
        f << "\n    \"" << escape_json(k) << "\": \"" << escape_json(v) << "\"";
    }
    if (!first) f << "\n  ";
    f << "}\n}\n";
    const std::string out = f.str();
    size_t off = 0;
    while (off < out.size()) {
        ssize_t n = write(fd, out.data() + off, out.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            close(fd);
            std::filesystem::remove(tmpl, ec);
            return false;
        }
        off += static_cast<size_t>(n);
    }
    const bool ok_close = (fsync(fd) == 0) && (close(fd) == 0);
    if (!ok_close) {
        std::filesystem::remove(tmpl, ec);
        return false;
    }
    std::filesystem::rename(tmpl, path, ec);
    if (ec) {
        std::filesystem::remove(tmpl, ec);
        return false;
    }
    return true;
}

bool save_default_config_if_missing(const std::string& path) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) return true;
    NativeConfig cfg;
    cfg.palette = builtin_presets().front();
    return save_config(path, cfg);
}

NativeConfig load_config(const std::string& path) {
    NativeConfig cfg;
    cfg.palette = builtin_presets().front();

    std::error_code ec;
    const auto fsz = std::filesystem::file_size(path, ec);
    std::ifstream f(!ec && fsz <= 256u * 1024u ? path : "");
    if (f) {
        std::ostringstream ss;
        ss << f.rdbuf();
        const std::string src = ss.str();

        extract_json_bool(src, "enabled", cfg.enabled);
        std::string s;
        if (extract_json_string(src, "preset", s)) cfg.preset = to_lower(trim(s));
        if (extract_json_string(src, "fx", s)) cfg.fx = to_lower(trim(s));
        if (extract_json_string(src, "bgStyle", s)) cfg.bg_style = to_lower(trim(s));
        extract_json_bool(src, "liveGlow", cfg.live_glow);
        extract_json_bool(src, "cursorLight", cfg.cursor_light);

        double num = 0.0;
        if (extract_json_number(src, "fxOpacity", num)) {
            cfg.fx_opacity = static_cast<float>(std::clamp(num, 0.15, 1.0));
        }
        if (extract_json_number(src, "tint", num)) {
            cfg.tint = static_cast<int>(std::clamp(num, 0.0, 16.0));
        }

        // Обои и шрифт
        extract_json_bool(src, "wallpaper", cfg.wallpaper);
        if (extract_json_number(src, "panelAlpha", num)) {
            cfg.panel_alpha = static_cast<int>(std::clamp(num, 5.0, 100.0));
        }
        if (extract_json_number(src, "wallpaperDim", num)) {
            cfg.wallpaper_dim = static_cast<int>(std::clamp(num, 0.0, 90.0));
        }
        extract_json_bool(src, "autoAccent", cfg.auto_accent);
        if (extract_json_string(src, "wallpaperPath", s)) cfg.wallpaper_path = trim(s);
        if (extract_json_string(src, "font", s) && !s.empty()) cfg.font = to_lower(trim(s));
        if (extract_json_string(src, "uiMode", s)) {
            s = to_lower(trim(s));
            if (s == "settings" || s == "pill") cfg.ui_mode = s;
        }
        extract_json_bool(src, "hideNitro", cfg.hide_nitro);
        extract_json_bool(src, "hideShop", cfg.hide_shop);
        extract_json_bool(src, "hideQuests", cfg.hide_quests);
        extract_json_bool(src, "hideActiveNow", cfg.hide_active_now);
        extract_json_bool(src, "hideFriends", cfg.hide_friends);
        extract_json_bool(src, "hideMessageRequests", cfg.hide_message_requests);
        extract_json_bool(src, "hideGiftButton", cfg.hide_gift_button);

        // Расписание
        extract_json_bool(src, "schedule", cfg.schedule_enabled);
        if (extract_json_number(src, "dayStart", num)) {
            cfg.day_start = static_cast<int>(std::clamp(num, 0.0, 23.0));
        }
        if (extract_json_number(src, "nightStart", num)) {
            cfg.night_start = static_cast<int>(std::clamp(num, 0.0, 23.0));
        }
        if (extract_json_string(src, "dayPreset", s) && find_preset(s)) cfg.day_preset = to_lower(trim(s));
        if (extract_json_string(src, "nightPreset", s) && find_preset(s)) cfg.night_preset = to_lower(trim(s));
        if (extract_json_string(src, "scheduleLast", s)) cfg.schedule_last = to_lower(trim(s));

        if (cfg.preset == "off" || cfg.preset == "default" || cfg.preset == "none") {
            cfg.enabled = false;
        } else if (const ThemePalette* p = find_preset(cfg.preset)) {
            cfg.palette = *p;
        }

        std::string hex;
        if (extract_json_string(src, "bg", hex) && parse_hex_rgb(hex, cfg.palette.bg)) cfg.has_custom_palette = true;
        if (extract_json_string(src, "surface", hex) && parse_hex_rgb(hex, cfg.palette.surface)) cfg.has_custom_palette = true;
        if (extract_json_string(src, "elevated", hex) && parse_hex_rgb(hex, cfg.palette.elevated)) cfg.has_custom_palette = true;
        if (extract_json_string(src, "accent", hex) && parse_hex_rgb(hex, cfg.palette.accent)) cfg.has_custom_palette = true;
        if (extract_json_string(src, "text", hex) && parse_hex_rgb(hex, cfg.palette.text)) cfg.has_custom_palette = true;
        if (extract_json_string(src, "muted", hex) && parse_hex_rgb(hex, cfg.palette.muted)) cfg.has_custom_palette = true;
        if (extract_json_string(src, "border", hex) && parse_hex_rgb(hex, cfg.palette.border)) cfg.has_custom_palette = true;

        extract_tokens_map(src, cfg.token_overrides);
    }

    if (cfg.fx != "matrix" && cfg.fx != "sakura" && cfg.fx != "snow" && cfg.fx != "fireflies") {
        cfg.fx = "none";
    }
    if (cfg.bg_style != "glow" && cfg.bg_style != "aurora" && cfg.bg_style != "grid") {
        cfg.bg_style = "flat";
    }

    if (const char* env_preset = std::getenv("WESS_PHOENIX_PRESET"); env_preset && env_preset[0]) {
        std::string p = to_lower(trim(env_preset));
        cfg.preset = p;
        if (p == "off" || p == "default" || p == "none") {
            cfg.enabled = false;
        } else if (const ThemePalette* found = find_preset(p)) {
            apply_preset_to_config(cfg, *found, false);
        }
    }

    return cfg;
}

}  // namespace wess::native
