#pragma once

#include "theme_presets.hpp"

#include <wayland-client.h>

namespace wess::native {

// Создаёт слой эффектов и поверхности панели и строки настроек.
bool fx_create_ui_surfaces(wl_display* display, wl_compositor* compositor,
                           wl_subcompositor* subcompositor, wl_shm* shm,
                           wl_surface* parent, int width, int height,
                           wl_surface*& tab_surface, wl_subsurface*& tab_subsurface,
                           wl_surface*& panel_surface, wl_subsurface*& panel_subsurface);

void fx_set_size(int win_w, int win_h);
void fx_set_pointer(double x, double y, bool inside);
void fx_update_config(const NativeConfig& cfg);
void fx_shutdown();

}  // namespace wess::native
