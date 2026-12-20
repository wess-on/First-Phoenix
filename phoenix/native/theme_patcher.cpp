#include "theme_patcher.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

namespace wess::native {

namespace {

struct Hsl {
    float h = 0.0f;  // 0..360
    float s = 0.0f;  // 0..1
    float l = 0.0f;  // 0..1
};

Hsl rgb_to_hsl(uint8_t r8, uint8_t g8, uint8_t b8) {
    const float r = r8 / 255.0f;
    const float g = g8 / 255.0f;
    const float b = b8 / 255.0f;
    const float mx = std::max({r, g, b});
    const float mn = std::min({r, g, b});
    const float d = mx - mn;

    Hsl out;
    out.l = 0.5f * (mx + mn);
    if (d < 1e-5f) {
        out.h = 0.0f;
        out.s = 0.0f;
        return out;
    }
    out.s = (out.l > 0.5f) ? d / (2.0f - mx - mn) : d / (mx + mn);
    if (mx == r) {
        out.h = 60.0f * std::fmod((g - b) / d + (g < b ? 6.0f : 0.0f), 6.0f);
    } else if (mx == g) {
        out.h = 60.0f * ((b - r) / d + 2.0f);
    } else {
        out.h = 60.0f * ((r - g) / d + 4.0f);
    }
    if (out.h < 0.0f) out.h += 360.0f;
    return out;
}

uint8_t clamp_u8(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 255.0f) return 255;
    return static_cast<uint8_t>(std::lround(v));
}

Rgb lerp_rgb(Rgb a, Rgb b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        clamp_u8(a.r + (b.r - a.r) * t),
        clamp_u8(a.g + (b.g - a.g) * t),
        clamp_u8(a.b + (b.b - a.b) * t),
    };
}

Rgb scale_rgb(Rgb c, float factor) {
    return {
        clamp_u8(c.r * factor),
        clamp_u8(c.g * factor),
        clamp_u8(c.b * factor),
    };
}

