#pragma once

#include "theme_presets.hpp"

#include <string>
#include <wayland-client.h>

namespace wess::native {

// Инициализирует статичный wl_subsurface ПОД окном Discord (wl_subsurface_place_below).
// Рисует обои (JPEG/PNG) с масштабированием cover и затемнением, либо сплошной фон pal.bg,
// когда обои выключены (0% CPU после коммита).
void wallpaper_init(struct wl_display* display,
                    struct wl_compositor* compositor,
                    struct wl_subcompositor* subcompositor,
                    struct wl_shm* shm,
                    struct wl_surface* parent_surface,
                    int win_w,
                    int win_h);

void wallpaper_set_size(int win_w, int win_h);
void wallpaper_update(const NativeConfig& cfg, bool force_reload = false);
void wallpaper_shutdown();

// Возвращает true, если удалось найти и декодировать файл обоев, и пишет доминирующий акцент.
bool wallpaper_extract_accent(const std::string& path, Rgb& out_accent);
bool wallpaper_is_loaded();
std::string wallpaper_current_path();

}  // namespace wess::native
