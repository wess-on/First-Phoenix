#pragma once

#include <cstdint>

namespace wess::native {

enum HideFlags : uint32_t {
    kHideNitro     = 1u << 0,
    kHideShop      = 1u << 1,
    kHideQuests    = 1u << 2,
    kHideActiveNow       = 1u << 3,
    kHideFriends         = 1u << 4,
    kHideMessageRequests = 1u << 5,
    kHideGiftButton      = 1u << 6,
};

// Устанавливает лёгкий GOT-хук на gpui::InteractiveElement::id(&str).
// Находится динамически по RIP-relative xref на строку "settings-sidebar-nav".
// Не патчит .text и не требует RWX; при обновлении Discord безопасно возвращает false.
bool gpui_hook_install();

bool gpui_hook_active();

// True, если динамически удалось подтвердить смещения base_style и Display::None
// для скрытия лишних вкладок (Nitro, Магазин, Задания, «Активные»).
bool gpui_hide_supported();

// Задаёт битовую маску HideFlags; применяется мгновенно при следующей перерисовке GPUI.
bool reading_mode();
void set_reading_mode(bool enabled);
void gpui_set_hide_flags(uint32_t flags);

// Возвращает true, если Discord прямо сейчас отрисовывает экран Настроек
// (обновляется при каждом кадре, где встречается user-settings-sidebar* / settings-sidebar*).
bool gpui_is_settings_open();

struct UiRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    uint64_t last_seen_ms = 0;

    bool valid() const { return last_seen_ms != 0 && w > 4.0f && h > 4.0f; }
};

// Timestamp (мс, steady_clock) последнего появления экрана Настроек.
uint64_t gpui_settings_last_seen_ms();

// True, если удалось динамически установить хуки для нативной вкладки «by wess_on»
// внутри user-settings-sidebar-scroller (при ошибке безопасно откатывается к пилюле).
bool gpui_native_tab_active();

void gpui_set_native_tab_enabled(bool enabled);

// True, когда пользователь выбрал встроенную вкладку «by wess_on» в Настройках:
// скрывает родную страницу справа (us-page / us-page-native / us-content-header)
// через GPUI Display::None, чтобы не просвечивал текст родных вкладок.
void gpui_set_native_tab_open(bool open);
bool gpui_is_native_tab_open();

// True, если GPUI уже хотя бы раз скрыл родную страницу настроек при открытом by wess_on.
bool gpui_native_page_hidden();

// Координаты нативной строки «by wess_on» в сайдбаре Настроек и областей Настроек
// (снимаются прямо из Drawable<Div>::paint при отрисовке GPUI).
UiRect gpui_get_tab_bounds();
UiRect gpui_get_sidebar_bounds();
UiRect gpui_get_viewport_bounds();

}  // namespace wess::native