bool starts_with(const std::string& s, const char* prefix) {
    const size_t n = std::strlen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

bool contains(const std::string& s, const char* sub) {
    return s.find(sub) != std::string::npos;
}

// Семантические токены, которые нельзя перекрашивать (статусы, ошибки, подсветка кода, ANSI)
bool is_protected_semantic_token(const std::string& name) {
    if (starts_with(name, "ansi-")) return true;
    if (starts_with(name, "status-")) return true;
    if (starts_with(name, "text-code-")) return true;
    if (starts_with(name, "chart-")) return true;
    if (contains(name, "feedback-")) return true;
    if (contains(name, "danger") || contains(name, "critical") || contains(name, "positive") || contains(name, "warning")) {
        return true;
    }
    if (contains(name, "addition") || contains(name, "deletion")) return true;
    return false;
}

// Определяет, является ли исходный цвет фирменным Discord Blurple (#5865f2 и его оттенки)
bool is_blurple(const Hsl& hsl) {
    return hsl.s >= 0.42f && hsl.h >= 218.0f && hsl.h <= 252.0f && hsl.l >= 0.28f && hsl.l <= 0.82f;
}

// Токены базовых поверхностей, которые становятся полупрозрачными поверх обоев
bool is_base_panel_token(const std::string& name) {
    return name == "app-frame-background" ||
           name == "background-base-lowest" ||
           name == "background-base-lower" ||
           name == "background-base-low" ||
           name == "panel-bg" ||
           name == "tab-bar-background" ||
           name == "channel-background-default" ||
           name == "standalone-channel-content-background" ||
           name == "chat-background" ||
           name == "chat-background-default" ||
           name == "home-background" ||
           name == "chat-swipe-to-reply-background" ||
           name == "scrollbar-auto-scrollbar-color-track" ||
           name == "guild-profile-banner-background-default" ||
           name == "user-profile-gradient-background" ||
           name == "user-profile-note-background-focus";
}

// Поднятые панели/карточки/модалки (чуть плотнее базовых, +6%, чтобы текст оставался читаемым)
bool is_raised_panel_token(const std::string& name) {
    return name == "background-surface-high" ||
           name == "background-surface-higher" ||
           name == "background-surface-highest" ||
           name == "bg-surface-raised" ||
           name == "card-background-default" ||
           name == "card-primary-pressed-bg" ||
           name == "card-secondary-pressed-bg" ||
           name == "embed-background" ||
           name == "embed-background-alternate" ||
           name == "channeltextarea-background" ||
           name == "share-chat-input-background" ||
           name == "redesign-input-control-active-bg" ||
           name == "modal-background" ||
           name == "modal-footer-background" ||
           name == "background-accent" ||
           name == "background-secondary-alt" ||
           name == "chat-banner-bg" ||
           name == "chip-gray-dark-background" ||
           name == "polls-normal-image-background" ||
           name == "guild-notifications-bottom-sheet-pill-background" ||
           name == "voice-channel-user-limit-background" ||
           name == "user-profile-toolbar-background" ||
           name == "user-profile-overlay-background" ||
           name == "user-profile-activity-toolbar-background";
}

// Семантический пересчёт одного токена Mana Theme в нашу палитру с учётом насыщенности (tint 0..16)
void map_token_color(const TokenSlot& slot, const ThemePalette& pal, int tint,
                     bool wallpaper_on, int panel_alpha,
                     uint8_t& out_r, uint8_t& out_g, uint8_t& out_b, uint8_t& out_a) {
    out_r = slot.orig_r;
    out_g = slot.orig_g;
    out_b = slot.orig_b;
    out_a = slot.orig_a;

    // Не трогаем полностью прозрачные цвета
    if (slot.orig_a == 0) return;
    if (is_protected_semantic_token(slot.token_name)) return;

    const Hsl hsl = rgb_to_hsl(slot.orig_r, slot.orig_g, slot.orig_b);

    // 1. Фирменный Blurple -> наш акцент (работает во всех 4 темах, включая Light!)
    if (is_blurple(hsl)) {
        // #5865f2 имеет L ≈ 0.647. Сохраняем относительную яркость для hover/active/text-brand
        if (hsl.l < 0.56f) {
            float factor = std::clamp(hsl.l / 0.647f, 0.52f, 0.94f);
            Rgb c = scale_rgb(pal.accent, factor);
            out_r = c.r; out_g = c.g; out_b = c.b;
        } else if (hsl.l > 0.70f) {
            float t = std::clamp((hsl.l - 0.647f) / 0.30f, 0.0f, 0.45f);
            Rgb c = lerp_rgb(pal.accent, {255, 255, 255}, t);
            out_r = c.r; out_g = c.g; out_b = c.b;
        } else {
            out_r = pal.accent.r; out_g = pal.accent.g; out_b = pal.accent.b;
        }
        return;
    }

    // Для светлой темы перекрашиваем только бренд/акценты, чтобы не сломать читаемость Light-режима
    if (slot.theme_id == "light") return;

    // 2. Полупрозрачные нейтральные слои (бордеры, ховеры, плашки #97979fXX / #ffffffXX / #000000XX)
    if (slot.orig_a < 250) {
        if (hsl.s < 0.14f) {
            if (hsl.l >= 0.45f && hsl.l <= 0.75f) {
                // Классический #97979fXX — тонируем в сторону border/accent
                Rgb c = lerp_rgb({slot.orig_r, slot.orig_g, slot.orig_b}, pal.border, 0.45f);
                out_r = c.r; out_g = c.g; out_b = c.b;
            } else if (hsl.l < 0.25f) {
                // Тёмные подложки типа #0000001f / #0c0c0e80 -> наш глубокий фон
                out_r = pal.bg.r; out_g = pal.bg.g; out_b = pal.bg.b;
            }
        }
        return;
    }

    // 3. Непрозрачные нейтральные поверхности (L < 0.32, низкая насыщенность S < 0.15)
    // tint (0..16) регулирует силу окраски тёмных поверхностей относительно чистого тёмного фона
    if (hsl.s < 0.15f && hsl.l < 0.32f) {
        const float tint_k = std::clamp(tint / 12.0f, 0.0f, 1.35f);
        const Rgb neut_bg = {0x12, 0x12, 0x14};
        const Rgb neut_sf = {0x1a, 0x1a, 0x1e};
        const Rgb neut_el = {0x26, 0x26, 0x2c};
        auto tint_mix = [&](Rgb neutral, Rgb themed) -> Rgb {
            if (tint_k <= 1.0f) return lerp_rgb(neutral, themed, tint_k);
            // Выше 12 — слегка подмешиваем акцент в тёмные поверхности для более яркого стиля
            return lerp_rgb(themed, pal.accent, (tint_k - 1.0f) * 0.28f);
        };
        const Rgb t_bg = tint_mix(neut_bg, pal.bg);
        const Rgb t_sf = tint_mix(neut_sf, pal.surface);
        const Rgb t_el = tint_mix(neut_el, pal.elevated);

        Rgb c;
        if (hsl.l <= 0.08f) {
            float t = std::clamp(hsl.l / 0.08f, 0.0f, 1.0f);
            c = lerp_rgb(scale_rgb(t_bg, 0.72f), t_bg, t);
        } else if (hsl.l <= 0.135f) {
            float t = (hsl.l - 0.08f) / (0.135f - 0.08f);
            c = lerp_rgb(t_bg, t_sf, t);
        } else if (hsl.l <= 0.21f) {
            float t = (hsl.l - 0.135f) / (0.21f - 0.135f);
            c = lerp_rgb(t_sf, t_el, t);
        } else {
            float t = std::clamp((hsl.l - 0.21f) / 0.14f, 0.0f, 0.35f);
            c = lerp_rgb(t_el, pal.text, t * 0.25f);
        }
        out_r = c.r; out_g = c.g; out_b = c.b;
        if (wallpaper_on && panel_alpha < 100) {
            if (is_base_panel_token(slot.token_name)) {
                out_a = static_cast<uint8_t>(std::clamp(std::lround(panel_alpha * 255.0f / 100.0f), 12l, 255l));
            } else if (is_raised_panel_token(slot.token_name)) {
                int raised = std::min(100, panel_alpha + 6);
                out_a = static_cast<uint8_t>(std::clamp(std::lround(raised * 255.0f / 100.0f), 24l, 255l));
            }
        }
        return;
    }

    // 4. Нейтральный текст и иконки (L >= 0.35, S < 0.12)
    if (hsl.s < 0.12f && hsl.l >= 0.35f) {
        // Чисто белый текст на цветных кнопках оставляем белым
        if (contains(slot.token_name, "primary-text") || contains(slot.token_name, "primary-icon")) {
            return;
        }
        if (hsl.l >= 0.78f) {
            Rgb c = lerp_rgb({slot.orig_r, slot.orig_g, slot.orig_b}, pal.text, 0.70f);
            out_r = c.r; out_g = c.g; out_b = c.b;
        } else {
            Rgb c = lerp_rgb({slot.orig_r, slot.orig_g, slot.orig_b}, pal.muted, 0.65f);
            out_r = c.r; out_g = c.g; out_b = c.b;
        }
    }
}

}  // namespace

