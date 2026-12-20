#pragma once

#include "theme_presets.hpp"

namespace wess::native {

// Вызывается из loader.cpp при смене конфига извне (например через CLI/inotify/расписание),
// чтобы сразу перерисовать панель, эффекты и разбудить GPUI.
void notify_ui_theme_changed(const NativeConfig& cfg);

// Вызывается из wayland_ui.cpp при действиях пользователя внутри окна Discord.
// Реализовано в loader.cpp.
NativeConfig get_current_config();
void apply_and_persist_config(const NativeConfig& cfg);
bool save_user_profile(const NativeConfig& cfg, int slot = 1);
bool load_user_profile(NativeConfig& out_cfg, int slot = 1);

}  // namespace wess::native