bool ThemePatcher::init(const PhoenixTargets& targets) {
    targets_ = targets;
    if (!targets_.theme_json_ptr || targets_.theme_json_len < 1024) return false;

    original_json_.assign(targets_.theme_json_ptr, targets_.theme_json_len);
    slots_.clear();
    slots_.reserve(3200);

    // Парсим 4 блока тем и точные смещения каждого "#rrggbbaa" внутри JSON
    std::string current_theme;
    size_t pos = 0;
    const size_t n = original_json_.size();

    while (pos < n) {
        // Отслеживаем текущий id темы: "id": "dark" / "light" / "midnight" / "darker"
        if (original_json_[pos] == '"') {
            size_t k_end = original_json_.find('"', pos + 1);
            if (k_end == std::string::npos) break;
            std::string key = original_json_.substr(pos + 1, k_end - pos - 1);

            size_t p = k_end + 1;
            while (p < n && (original_json_[p] == ' ' || original_json_[p] == '\t')) ++p;
            if (p < n && original_json_[p] == ':') {
                ++p;
                while (p < n && (original_json_[p] == ' ' || original_json_[p] == '\t')) ++p;
                if (p < n && original_json_[p] == '"') {
                    size_t v_end = original_json_.find('"', p + 1);
                    if (v_end == std::string::npos) break;
                    size_t v_len = v_end - (p + 1);

                    if (key == "id" && v_len > 0 && v_len < 32) {
                        current_theme = original_json_.substr(p + 1, v_len);
                    } else if (!current_theme.empty() && v_len == 9 && original_json_[p + 1] == '#') {
                        uint8_t r, g, b, a;
                        if (parse_hex_rgba(original_json_.data() + p + 2, r, g, b, a)) {
                            TokenSlot slot;
                            slot.theme_id = current_theme;
                            slot.token_name = std::move(key);
                            slot.hex_offset = p + 2;
                            slot.orig_r = r;
                            slot.orig_g = g;
                            slot.orig_b = b;
                            slot.orig_a = a;
                            slots_.push_back(std::move(slot));
                        }
                    }
                    pos = v_end + 1;
                    continue;
                }
            }
            pos = k_end + 1;
        } else {
            ++pos;
        }
    }

    initialized_ = !slots_.empty();
    return initialized_;
}

bool ThemePatcher::write_rodata_json(const std::string& patched) {
    if (patched.size() != targets_.theme_json_len) return false;

    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) return false;

    const uintptr_t start = reinterpret_cast<uintptr_t>(targets_.theme_json_ptr);
    const uintptr_t aligned_start = start & ~static_cast<uintptr_t>(page_size - 1);
    const uintptr_t end = start + targets_.theme_json_len;
    const size_t map_len = ((end - aligned_start) + page_size - 1) & ~static_cast<size_t>(page_size - 1);

    if (mprotect(reinterpret_cast<void*>(aligned_start), map_len, PROT_READ | PROT_WRITE) != 0) {
        return false;
    }

    std::memcpy(targets_.theme_json_ptr, patched.data(), patched.size());

    // Возвращаем исходную защиту PROT_READ
    mprotect(reinterpret_cast<void*>(aligned_start), map_len, PROT_READ);
    return true;
}

bool ThemePatcher::refresh_runtime_table() {
    if (!can_hot_reload()) return false;

    // Проверяем флаг состояния OnceLock (0 = уже инициализирована Discord-ом)
    const auto* once_state = reinterpret_cast<const uint32_t*>(
        targets_.builtin_themes_bss + targets_.builtin_themes_size);
    if (*once_state != 0) {
        // Ещё не инициализирована — Discord сам вызовет парсер при старте UI
        return true;
    }

    // Вызываем родную функцию init_builtin_themes во временный буфер 0x30a0 байт,
    // затем атомарно (построчно) копируем в BUILTIN_THEMES
    std::vector<uint8_t> tmp(targets_.builtin_themes_size, 0);
    void* dest_ptr = tmp.data();
    void** dest_ptr_addr = &dest_ptr;
    void*** arg_box = &dest_ptr_addr;

    targets_.init_builtin_themes(arg_box);
    std::memcpy(targets_.builtin_themes_bss, tmp.data(), targets_.builtin_themes_size);
    return true;
}

bool ThemePatcher::apply(const NativeConfig& cfg) {
    if (!initialized_) return false;

    std::string patched = original_json_;

    if (cfg.enabled) {
        for (const auto& slot : slots_) {
            uint8_t r, g, b, a;
            map_token_color(slot, cfg.palette, cfg.tint, cfg.wallpaper, cfg.panel_alpha, r, g, b, a);

            // Точечные переопределения токенов из конфига имеют максимальный приоритет
            auto it = cfg.token_overrides.find(slot.token_name);
            if (it != cfg.token_overrides.end()) {
                std::string ov = it->second;
                if (!ov.empty() && ov[0] == '#') ov.erase(0, 1);
                if (ov.size() == 8) {
                    parse_hex_rgba(ov.c_str(), r, g, b, a);
                } else if (ov.size() == 6) {
                    Rgb rgb;
                    if (parse_hex_rgb(ov, rgb)) {
                        r = rgb.r; g = rgb.g; b = rgb.b;
                    }
                }
            }

            char hex8[8];
            format_hex_rgba(r, g, b, a, hex8);
            std::memcpy(patched.data() + slot.hex_offset, hex8, 8);
        }
    }

    if (!write_rodata_json(patched)) return false;
    refresh_runtime_table();
    return true;
}

}  // namespace wess::native
