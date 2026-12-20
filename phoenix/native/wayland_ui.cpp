// Нативная Wayland wl_subsurface-панель «by wess» внутри окна Discord Phoenix.
// 6 вкладок: Стиль | Фон | Эффекты | Лишнее | Ещё | Плагины.
// Z-порядок слоёв:
//   [wallpaper (wl_subsurface_place_below)] -> [Discord GPUI (alpha)] -> [fx_overlay] -> [by wess UI]
// 0 мс задержки, без Vulkan-слоя (только 1-строчный перехват compositeAlpha=PRE_MULTIPLIED при создании swapchain).

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "wayland_ui.hpp"
#include "branding.hpp"
#include "elf_scanner.hpp"
#include "font_patcher.hpp"
#include "fx_overlay.hpp"
#include "plugins.hpp"
#include "chat_tools.hpp"
#include "message_log.hpp"
#include <pango/pangocairo.h>
#include "gpui_hook.hpp"
#include "wallpaper.hpp"

#include <algorithm>
#include <atomic>
#include <cairo/cairo.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <linux/input-event-codes.h>
#include <mutex>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include <wayland-client.h>

namespace wess::native {

namespace {

using PFN_dlsym = void* (*)(void*, const char*);
using PFN_wl_display_connect = struct wl_display* (*)(const char*);
using PFN_wl_display_connect_to_fd = struct wl_display* (*)(int);
using PFN_wl_proxy_add_dispatcher = int (*)(struct wl_proxy*, wl_dispatcher_func_t, const void*, void*);
using PFN_wl_proxy_marshal_array = void (*)(struct wl_proxy*, uint32_t, union wl_argument*);
using PFN_wl_proxy_marshal_array_constructor = struct wl_proxy* (*)(
    struct wl_proxy*, uint32_t, union wl_argument*, const struct wl_interface*);
using PFN_wl_proxy_marshal_array_constructor_versioned = struct wl_proxy* (*)(
    struct wl_proxy*, uint32_t, union wl_argument*, const struct wl_interface*, uint32_t);
using PFN_wl_proxy_get_class = const char* (*)(struct wl_proxy*);
using PFN_wl_proxy_destroy = void (*)(struct wl_proxy*);

using PFN_vkVoidFunction = void (*)();
using PFN_vkGetInstanceProcAddr = PFN_vkVoidFunction (*)(void*, const char*);
using PFN_vkGetDeviceProcAddr = PFN_vkVoidFunction (*)(void*, const char*);
using PFN_vkCreateSwapchainKHR = int (*)(void*, const void*, const void*, void*);

PFN_dlsym real_dlsym = nullptr;
PFN_wl_display_connect real_wl_display_connect = nullptr;
PFN_wl_display_connect_to_fd real_wl_display_connect_to_fd = nullptr;
PFN_wl_proxy_add_dispatcher real_add_dispatcher = nullptr;
PFN_wl_proxy_marshal_array real_marshal_array = nullptr;
PFN_wl_proxy_marshal_array_constructor real_marshal_ctor = nullptr;
PFN_wl_proxy_marshal_array_constructor_versioned real_marshal_ctor_ver = nullptr;
PFN_wl_proxy_get_class real_get_class = nullptr;
PFN_wl_proxy_destroy real_wl_proxy_destroy = nullptr;

PFN_vkGetInstanceProcAddr real_vk_gipa = nullptr;
PFN_vkGetDeviceProcAddr real_vk_gdpa = nullptr;
PFN_vkCreateSwapchainKHR real_vk_create_sc = nullptr;

thread_local bool g_in_dlsym = false;

bool ui_debug() {
    static int dbg = -1;
    if (dbg < 0) {
        const char* e = std::getenv("WESS_NATIVE_DEBUG");
        dbg = (e && (std::strcmp(e, "1") == 0 || std::strcmp(e, "true") == 0)) ? 1 : 0;
    }
    return dbg == 1;
}

void ui_log(const char* fmt, ...) {
    if (!ui_debug()) return;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "[wess-native-ui] ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    va_end(ap);
}

PFN_dlsym get_real_dlsym() {
    if (!real_dlsym) {
        real_dlsym = reinterpret_cast<PFN_dlsym>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.2.5"));
        if (!real_dlsym) real_dlsym = reinterpret_cast<PFN_dlsym>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34"));
        if (!real_dlsym) real_dlsym = reinterpret_cast<PFN_dlsym>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.17"));
        if (!real_dlsym) real_dlsym = reinterpret_cast<PFN_dlsym>(dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.0"));
    }
    return real_dlsym;
}

struct DispWrap {
    wl_dispatcher_func_t orig = nullptr;
    const void* orig_impl = nullptr;
    void* target = nullptr;
    const struct wl_message* last_msg = nullptr;
    int kind = 0;  // 1=pointer, 2=keyboard, 3=xdg_surface, 4=xdg_toplevel
    bool ctrl = false;
    bool shift = false;
    uint32_t last_serial = 0;
    bool has_serial = false;
};

struct ShmBuf {
    struct wl_buffer* buf = nullptr;
    uint8_t* data = nullptr;
    size_t size = 0;
    int w = 0;
    int h = 0;
    int stride = 0;
    bool busy = false;
};

enum HitAction {
    ACT_TOGGLE_PANEL = 1,
    ACT_TOGGLE_ENABLE = 2,
    ACT_PRESET = 3,
    ACT_ACCENT = 4,
    ACT_RESET_OFF = 5,
    ACT_FX = 6,
    ACT_TAB = 7,
    ACT_BG_STYLE = 8,
    ACT_TOGGLE_LIVE_GLOW = 9,
    ACT_TOGGLE_CURSOR_LIGHT = 10,
    ACT_SLIDER_TINT = 11,
    ACT_SLIDER_OPACITY = 12,
    ACT_TOGGLE_SCHEDULE = 13,
    ACT_CYCLE_DAY_START = 14,
    ACT_CYCLE_NIGHT_START = 15,
    ACT_CYCLE_DAY_PRESET = 16,
    ACT_CYCLE_NIGHT_PRESET = 17,
    ACT_SAVE_PROFILE = 18,
    ACT_LOAD_PROFILE = 19,
    // Действия (Фон / Обои / Шрифты / Скрытие вкладок)
    ACT_TOGGLE_WALLPAPER = 20,
    ACT_SLIDER_PANEL_ALPHA = 21,
    ACT_SLIDER_WP_DIM = 22,
    ACT_TOGGLE_AUTO_ACCENT = 23,
    ACT_RELOAD_WALLPAPER = 24,
    ACT_CYCLE_FONT = 27,
    ACT_CYCLE_SLOT = 28,
    ACT_RESTART_DISCORD = 29,
    ACT_PICK_FONT = 30,
    ACT_PICK_WALLPAPER = 31,
    ACT_TOGGLE_UI_MODE = 32,
    ACT_TOGGLE_HIDE_NITRO = 33,
    ACT_TOGGLE_HIDE_SHOP = 34,
    ACT_TOGGLE_HIDE_QUESTS = 35,
    ACT_TOGGLE_HIDE_ACTIVE_NOW = 36,
    ACT_TOGGLE_HIDE_FRIENDS = 37,
    ACT_TOGGLE_HIDE_MSG_REQ = 38,
    ACT_TOGGLE_HIDE_GIFT = 39,
    ACT_PLUGIN_TOGGLE, ACT_PLUGIN_MOVE, ACT_PLUGIN_FOLDER, ACT_PLUGIN_REFRESH, ACT_PLUGIN_PAGE,
    ACT_CHAT_VIEW, ACT_CHAT_RUN, ACT_CHAT_COPY, ACT_CHAT_DELETE, ACT_CHAT_STEP,
    ACT_CHAT_READING, ACT_CHAT_REPLY, ACT_CHAT_CLEAR, ACT_LINK, ACT_REVISE, ACT_VERSION, ACT_FILTER, ACT_TEXT_STEP, ACT_LOG_CONNECT, ACT_LOG_STOP, ACT_LOG_NAV, ACT_LOG_SIDE, ACT_LOG_TEXT,
};

struct HitRect {
    int x = 0, y = 0, w = 0, h = 0;
    int action = 0;
    int index = 0;
    bool contains(double px, double py) const {
        return px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

static constexpr int kPillW = 94;
static constexpr int kPillH = 28;
static constexpr int kPanelW = 316;
static constexpr int kPanelH = 526;
static constexpr int kMarginRight = 14;
static constexpr int kMarginTop = 42;

struct LabelDef {
    const char* id;
    const char* label;
};

static constexpr LabelDef kFxBtns[5] = {
    {"none", "Выкл"},
    {"matrix", "Матрица"},
    {"sakura", "Сакура"},
    {"snow", "Снег"},
    {"fireflies", "Искры"},
};

static constexpr LabelDef kBgBtns[4] = {
    {"flat", "Чистый"},
    {"glow", "Сияние"},
    {"aurora", "Аврора"},
    {"grid", "Сетка"},
};

static constexpr const char* kTabNames[6] = {"Стиль", "Фон", "Эффекты", "Лишнее", "Ещё", "Плагины"};

static constexpr Rgb kQuickAccents[8] = {
    {0xf4, 0x72, 0xb6},  // Sakura pink
    {0x00, 0xe0, 0x8a},  // Matrix emerald
    {0xfa, 0xcc, 0x15},  // Cyberpunk yellow
    {0x22, 0xd3, 0xee},  // Ocean cyan
    {0xf4, 0x3f, 0x5e},  // Crimson
    {0xfb, 0x92, 0x3c},  // Sunset orange
    {0xe8, 0x79, 0xf9},  // Rose
    {0x81, 0x8c, 0xf8},  // Indigo
};

std::mutex g_ui_mu;
std::unordered_map<struct wl_proxy*, DispWrap*> g_disps;

struct wl_display* g_display = nullptr;
struct wl_event_queue* g_ui_queue = nullptr;
struct wl_registry* g_registry = nullptr;
struct wl_compositor* g_compositor = nullptr;
struct wl_subcompositor* g_subcompositor = nullptr;
struct wl_shm* g_shm = nullptr;

struct wl_surface* g_parent_surface = nullptr;
struct wl_proxy* g_main_xdg_surface = nullptr;
struct wl_surface* g_sub_surface_wl = nullptr;
struct wl_subsurface* g_subsurface = nullptr;
struct wl_surface* g_tab_surface_wl = nullptr;
struct wl_subsurface* g_tab_subsurface = nullptr;

DispWrap* g_xdg_surface_disp = nullptr;

int g_win_w = 1280;
int g_win_h = 720;
bool g_panel_open = false;
bool g_native_tab_open = false;
bool g_sub_visible = false;
bool g_tab_visible = false;
int g_active_tab = 0;  // 0=Стиль, 1=Фон, 2=Эффекты, 3=Лишнее, 4=Ещё, 5=Плагины
bool g_pointer_on_sub = false;
bool g_pointer_on_tab = false;
double g_mouse_x = -1.0;
double g_mouse_y = -1.0;
double g_main_mouse_x = -1.0;
double g_main_mouse_y = -1.0;
int g_panel_ox = 0;
int g_panel_oy = 0;
int g_panel_pos_x = 0;
int g_panel_pos_y = 0;
int g_embedded_x = 0;
bool g_embedded_active = false;
int g_settings_scroll = 0;
int g_settings_max_scroll = 0;
int g_hover_idx = -1;
int g_drag_slider = 0;  // 0=нет, 1=tint, 2=opacity, 3=panel_alpha, 4=wp_dim
HitRect g_drag_rect{};

std::string g_status_toast;
int g_toast_ticks = 0;
int g_profile_slot = 1;  // 1..3
std::string g_startup_font;
bool g_startup_font_set = false;
std::atomic<bool> g_need_ui_refresh{false};
std::atomic<bool> g_picker_busy{false};

// Фоновый запуск нативного диалога выбора файла (zenity) без shell и без наследования LD_PRELOAD
void launch_file_picker(bool pick_font) {
    if (g_picker_busy.exchange(true)) return;
    std::thread([pick_font]() {
        gchar* out_buf = nullptr;
        gint exit_status = -1;
        gchar exe[] = "/usr/bin/zenity";
        gchar flag_sel[] = "--file-selection";
        gchar flag_title_font[] = "--title=Выбери свой шрифт (.ttf)";
        gchar flag_filter_font[] = "--file-filter=TrueType | *.ttf *.TTF";
        gchar flag_title_wp[] = "--title=Выбери обои (JPEG/PNG)";
        gchar flag_filter_wp[] = "--file-filter=Images | *.jpg *.jpeg *.png *.JPG *.JPEG *.PNG";
        gchar* argv_font[] = {exe, flag_sel, flag_title_font, flag_filter_font, nullptr};
        gchar* argv_wp[] = {exe, flag_sel, flag_title_wp, flag_filter_wp, nullptr};
        gchar** env = g_environ_unsetenv(g_get_environ(), "LD_PRELOAD");
        env = g_environ_unsetenv(env, "LD_LIBRARY_PATH");
        std::string selected;
        if (g_spawn_sync(nullptr, pick_font ? argv_font : argv_wp, env,
                         G_SPAWN_STDERR_TO_DEV_NULL, nullptr, nullptr,
                         &out_buf, nullptr, &exit_status, nullptr) &&
            exit_status == 0 && out_buf) {
            selected = out_buf;
            size_t nl = selected.find_first_of("\r\n");
            if (nl != std::string::npos) selected.resize(nl);
        }
        g_free(out_buf);
        g_strfreev(env);

        if (!selected.empty() && selected.size() <= 4096) {
            std::error_code ec;
            const std::filesystem::path src(selected);
            const auto st = std::filesystem::symlink_status(src, ec);
            if (!ec && std::filesystem::is_regular_file(st)) {
                const uintmax_t fsz = std::filesystem::file_size(src, ec);
                const uintmax_t max_sz = pick_font ? (24u * 1024u * 1024u) : (32u * 1024u * 1024u);
                if (!ec && fsz >= 128 && fsz <= max_sz) {
                    const std::filesystem::path cfg_dir = std::filesystem::path(default_config_path()).parent_path();
                    if (pick_font) {
                        const std::filesystem::path dst_dir = cfg_dir / "fonts";
                        std::filesystem::create_directories(dst_dir, ec);
                        // Удаляем предыдущий custom-шрифт, чтобы подхватился новый
                        for (const auto& e : std::filesystem::directory_iterator(dst_dir, ec)) {
                            if (std::filesystem::is_regular_file(e.symlink_status(ec))) {
                                std::filesystem::remove(e.path(), ec);
                            }
                        }
                        const std::filesystem::path dst = dst_dir / "custom.ttf";
                        if (std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec)) {
                            NativeConfig cfg = get_current_config();
                            cfg.font = "custom";
                            apply_and_persist_config(cfg);
                            g_need_ui_refresh.store(true, std::memory_order_release);
                            ui_log("custom font loaded from %s", selected.c_str());
                        }
                    } else {
                        std::string ext = src.extension().string();
                        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        const char* dst_name = (ext == ".png") ? "wallpaper.png" : "wallpaper.jpg";
                        // Удаляем альтернативный формат, чтобы не путался приоритет
                        std::filesystem::remove(cfg_dir / (ext == ".png" ? "wallpaper.jpg" : "wallpaper.png"), ec);
                        std::filesystem::remove(cfg_dir / "wallpaper.jpeg", ec);
                        const std::filesystem::path dst = cfg_dir / dst_name;
                        if (std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec)) {
                            NativeConfig cfg = get_current_config();
                            cfg.wallpaper = true;
                            cfg.wallpaper_path = dst.string();
                            if (cfg.auto_accent) {
                                Rgb acc;
                                if (wallpaper_extract_accent(dst.string(), acc)) {
                                    cfg.enabled = true;
                                    cfg.palette.accent = acc;
                                    cfg.palette.border = acc;
                                    cfg.has_custom_palette = true;
                                }
                            }
                            apply_and_persist_config(cfg);
                            g_need_ui_refresh.store(true, std::memory_order_release);
                            ui_log("custom wallpaper loaded from %s", selected.c_str());
                        }
                    }
                }
            }
        }
        g_picker_busy.store(false);
    }).detach();
}

ShmBuf g_pill_bufs[2];
ShmBuf g_panel_bufs[2];
ShmBuf g_tab_bufs[2];
std::vector<HitRect> g_hits;
NativeConfig g_cached_cfg;
bool g_cfg_cached = false;

// --- Вспомогательные функции Cairo ---

void rounded_rect(cairo_t* cr, double x, double y, double w, double h, double r) {
    constexpr double kPi = 3.14159265358979323846;
    r = std::min(r, std::min(w, h) * 0.5);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -kPi * 0.5, 0.0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0.0, kPi * 0.5);
    cairo_arc(cr, x + r, y + h - r, r, kPi * 0.5, kPi);
    cairo_arc(cr, x + r, y + r, r, kPi, kPi * 1.5);
    cairo_close_path(cr);
}

void set_rgb(cairo_t* cr, Rgb c, double a = 1.0) {
    cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0, a);
}

void draw_text_centered(cairo_t* cr, const char* txt, double x, double y, double w, double h,
                        double size, Rgb color, double alpha = 0.96, bool bold = true) {
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, txt, &ext);
    set_rgb(cr, color, alpha);
    double tx = x + (w - ext.width) * 0.5 - ext.x_bearing;
    double ty = y + (h - ext.height) * 0.5 - ext.y_bearing;
    cairo_move_to(cr, tx, ty);
    cairo_show_text(cr, txt);
}

void draw_toggle_row(cairo_t* cr, const HitRect& r, const char* label, bool on,
                     Rgb ui_card, Rgb ui_acc, Rgb ui_txt, Rgb ui_mut) {
    bool hov = g_pointer_on_sub && r.contains(g_mouse_x, g_mouse_y);
    rounded_rect(cr, r.x, r.y, r.w, r.h, 9.0);
    set_rgb(cr, ui_card, hov ? 1.0 : 0.78);
    cairo_fill_preserve(cr);
    set_rgb(cr, ui_txt, hov ? 0.20 : 0.08);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11.4);
    set_rgb(cr, ui_txt, 0.95);
    cairo_move_to(cr, r.x + 12, r.y + r.h * 0.5 + 4.0);
    cairo_show_text(cr, label);

    double sx = r.x + r.w - 46;
    double sy = r.y + (r.h - 18) * 0.5;
    rounded_rect(cr, sx, sy, 36, 18, 9);
    set_rgb(cr, on ? ui_acc : ui_mut, on ? 0.95 : 0.38);
    cairo_fill(cr);
    cairo_arc(cr, on ? (sx + 27) : (sx + 9), sy + 9, 6.5, 0.0, 6.2831853);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.98);
    cairo_fill(cr);
    g_hits.push_back(r);
}

void draw_slider_row(cairo_t* cr, const HitRect& r, const char* label, const char* value_txt,
                     float t, Rgb ui_card, Rgb ui_acc, Rgb ui_txt, Rgb ui_mut) {
    t = std::clamp(t, 0.0f, 1.0f);
    bool hov = g_pointer_on_sub && r.contains(g_mouse_x, g_mouse_y);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 10.6);
    set_rgb(cr, ui_mut, 0.92);
    cairo_move_to(cr, r.x + 2, r.y + 11);
    cairo_show_text(cr, label);

    cairo_text_extents_t ext;
    cairo_text_extents(cr, value_txt, &ext);
    set_rgb(cr, ui_txt, 0.92);
    cairo_move_to(cr, r.x + r.w - ext.width - 2, r.y + 11);
    cairo_show_text(cr, value_txt);

    double tx = r.x + 2;
    double ty = r.y + 22;
    double tw = r.w - 4;
    double th = 7.0;
    rounded_rect(cr, tx, ty, tw, th, 3.5);
    set_rgb(cr, ui_card, 1.0);
    cairo_fill(cr);

    double fw = std::max(th, tw * t);
    rounded_rect(cr, tx, ty, fw, th, 3.5);
    set_rgb(cr, ui_acc, 0.95);
    cairo_fill(cr);

    double kx = tx + tw * t;
    cairo_arc(cr, kx, ty + th * 0.5, hov ? 7.5 : 6.2, 0.0, 6.2831853);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.98);
    cairo_fill_preserve(cr);
    set_rgb(cr, ui_acc, 0.95);
    cairo_set_line_width(cr, 1.8);
    cairo_stroke(cr);

    g_hits.push_back(r);
}

// --- Буферы wl_shm ---

void shm_buf_release(void* data, struct wl_buffer* /*buf*/) {
    static_cast<ShmBuf*>(data)->busy = false;
}

const struct wl_buffer_listener kBufListener = {
    .release = shm_buf_release,
};

bool ensure_shm_buf(ShmBuf& sb, int w, int h) {
    if (sb.buf && sb.w == w && sb.h == h) return true;
    if (!g_shm) return false;
    if (sb.buf) { wl_buffer_destroy(sb.buf); sb.buf = nullptr; }
    if (sb.data) { munmap(sb.data, sb.size); sb.data = nullptr; }

    sb.w = w;
    sb.h = h;
    sb.stride = w * 4;
    sb.size = static_cast<size_t>(sb.stride) * static_cast<size_t>(h);

    int fd = memfd_create("wess-native-ui", MFD_CLOEXEC);
    if (fd < 0) return false;
    if (ftruncate(fd, static_cast<off_t>(sb.size)) != 0) { close(fd); return false; }

    void* mem = mmap(nullptr, sb.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) { close(fd); return false; }

    struct wl_shm_pool* pool = wl_shm_create_pool(g_shm, fd, static_cast<int32_t>(sb.size));
    close(fd);
    if (!pool) { munmap(mem, sb.size); return false; }

    sb.buf = wl_shm_pool_create_buffer(pool, 0, w, h, sb.stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (!sb.buf) { munmap(mem, sb.size); return false; }

    sb.data = static_cast<uint8_t*>(mem);
    sb.busy = false;
    if (g_ui_queue) {
        wl_proxy_set_queue(reinterpret_cast<struct wl_proxy*>(sb.buf), g_ui_queue);
    }
    wl_buffer_add_listener(sb.buf, &kBufListener, &sb);
    return true;
}

ShmBuf* acquire_buf_wh(ShmBuf pair[2], int w, int h) {
    if (g_display && g_ui_queue) {
        wl_display_dispatch_queue_pending(g_display, g_ui_queue);
    }
    w = std::max(16, w);
    h = std::max(16, h);
    int idx = pair[0].busy ? 1 : 0;
    if (!ensure_shm_buf(pair[idx], w, h)) return nullptr;
    return &pair[idx];
}

ShmBuf* acquire_buf(bool panel) {
    return acquire_buf_wh(panel ? g_panel_bufs : g_pill_bufs,
                          panel ? kPanelW : kPillW,
                          panel ? kPanelH : kPillH);
}

struct EmbeddedGeom {
    bool active = false;
    int x = 0, y = 0, w = 0, h = 0;
    int ox = 0, oy = 0;
};

EmbeddedGeom compute_embedded_geom() {
    EmbeddedGeom g;
    const UiRect vp = gpui_get_viewport_bounds();
    const UiRect sb = gpui_get_sidebar_bounds();
    const UiRect tb = gpui_get_tab_bounds();
    if (vp.valid() && vp.w >= 360.0f && vp.h >= 300.0f) {
        g.x = std::max(0, static_cast<int>(vp.x));
        g.y = std::max(0, static_cast<int>(vp.y));
        g.w = std::min(std::max(360, static_cast<int>(vp.w)), std::max(360, g_win_w - g.x));
        g.h = std::min(std::max(300, static_cast<int>(vp.h)), std::max(300, g_win_h - g.y));
    } else if (sb.valid()) {
        g.x = std::max(0, static_cast<int>(sb.x + sb.w) + 1);
        g.y = std::max(36, static_cast<int>(sb.y));
        g.w = std::max(360, g_win_w - g.x);
        g.h = std::max(300, g_win_h - g.y);
    } else if (tb.valid()) {
        // Правый край user-settings-sidebar-scroller + отступ разделителя
        g.x = std::clamp(static_cast<int>(tb.x + tb.w) + 18, 220, std::max(220, g_win_w - 360));
        g.y = 36;
        g.w = std::max(360, g_win_w - g.x);
        g.h = std::max(300, g_win_h - g.y);
    } else {
        g.x = std::min(std::max(240, static_cast<int>(g_win_w * 0.24f)), std::max(0, g_win_w - 360));
        g.y = 36;
        g.w = std::max(360, g_win_w - g.x);
        g.h = std::max(300, g_win_h - g.y);
    }
    g.w = std::min(g.w, std::max(360, g_win_w));
    g.h = std::min(g.h, std::max(300, g_win_h));
    g.ox = 0;
    g.oy = 0;
    g.active = true;
    return g;
}

void wake_gpui_repaint() {
    DispWrap* xw = nullptr;
    uint32_t serial = 0;
    const struct wl_message* msg = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_ui_mu);
        xw = g_xdg_surface_disp;
        if (xw && xw->has_serial && xw->target && xw->last_msg) {
            serial = xw->last_serial;
            msg = xw->last_msg;
        } else {
            xw = nullptr;
        }
    }
    if (!xw || !xw->orig || !xw->target || !msg) return;
    union wl_argument args[1];
    args[0].u = serial;
    xw->orig(xw->orig_impl, xw->target, 0 /* configure */, msg, args);
}

void update_subsurface_position() {
    if (!g_subsurface) return;
    if (g_embedded_active) {
        wl_subsurface_set_position(g_subsurface, g_panel_pos_x, g_panel_pos_y);
        return;
    }
    int w = g_panel_open ? kPanelW : kPillW;
    int x = std::max(8, g_win_w - w - kMarginRight);
    g_panel_pos_x = x;
    g_panel_pos_y = kMarginTop;
    wl_subsurface_set_position(g_subsurface, x, kMarginTop);
}

void commit_and_sync(NativeConfig& cfg, bool repaint_gpui, bool update_wp = true, bool force_wp = false) {
    g_cached_cfg = cfg;
    g_cfg_cached = true;
    apply_and_persist_config(cfg);
    if (update_wp) wallpaper_update(cfg, force_wp);
    fx_update_config(cfg);
    if (repaint_gpui) wake_gpui_repaint();
}

const char* preset_label_by_id(const std::string& id) {
    if (const auto* p = find_preset(id)) return p->name.c_str();
    return id.c_str();
}

std::string next_preset_id(const std::string& id) {
    const auto& ps = builtin_presets();
    for (size_t i = 0; i < ps.size(); ++i) {
        if (ps[i].id == id) return ps[(i + 1) % ps.size()].id;
    }
    return ps.front().id;
}

bool should_use_native_tab(const NativeConfig& cfg) {
    return cfg.ui_mode == "settings" && gpui_native_tab_active() &&
           gpui_is_settings_open() && gpui_get_tab_bounds().valid();
}

void render_tab_row() {
    if (!g_tab_surface_wl || !g_tab_subsurface || !g_shm) return;
    if (!g_cfg_cached) {
        g_cached_cfg = get_current_config();
        g_cfg_cached = true;
    }
    const NativeConfig& cfg = g_cached_cfg;
    const UiRect tab = gpui_get_tab_bounds();
    if (!should_use_native_tab(cfg)) {
        if (g_tab_visible) {
            wl_surface_attach(g_tab_surface_wl, nullptr, 0, 0);
            wl_surface_commit(g_tab_surface_wl);
            if (g_display) wl_display_flush(g_display);
            g_tab_visible = false;
            g_pointer_on_tab = false;
        }
        return;
    }

    const int tx = std::max(0, static_cast<int>(tab.x));
    const int ty = std::max(0, static_cast<int>(tab.y));
    const int tw = std::max(80, static_cast<int>(tab.w));
    const int th = std::max(26, static_cast<int>(tab.h));
    ShmBuf* sb = acquire_buf_wh(g_tab_bufs, tw, th);
    if (!sb) return;

    const ThemePalette& pal = cfg.palette;
    const Rgb ui_card = cfg.enabled ? pal.elevated : Rgb{0x2b, 0x2d, 0x31};
    const Rgb ui_acc = cfg.enabled ? pal.accent : Rgb{0x58, 0x65, 0xf2};
    const Rgb ui_txt = cfg.enabled ? pal.text : Rgb{0xf2, 0xf3, 0xf5};
    const Rgb ui_mut = cfg.enabled ? pal.muted : Rgb{0x94, 0x9b, 0xa4};

    std::memset(sb->data, 0, sb->size);
    cairo_surface_t* cs = cairo_image_surface_create_for_data(
        sb->data, CAIRO_FORMAT_ARGB32, sb->w, sb->h, sb->stride);
    cairo_t* cr = cairo_create(cs);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);

    const bool active = g_native_tab_open;
    const bool hov = g_pointer_on_tab;
    rounded_rect(cr, 1.0, 1.0, tw - 2.0, th - 2.0, 8.0);
    if (active) {
        set_rgb(cr, ui_acc, 0.24);
        cairo_fill_preserve(cr);
        set_rgb(cr, ui_acc, 0.72);
        cairo_set_line_width(cr, 1.1);
        cairo_stroke(cr);
        // Левая акцентная полоска как у активной вкладки Настроек
        rounded_rect(cr, 2.0, 6.0, 3.2, th - 12.0, 1.6);
        set_rgb(cr, ui_acc, 1.0);
        cairo_fill(cr);
    } else if (hov) {
        set_rgb(cr, ui_card, 0.85);
        cairo_fill_preserve(cr);
        set_rgb(cr, ui_acc, 0.35);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);
    } else {
        set_rgb(cr, ui_card, 0.28);
        cairo_fill(cr);
    }

    // Точка-индикатор
    cairo_arc(cr, 15.0, th * 0.5, 4.0, 0.0, 6.2831853);
    set_rgb(cr, cfg.enabled ? ui_acc : ui_mut, active ? 1.0 : 0.88);
    cairo_fill(cr);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 12.2);
    set_rgb(cr, ui_txt, (active || hov) ? 1.0 : 0.90);
    cairo_move_to(cr, 27.0, th * 0.5 + 4.3);
    draw_brand_label(cr, BrandLabel::Title);

    // Короткий бейдж справа
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 9.2);
    set_rgb(cr, active ? ui_acc : ui_mut, active ? 0.98 : 0.78);
    cairo_text_extents_t ext{};
    cairo_text_extents(cr, "MOD", &ext);
    if (tw > 140) {
        cairo_move_to(cr, tw - ext.width - 12.0, th * 0.5 + 3.2);
        cairo_show_text(cr, "MOD");
    }

    cairo_destroy(cr);
    cairo_surface_destroy(cs);

    wl_subsurface_set_position(g_tab_subsurface, tx, ty);
    sb->busy = true;
    wl_surface_attach(g_tab_surface_wl, sb->buf, 0, 0);
    wl_surface_damage_buffer(g_tab_surface_wl, 0, 0, sb->w, sb->h);
    wl_surface_commit(g_tab_surface_wl);
    if (g_display) wl_display_flush(g_display);
    g_tab_visible = true;
}

bool should_show_subsurface(const NativeConfig& cfg) {
    if (g_native_tab_open && gpui_is_settings_open()) return true;
    if (g_panel_open) return true;
    // Если нативная вкладка «by wess_on» активна в сайдбаре Настроек — прячем дублирующую пилюлю
    if (should_use_native_tab(cfg)) return false;
    // Если хук Настроек не установился (обновление Discord), безопасно показываем запасную пилюлю
    if (cfg.ui_mode != "settings" || !gpui_hook_active()) return true;
    return gpui_is_settings_open();
}

void draw_ds_divider(cairo_t* cr, int x, int y, int w, Rgb ui_txt) {
    set_rgb(cr, ui_txt, 0.08);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, x, y + 0.5);
    cairo_line_to(cr, x + w, y + 0.5);
    cairo_stroke(cr);
}

void draw_ds_section(cairo_t* cr, int x, int y, const char* title, Rgb ui_mut) {
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11.2);
    set_rgb(cr, ui_mut, 0.92);
    cairo_move_to(cr, x, y + 12);
    cairo_show_text(cr, title);
}

void draw_ds_switch(cairo_t* cr, double sx, double sy, bool on, Rgb ui_acc, Rgb ui_mut) {
    constexpr double sw = 42.0;
    constexpr double sh = 24.0;
    rounded_rect(cr, sx, sy, sw, sh, 12.0);
    set_rgb(cr, on ? ui_acc : ui_mut, on ? 1.0 : 0.42);
    cairo_fill(cr);
    const double kx = on ? (sx + sw - 12.0) : (sx + 12.0);
    cairo_arc(cr, kx, sy + 12.0, 9.0, 0.0, 6.2831853);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.98);
    cairo_fill(cr);
}

void draw_ds_button(cairo_t* cr, const HitRect& r, const char* label, bool primary,
                    Rgb ui_card, Rgb ui_acc, Rgb ui_txt, int clip_top, int clip_bot) {
    const bool hov = g_pointer_on_sub && r.contains(g_mouse_x, g_mouse_y) &&
                     g_mouse_y >= clip_top && g_mouse_y <= clip_bot;
    rounded_rect(cr, r.x, r.y, r.w, r.h, 8.0);
    if (primary) {
        set_rgb(cr, ui_acc, hov ? 1.0 : 0.88);
        cairo_fill(cr);
        draw_text_centered(cr, label, r.x, r.y, r.w, r.h, 12.2, {255, 255, 255}, 0.98);
    } else {
        set_rgb(cr, ui_card, hov ? 1.0 : 0.80);
        cairo_fill_preserve(cr);
        set_rgb(cr, ui_txt, hov ? 0.24 : 0.12);
        cairo_set_line_width(cr, 1.0);
        cairo_stroke(cr);
        draw_text_centered(cr, label, r.x, r.y, r.w, r.h, 12.0, ui_txt, 0.94);
    }
    if (r.y + r.h > clip_top && r.y < clip_bot) g_hits.push_back(r);
}

int plugin_page = 0;
enum PluginView { LuaList, ChatPanel, History, MessageLog };
int log_index=0, log_page=0;
bool log_current=false;
PluginView plugin_view = ChatPanel;
int version_index = 0, text_page = 0, plugin_filter = 0;
std::vector<int> filtered_cards(const plugins::Catalog &catalog) {
    std::vector<int> ids;
    for (size_t i = 0; i < catalog.cards.size(); ++i) {
        auto &c = catalog.cards[i];
        if (!plugin_filter || (plugin_filter == 1 && c.enabled) || (plugin_filter == 2 && c.reply) ||
            (plugin_filter == 3 && !c.reply))
            ids.push_back(static_cast<int>(i));
    }
    return ids;
}
int bookmark_index = 0;
bool confirm_clear = false;
void toggle_reading() {
    set_reading_mode(!reading_mode());
    fx_update_config(get_current_config());
    wake_gpui_repaint();
}

PangoLayout *history_layout(cairo_t *cr, int width, const std::string &text) {
    static PangoLayout *layout = nullptr;
    if (text.empty()) {
        g_clear_object(&layout);
        return nullptr;
    }
    if (!layout) {
        layout = pango_cairo_create_layout(cr);
        auto *font = pango_font_description_from_string("Sans 10");
        pango_layout_set_font_description(layout, font);
        pango_font_description_free(font);
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    }
    if (pango_layout_get_width(layout) != width * PANGO_SCALE)
        pango_layout_set_width(layout, width * PANGO_SCALE);
    if (text != pango_layout_get_text(layout))
        pango_layout_set_text(layout, text.data(), text.size());
    return layout;
}

void draw_plugins(cairo_t *cr, int x, int &y, int w, int top, int bottom, Rgb card, Rgb accent, Rgb txt,
                  Rgb muted) {
    auto catalog = plugins::catalog();
    auto ids = filtered_cards(catalog);
    const int count = static_cast<int>(ids.size());
    const int pages = std::max(1, (count + 3) / 4);
    plugin_page = std::clamp(plugin_page, 0, pages - 1);
    auto button = [&](int left, int width, int action, int index, const char *text, bool active = false) {
        draw_ds_button(cr, {left, y, width, 30, action, index}, text, active, card, accent, txt, top, bottom);
    };
    auto line = [&](int dy, int width, const std::string &str, bool title) {
        cairo_save(cr);
        cairo_rectangle(cr, x, y + dy - 15, width, 20);
        cairo_clip(cr);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                               title ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, title ? 13 : 11);
        set_rgb(cr, title ? txt : muted, 1);
        cairo_move_to(cr, x, y + dy);
        cairo_show_text(cr, str.c_str());
        cairo_restore(cr);
    };
    if (!chat::available()) {
        line(20, w, catalog.notice, true);
        y += 40;
        return;
    }
    int tab=(w-9)/4;
    button(x,tab,ACT_CHAT_VIEW,ChatPanel,"Чат · F9",plugin_view==ChatPanel);
    button(x+tab+3,tab,ACT_CHAT_VIEW,History,"История",plugin_view==History);
    button(x+2*(tab+3),tab,ACT_CHAT_VIEW,MessageLog,"Журнал",plugin_view==MessageLog);
    button(x+3*(tab+3),tab,ACT_CHAT_VIEW,LuaList,("Lua · "+std::to_string(catalog.cards.size())).c_str(),plugin_view==LuaList);
    y+=39;
    if(plugin_view==MessageLog){
        auto v=messages::view(log_index);
        line(16,w,"MessageLogger  ·  Discord RPC",true);
        y+=27;
        line(14,w,v.status,false);
        y+=21;
        if(!v.channel.empty()){
            line(14,w,"Канал "+v.channel,false);
            y+=22;
        }
        if(!v.running && !v.count){
            line(15,w,"Скопируйте ссылку на сообщение Discord.",false);
            y+=22;
            line(15,w,"Подписка охватит весь выбранный чат.",false);
            y+=22;
            line(15,w,"Текст хранится в памяти до отключения.",false);
            y+=29;
            button(x,w,ACT_LOG_CONNECT,0,"Подключить по ссылке из буфера",true);
            y+=40;
            return;
        }
        button(x,w,ACT_LOG_STOP,0,"Отключить и очистить журнал");
        y+=40;
        if(!v.count){
            line(15,w,"Здесь появятся удаления и правки.",false);
            y+=26;
            return;
        }
        log_index=std::min(log_index,v.count-1);
        line(20,w-80,(v.kind=="deleted"?"Удалено  ·  ":"Изменено  ·  ")+std::to_string(log_index+1)+" / "+std::to_string(v.count),true);
        button(x+w-70,32,ACT_LOG_NAV,-1,"‹");
        button(x+w-32,32,ACT_LOG_NAV,1,"›");
        y+=36;
        if(!v.current.empty()){
            button(x,(w-5)/2,ACT_LOG_SIDE,0,"Было",!log_current);
            button(x+(w+5)/2,(w-5)/2,ACT_LOG_SIDE,1,"Стало",log_current);
            y+=36;
        }
        const auto& text=log_current && !v.current.empty()?v.current:v.previous;
        auto *layout=history_layout(cr,w-20,text);
        int lines=pango_layout_get_line_count(layout);
        int parts=(lines+4)/5;
        log_page=std::clamp(log_page,0,parts-1);
        rounded_rect(cr,x,y,w,112,8);
        set_rgb(cr,v.kind=="deleted"?Rgb{170,40,65}:card,0.42);cairo_fill(cr);
        cairo_save(cr);cairo_rectangle(cr,x+5,y,w-10,112);cairo_clip(cr);
        set_rgb(cr,txt,1);
        for(int j=0;j<5 && log_page*5+j<lines;++j){
            cairo_move_to(cr,x+10,y+20+j*20);
            pango_cairo_show_layout_line(cr,pango_layout_get_line_readonly(layout,log_page*5+j));
        }
        cairo_restore(cr);
        y+=120;
        if(parts>1){
            button(x,36,ACT_LOG_TEXT,-1,"‹");
            button(x+42,100,ACT_LOG_TEXT,1,(std::to_string(log_page+1)+"/"+std::to_string(parts)+" ›").c_str());
            y+=35;
        }
        return;
    }
    if (plugin_view != LuaList) {
        auto v = chat::view(bookmark_index, version_index);
        int n = v.count;
        bookmark_index = std::clamp(bookmark_index, 0, std::max(0, n - 1));
        if (plugin_view == History) {
            line(15, w,
                 "Сохранено вручную · " + std::to_string(n ? bookmark_index + 1 : 0) + " / " +
                     std::to_string(n),
                 true);
            y += 24;
            if (!n) {
                line(16, w, "Скопируйте текст и выберите «В закладки».", false);
                y += 24;
                line(16, w, "Для версий добавьте ссылку на сообщение.", false);
                y += 28;
                return;
            }
            button(x, 32, ACT_CHAT_STEP, -1, "‹");
            button(x + 38, 32, ACT_CHAT_STEP, 1, "›");
            if (v.link.empty())
                button(x + 76, w - 76, ACT_LINK, bookmark_index, "Привязать ссылку");
            else {
                button(x + 76, 74, ACT_LINK, bookmark_index, "Ссылка");
                button(x + 156, w - 156, ACT_REVISE, bookmark_index, "Новая версия");
            }
            y += 35;
            line(15, w, v.notice.empty() ? "Версии хранятся до выхода из клиента" : v.notice, false);
            y += 25;
            draw_ds_divider(cr, x, y, w, txt);
            y += 8;
            version_index = std::clamp(version_index, 0, v.versions - 1);
            line(20, w - 80,
                 v.saved + " · " + std::to_string(v.versions - version_index) + " / " +
                     std::to_string(v.versions),
                 true);
            if (v.versions > 1) {
                button(x + w - 70, 32, ACT_VERSION, 1, "‹");
                button(x + w - 32, 32, ACT_VERSION, -1, "›");
            }
            y += 36;
            // Pango wraps UTF-8 by grapheme boundaries, including long URLs.
            // Cache only the visible page's layout across pointer-motion redraws.
            auto *layout = history_layout(cr, w - 20, v.selected);
            int lines = pango_layout_get_line_count(layout);
            int parts = (lines + 4) / 5;
            text_page = std::clamp(text_page, 0, parts - 1);
            rounded_rect(cr, x, y, w, 112, 8);
            set_rgb(cr, card, 0.64);
            cairo_fill(cr);
            cairo_save(cr);
            cairo_rectangle(cr, x + 6, y, w - 12, 112);
            cairo_clip(cr);
            set_rgb(cr, txt, 1);
            for (int j = 0; j < 5 && text_page * 5 + j < lines; ++j) {
                cairo_move_to(cr, x + 10, y + 20 + j * 20);
                pango_cairo_show_layout_line(cr, pango_layout_get_line_readonly(layout, text_page * 5 + j));
            }
            cairo_restore(cr);
            y += 119;
            if (parts > 1) {
                button(x, 32, ACT_TEXT_STEP, -1, "‹");
                button(x + 38, 60, ACT_TEXT_STEP, 1,
                       (std::to_string(text_page + 1) + "/" + std::to_string(parts) + " ›").c_str());
            }
            button(x + w - 180, 94, ACT_CHAT_COPY, bookmark_index, "Копировать");
            button(x + w - 80, 80, ACT_CHAT_DELETE, bookmark_index, "Удалить");
            y += 38;
            button(x, w, ACT_CHAT_CLEAR, 0, confirm_clear ? "Подтвердить очистку" : "Очистить закладки",
                   confirm_clear);
            y += 39;
            return;
        }
        int half = (w - 6) / 2;
        line(14, w, "СКОПИРУЙТЕ ТЕКСТ И ВЫБЕРИТЕ ДЕЙСТВИЕ", false);
        y += 23;
        button(x, half, ACT_CHAT_RUN, 0, "В закладки");
        button(x + half + 6, half, ACT_CHAT_RUN, 1, "Цитата");
        y += 36;
        button(x, half, ACT_CHAT_RUN, 2, "Блок кода");
        button(x + half + 6, half, ACT_CHAT_RUN, 3, "Очистить ссылку");
        y+=36;
        button(x, half, ACT_CHAT_RUN, static_cast<int>(chat::Action::Count), "Слова и знаки");
        button(x + half + 6, half, ACT_CHAT_RUN, static_cast<int>(chat::Action::Plain), "Убрать скрытые");
        y += 35;
        line(14, w, v.notice.empty() ? "Текст остаётся на устройстве" : v.notice, false);
        y += 25;
        draw_ds_divider(cr, x, y, w, txt);
        y += 8;
        button(x, w, ACT_CHAT_READING, 0,
               reading_mode() ? "F10   Режим чтения включён" : "F10   Включить режим чтения", reading_mode());
        y += 36;
        line(13, w, "Убирает промо, «Активные» и частицы", false);
        y += 26;
        draw_ds_divider(cr, x, y, w, txt);
        y += 6;
        line(20, w, "Закладки сеанса · " + std::to_string(n) + " / 30", true);
        y += 28;
        line(15,w,"Ручные версии доступны в истории.",false);
        y += 24;
        button(x, w, ACT_CHAT_VIEW, History, "Открыть историю");
        y += 38;
        return;
    }
    button(x, 88, ACT_PLUGIN_FOLDER, 0, "Папка");
    button(x + 94, 94, ACT_PLUGIN_REFRESH, 0, "Обновить");
    if (pages > 1) {
        button(x + w - 90, 32, ACT_PLUGIN_PAGE, -1, "‹");
        button(x + w - 52, 52, ACT_PLUGIN_PAGE, 1,
               (std::to_string(plugin_page + 1) + "/" + std::to_string(pages) + " ›").c_str());
    }
    y += 36;
    const char *filters[] = {"Все", "Вкл", "Ответы", "Виджеты"};
    for (int f = 0; f < 4; f++)
        button(x + f * (w + 4) / 4, (w - 12) / 4, ACT_FILTER, f, filters[f], f == plugin_filter);
    y += 35;
    auto notice = chat::view(-1).notice;
    line(15, w, notice.empty() || !catalog.notice.starts_with("Включайте") ? catalog.notice : notice, false);
    y += 24;
    if (!count) {
        line(20, w, "В этой категории пока пусто", false);
        y += 30;
    }
    for (int row = plugin_page * 4; row < std::min(count, plugin_page * 4 + 4); ++row) {
        int i = ids[row];
        const auto &c = catalog.cards[i];
        line(20, w - (c.reply && c.enabled ? 172 : 116), c.name, true);
        if (c.enabled && c.reply) {
            button(x + w - 168, 92, ACT_CHAT_REPLY, i, "Копировать");
        } else if (c.enabled) {
            button(x + w - 110, 34, ACT_PLUGIN_MOVE, i, "");
            const int left = x + w - 103;
            rounded_rect(cr, left, y + 7, 20, 16, 3);
            set_rgb(cr, txt, 0.8);
            cairo_set_line_width(cr, 1.3);
            cairo_stroke(cr);
            cairo_rectangle(cr, left + (c.corner % 2 ? 11 : 3), y + (c.corner < 2 ? 15 : 10), 6, 5);
            set_rgb(cr, txt, 1.0);
            cairo_fill(cr);
        }
        button(x + w - 70, 70, ACT_PLUGIN_TOGGLE, i, c.enabled ? "Вкл" : "Выкл", c.enabled);
        if (c.enabled && !c.choices.empty()) {
            y += 32;
            button(x + w - 100, 100, ACT_PLUGIN_MOVE, i, c.choices[c.corner].c_str());
            line(19, w - 106, c.description, false);
            y -= 27;
        } else
            line(46, w, c.status.empty() ? c.description : c.status, false);
        y += 56;
        draw_ds_divider(cr, x, y, w, txt);
        y += 10;
    }
}

void draw_ds_toggle_row(cairo_t* cr, int x, int& y, int w, const char* title, const char* desc,
                        bool on, int action, Rgb ui_card, Rgb ui_acc, Rgb ui_txt, Rgb ui_mut,
                        int clip_top, int clip_bot) {
    constexpr int h = 58;
    HitRect r{x, y, w, h, action, 0};
    const bool hov = g_pointer_on_sub && r.contains(g_mouse_x, g_mouse_y) &&
                     g_mouse_y >= clip_top && g_mouse_y <= clip_bot;
    if (hov) {
        rounded_rect(cr, x - 8, y + 3, w + 16, h - 6, 8.0);
        set_rgb(cr, ui_card, 0.36);
        cairo_fill(cr);
    }

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 13.8);
    set_rgb(cr, ui_txt, 0.96);
    cairo_move_to(cr, x, y + 24);
    cairo_show_text(cr, title);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11.6);
    set_rgb(cr, ui_mut, 0.88);
    cairo_move_to(cr, x, y + 43);
    cairo_show_text(cr, desc);

    draw_ds_switch(cr, x + w - 42, y + (h - 24) / 2, on, ui_acc, ui_mut);
    if (y + h > clip_top && y < clip_bot) g_hits.push_back(r);
    y += h;
    draw_ds_divider(cr, x, y, w, ui_txt);
}

void draw_ds_slider_row(cairo_t* cr, int x, int& y, int w, const char* title, const char* desc,
                        const char* val_txt, float t, int action,
                        Rgb ui_card, Rgb ui_acc, Rgb ui_txt, Rgb ui_mut,
                        int clip_top, int clip_bot) {
    t = std::clamp(t, 0.0f, 1.0f);
    constexpr int h = 76;

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 13.6);
    set_rgb(cr, ui_txt, 0.96);
    cairo_move_to(cr, x, y + 22);
    cairo_show_text(cr, title);

    cairo_text_extents_t ext{};
    cairo_set_font_size(cr, 12.6);
    cairo_text_extents(cr, val_txt, &ext);
    rounded_rect(cr, x + w - ext.width - 18, y + 6, ext.width + 18, 22, 6.0);
    set_rgb(cr, ui_acc, 0.20);
    cairo_fill(cr);
    set_rgb(cr, ui_acc, 1.0);
    cairo_move_to(cr, x + w - ext.width - 9, y + 21);
    cairo_show_text(cr, val_txt);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11.4);
    set_rgb(cr, ui_mut, 0.88);
    cairo_move_to(cr, x, y + 39);
    cairo_show_text(cr, desc);

    HitRect sr{x, y + 46, w, 24, action, 0};
    const bool hov = g_pointer_on_sub && sr.contains(g_mouse_x, g_mouse_y) &&
                     g_mouse_y >= clip_top && g_mouse_y <= clip_bot;
    const double ty = y + 54.0;
    const double th = 7.0;
    rounded_rect(cr, x, ty, w, th, 3.5);
    set_rgb(cr, ui_card, 0.95);
    cairo_fill(cr);
    if (t > 0.005f) {
        rounded_rect(cr, x, ty, std::max(7.0, w * static_cast<double>(t)), th, 3.5);
        set_rgb(cr, ui_acc, 0.96);
        cairo_fill(cr);
    }
    const double kx = x + w * static_cast<double>(t);
    cairo_arc(cr, kx, ty + th * 0.5, hov ? 9.0 : 7.5, 0.0, 6.2831853);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.98);
    cairo_fill_preserve(cr);
    set_rgb(cr, ui_acc, 0.98);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    if (sr.y + sr.h > clip_top && sr.y < clip_bot) g_hits.push_back(sr);
    y += h;
    draw_ds_divider(cr, x, y, w, ui_txt);
}

// Полноценная страница настроек в стиле родных системных настроек Discord
void render_settings_page(cairo_t* cr, const NativeConfig& cfg, int pw, int ph,
                          Rgb ui_bg, Rgb ui_card, Rgb ui_acc, Rgb ui_txt, Rgb ui_mut) {
    const bool native_hidden = gpui_native_page_hidden();
    if (!native_hidden) {
        // Пока GPUI ещё не скрыл родную вкладку (самый первый кадр) — непрозрачная подложка,
        // чтобы «Пароли и безопасность» ни на кадр не просвечивали снизу.
        rounded_rect(cr, 0.0, 0.0, pw, ph, 0.0);
        set_rgb(cr, ui_bg, 0.99);
        cairo_fill(cr);

        set_rgb(cr, ui_txt, 0.08);
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, 0.5, 0.0);
        cairo_line_to(cr, 0.5, ph);
        cairo_stroke(cr);
    }

    const int pad_x = (pw > 620) ? 40 : 24;
    const int col_w = std::max(300, std::min(740, pw - pad_x * 2));
    const int x = pad_x;

    // Фиксированная шапка и горизонтальные вкладки с подчёркиванием
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 21.0);
    set_rgb(cr, ui_txt, 0.98);
    cairo_move_to(cr, x, 40);
    draw_brand_label(cr, BrandLabel::Title);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12.0);
    set_rgb(cr, ui_mut, 0.88);
    cairo_move_to(cr, x, 60);
    draw_brand_label(cr, BrandLabel::Header);

    const int tabs_y = 78;
    const int tabs_h = 34;
    int tx = x;
    const bool compact = col_w < 490;
    for (int i = 0; i < 6; ++i) {
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, compact ? 9.0 : 13.0);
        cairo_text_extents_t ext{};
        cairo_text_extents(cr, kTabNames[i], &ext);
        const int tw = static_cast<int>(ext.width) + (compact ? 8 : 22);
        HitRect tr{tx, tabs_y, tw, tabs_h, ACT_TAB, i};
        const bool active = (g_active_tab == i);
        const bool hov = g_pointer_on_sub && tr.contains(g_mouse_x, g_mouse_y);
        set_rgb(cr, active ? ui_txt : (hov ? ui_txt : ui_mut), active ? 1.0 : (hov ? 0.92 : 0.78));
        cairo_move_to(cr, tx + (compact ? 4 : 11), tabs_y + 21);
        cairo_show_text(cr, kTabNames[i]);
        if (active) {
            rounded_rect(cr, tx + 6, tabs_y + tabs_h - 3, tw - 12, 3, 1.5);
            set_rgb(cr, ui_acc, 1.0);
            cairo_fill(cr);
        }
        g_hits.push_back(tr);
        tx += tw + (compact ? 2 : 8);
    }
    const int body_top = tabs_y + tabs_h;
    draw_ds_divider(cr, x, body_top, col_w, ui_txt);

    // Скроллируемая область содержимого
    cairo_save(cr);
    cairo_rectangle(cr, 0, body_top + 1, pw, std::max(0, ph - body_top - 1));
    cairo_clip(cr);

    int y = body_top + 18 - g_settings_scroll;
    const int clip_top = body_top + 1;
    const int clip_bot = ph;

    if (g_active_tab == 5) {
        draw_plugins(cr,x,y,col_w,clip_top,clip_bot,ui_card,ui_acc,ui_txt,ui_mut);
    } else if (g_active_tab == 0) {
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Кастомная тема",
                           "Применять палитру, акценты и прозрачность ManaTheme прямо в RAM",
                           cfg.enabled, ACT_TOGGLE_ENABLE, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 18;
        draw_ds_section(cr, x, y, "СТИЛИ ИЗ CLASSIC (ПАЛИТРА + ЭФФЕКТЫ)", ui_mut);
        y += 22;

        const auto& presets = builtin_presets();
        const int cols = (col_w >= 540) ? 4 : 2;
        const int gap = 10;
        const int card_w = (col_w - gap * (cols - 1)) / cols;
        const int card_h = 56;
        for (size_t i = 0; i < presets.size() && i < 8; ++i) {
            const int c = static_cast<int>(i % cols);
            const int r = static_cast<int>(i / cols);
            const int cx = x + c * (card_w + gap);
            const int cy = y + r * (card_h + gap);
            HitRect hr{cx, cy, card_w, card_h, ACT_PRESET, static_cast<int>(i)};
            const bool active = cfg.enabled && (cfg.preset == presets[i].id);
            const bool hov = g_pointer_on_sub && hr.contains(g_mouse_x, g_mouse_y) &&
                             g_mouse_y >= clip_top && g_mouse_y <= clip_bot;
            rounded_rect(cr, cx, cy, card_w, card_h, 10.0);
            set_rgb(cr, presets[i].surface, hov ? 1.0 : 0.94);
            cairo_fill_preserve(cr);
            set_rgb(cr, active ? presets[i].accent : ui_txt, active ? 1.0 : (hov ? 0.35 : 0.12));
            cairo_set_line_width(cr, active ? 2.2 : 1.0);
            cairo_stroke(cr);

            cairo_arc(cr, cx + 18, cy + 28, 7.0, 0.0, 6.2831853);
            set_rgb(cr, presets[i].accent, 1.0);
            cairo_fill(cr);
            cairo_arc(cr, cx + 32, cy + 28, 4.5, 0.0, 6.2831853);
            set_rgb(cr, presets[i].elevated, 1.0);
            cairo_fill(cr);

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 12.6);
            set_rgb(cr, presets[i].text, 0.96);
            cairo_move_to(cr, cx + 44, cy + 32);
            cairo_show_text(cr, presets[i].name.c_str());

            if (cy + card_h > clip_top && cy < clip_bot) g_hits.push_back(hr);
        }
        const int rows = (8 + cols - 1) / cols;
        y += rows * (card_h + gap) + 12;
        draw_ds_divider(cr, x, y, col_w, ui_txt);
        y += 16;

        draw_ds_section(cr, x, y, "БЫСТРЫЙ АКЦЕНТНЫЙ ЦВЕТ", ui_mut);
        y += 24;
        for (int i = 0; i < 8; ++i) {
            HitRect ar{x + i * 42, y, 32, 32, ACT_ACCENT, i};
            const bool hov = g_pointer_on_sub && ar.contains(g_mouse_x, g_mouse_y) &&
                             g_mouse_y >= clip_top && g_mouse_y <= clip_bot;
            const bool sel = cfg.enabled &&
                             cfg.palette.accent.r == kQuickAccents[i].r &&
                             cfg.palette.accent.g == kQuickAccents[i].g &&
                             cfg.palette.accent.b == kQuickAccents[i].b;
            cairo_arc(cr, ar.x + 16, ar.y + 16, hov ? 14.0 : 12.5, 0.0, 6.2831853);
            set_rgb(cr, kQuickAccents[i], 1.0);
            cairo_fill(cr);
            if (sel) {
                cairo_arc(cr, ar.x + 16, ar.y + 16, 15.5, 0.0, 6.2831853);
                cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
                cairo_set_line_width(cr, 2.0);
                cairo_stroke(cr);
            }
            if (ar.y + ar.h > clip_top && ar.y < clip_bot) g_hits.push_back(ar);
        }
        y += 46;
        draw_ds_divider(cr, x, y, col_w, ui_txt);
        y += 6;

        char tint_buf[16];
        std::snprintf(tint_buf, sizeof(tint_buf), "%d / 16", cfg.tint);
        draw_ds_slider_row(cr, x, y, col_w,
                           "Насыщенность фона",
                           "Насколько сильно оттенок выбранной темы окрашивает панели Discord",
                           tint_buf, cfg.tint / 16.0f, ACT_SLIDER_TINT, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 14;

        // Строка шрифта
        const bool font_dirty = (cfg.font != g_startup_font);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 13.6);
        set_rgb(cr, ui_txt, 0.96);
        cairo_move_to(cr, x, y + 18);
        cairo_show_text(cr, "Шрифт интерфейса");
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 11.6);
        set_rgb(cr, ui_mut, 0.88);
        std::string fdesc = std::string("Текущий: ") + font_preset_label(cfg.font) + " (применяется после рестарта)";
        cairo_move_to(cr, x, y + 37);
        cairo_show_text(cr, fdesc.c_str());

        int bx = x + col_w;
        if (font_dirty) {
            bx -= 112;
            draw_ds_button(cr, {bx, y + 6, 112, 34, ACT_RESTART_DISCORD, 0}, "Перезапуск", true, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
            bx -= 8;
        }
        bx -= 76;
        draw_ds_button(cr, {bx, y + 6, 76, 34, ACT_PICK_FONT, 0}, "+.ttf", false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        bx -= 108;
        draw_ds_button(cr, {bx, y + 6, 100, 34, ACT_CYCLE_FONT, 0}, "Сменить", false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        y += 58;
        draw_ds_divider(cr, x, y, col_w, ui_txt);
        y += 18;

        draw_ds_button(cr, {x, y, 220, 36, ACT_RESET_OFF, 0}, "Стандартный Discord", false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        y += 48;
    } else if (g_active_tab == 1) {
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Обои под панелями",
                           "Показывает локальное изображение под полупрозрачными слоями Discord",
                           cfg.wallpaper, ACT_TOGGLE_WALLPAPER, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        char abuf[16];
        std::snprintf(abuf, sizeof(abuf), "%d%%", cfg.panel_alpha);
        draw_ds_slider_row(cr, x, y, col_w,
                           "Прозрачность панелей",
                           "Чем ниже значение, тем сильнее просвечивают обои",
                           abuf, (cfg.panel_alpha - 5) / 95.0f, ACT_SLIDER_PANEL_ALPHA, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        char dbuf[16];
        std::snprintf(dbuf, sizeof(dbuf), "%d%%", cfg.wallpaper_dim);
        draw_ds_slider_row(cr, x, y, col_w,
                           "Затемнение обоев",
                           "Повышает читаемость текста поверх ярких изображений",
                           dbuf, cfg.wallpaper_dim / 90.0f, ACT_SLIDER_WP_DIM, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Авто-акцент из обоев",
                           "Подбирает основной акцентный цвет по доминирующему тону картинки",
                           cfg.auto_accent, ACT_TOGGLE_AUTO_ACCENT, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 20;
        draw_ds_button(cr, {x, y, 196, 38, ACT_PICK_WALLPAPER, 0}, "Выбрать обои…", true, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        draw_ds_button(cr, {x + 208, y, 126, 38, ACT_RELOAD_WALLPAPER, 0}, "Обновить", false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        y += 58;

        std::string wp_path = resolve_wallpaper_path(cfg);
        std::string wp_name = "(файл не найден)";
        if (!wp_path.empty()) {
            size_t sl = wp_path.find_last_of('/');
            wp_name = (sl != std::string::npos) ? wp_path.substr(sl + 1) : wp_path;
        }
        rounded_rect(cr, x, y, col_w, 72, 10.0);
        set_rgb(cr, ui_card, 0.44);
        cairo_fill(cr);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 12.2);
        set_rgb(cr, ui_txt, 0.94);
        cairo_move_to(cr, x + 16, y + 27);
        std::string st = "Текущий файл: " + wp_name;
        cairo_show_text(cr, st.c_str());
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 11.2);
        set_rgb(cr, ui_mut, 0.88);
        cairo_move_to(cr, x + 16, y + 49);
        cairo_show_text(cr, "Путь по умолчанию: ~/.config/lss-ds/wallpaper.jpg (или из Classic)");
        y += 88;
    } else if (g_active_tab == 2) {
        draw_ds_section(cr, x, y, "ЧАСТИЦЫ ПОВЕРХ ОКНА (CLICK-THROUGH)", ui_mut);
        y += 22;
        const int fx_gap = 8;
        const int fx_w = (col_w - fx_gap * 4) / 5;
        for (int i = 0; i < 5; ++i) {
            HitRect fr{x + i * (fx_w + fx_gap), y, fx_w, 38, ACT_FX, i};
            const bool active = (cfg.fx == kFxBtns[i].id) || (i == 0 && cfg.fx.empty());
            draw_ds_button(cr, fr, kFxBtns[i].label, active, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        }
        y += 54;
        char op_buf[16];
        std::snprintf(op_buf, sizeof(op_buf), "%d%%", static_cast<int>(std::lround(cfg.fx_opacity * 100.0f)));
        draw_ds_slider_row(cr, x, y, col_w,
                           "Яркость эффектов",
                           "Прозрачность частиц в независимом Wayland-слое",
                           op_buf, (cfg.fx_opacity - 0.15f) / 0.85f, ACT_SLIDER_OPACITY, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 18;
        draw_ds_section(cr, x, y, "СТИЛЬ ФОНА", ui_mut);
        y += 22;
        const int bg_gap = 8;
        const int bg_w = (col_w - bg_gap * 3) / 4;
        for (int i = 0; i < 4; ++i) {
            HitRect br{x + i * (bg_w + bg_gap), y, bg_w, 38, ACT_BG_STYLE, i};
            const bool active = (cfg.bg_style == kBgBtns[i].id) || (i == 0 && cfg.bg_style.empty());
            draw_ds_button(cr, br, kBgBtns[i].label, active, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        }
        y += 54;
        draw_ds_divider(cr, x, y, col_w, ui_txt);
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Живое свечение",
                           "Мягкое переливающееся свечение по краям окна",
                           cfg.live_glow, ACT_TOGGLE_LIVE_GLOW, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Свет за курсором",
                           "Лёгкая подсветка области под указателем мыши",
                           cfg.cursor_light, ACT_TOGGLE_CURSOR_LIGHT, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 16;
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 11.4);
        set_rgb(cr, ui_mut, 0.86);
        cairo_move_to(cr, x, y + 12);
        cairo_show_text(cr, "100% кликов проходят насквозь в Discord — 0 мс задержки.");
        y += 28;
    } else if (g_active_tab == 3) {
        draw_ds_section(cr, x, y, "СКРЫТЬ ЛИШНИЕ ВКЛАДКИ И БЛОКИ", ui_mut);
        y += 18;
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть вкладку Nitro",
                           "Убирает пункт Nitro из списка личных сообщений",
                           cfg.hide_nitro, ACT_TOGGLE_HIDE_NITRO, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть Магазин",
                           "Убирает строку Магазина из бокового меню",
                           cfg.hide_shop, ACT_TOGGLE_HIDE_SHOP, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть Задания",
                           "Убирает раздел Заданий из списка ЛС",
                           cfg.hide_quests, ACT_TOGGLE_HIDE_QUESTS, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть «Друзья»",
                           "Скрывает строку «Друзья» в левом меню",
                           cfg.hide_friends, ACT_TOGGLE_HIDE_FRIENDS, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть «Активные контакты»",
                           "Полностью убирает колонку активности друзей справа",
                           cfg.hide_active_now, ACT_TOGGLE_HIDE_ACTIVE_NOW, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть «Запросы общения»",
                           "Убирает ссылку на запросы сообщений",
                           cfg.hide_message_requests, ACT_TOGGLE_HIDE_MSG_REQ, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        draw_ds_toggle_row(cr, x, y, col_w, "Скрыть «Подарки» в чате",
                           "Убирает кнопку подарка в поле ввода сообщения",
                           cfg.hide_gift_button, ACT_TOGGLE_HIDE_GIFT, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 16;
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 11.4);
        set_rgb(cr, gpui_hide_supported() ? ui_acc : ui_mut, 0.92);
        cairo_move_to(cr, x, y + 12);
        cairo_show_text(cr, gpui_hide_supported()
            ? "Переключение мгновенное — без перезапуска и без изменения файлов Discord."
            : "Функция скрытия вкладок недоступна на этой сборке Discord.");
        y += 28;
    } else {
        const bool in_settings_mode = (cfg.ui_mode == "settings") && gpui_hook_active();
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Вкладка «by wess_on» в Настройках",
                           "Если выключить — появится компактная плавающая пилюля (резервный режим)",
                           in_settings_mode, ACT_TOGGLE_UI_MODE, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 8;
        draw_ds_toggle_row(cr, x, y, col_w,
                           "Расписание день / ночь",
                           "Автоматически переключает выбранные пресеты по времени суток",
                           cfg.schedule_enabled, ACT_TOGGLE_SCHEDULE, ui_card, ui_acc, ui_txt, ui_mut, clip_top, clip_bot);
        y += 14;
        char buf[64];
        const int bw = std::min(190, (col_w - 12) / 2);
        std::snprintf(buf, sizeof(buf), "День: %02d:00", cfg.day_start);
        draw_ds_button(cr, {x, y, bw, 34, ACT_CYCLE_DAY_START, 0}, buf, false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        draw_ds_button(cr, {x + bw + 12, y, bw, 34, ACT_CYCLE_DAY_PRESET, 0}, preset_label_by_id(cfg.day_preset), false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        y += 44;
        std::snprintf(buf, sizeof(buf), "Ночь: %02d:00", cfg.night_start);
        draw_ds_button(cr, {x, y, bw, 34, ACT_CYCLE_NIGHT_START, 0}, buf, false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        draw_ds_button(cr, {x + bw + 12, y, bw, 34, ACT_CYCLE_NIGHT_PRESET, 0}, preset_label_by_id(cfg.night_preset), false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        y += 50;
        draw_ds_divider(cr, x, y, col_w, ui_txt);
        y += 16;

        draw_ds_section(cr, x, y, "СОХРАНЁННЫЕ ПРОФИЛИ", ui_mut);
        y += 22;
        char slot_lbl[24];
        std::snprintf(slot_lbl, sizeof(slot_lbl), "Слот %d", g_profile_slot);
        draw_ds_button(cr, {x, y, 100, 36, ACT_CYCLE_SLOT, 0}, slot_lbl, false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        draw_ds_button(cr, {x + 112, y, 130, 36, ACT_SAVE_PROFILE, 0}, "Сохранить", true, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        draw_ds_button(cr, {x + 254, y, 130, 36, ACT_LOAD_PROFILE, 0}, "Загрузить", false, ui_card, ui_acc, ui_txt, clip_top, clip_bot);
        y += 56;

        if (!g_status_toast.empty() && g_toast_ticks > 0) {
            --g_toast_ticks;
            rounded_rect(cr, x, y, 280, 34, 8.0);
            set_rgb(cr, ui_acc, 0.24);
            cairo_fill_preserve(cr);
            set_rgb(cr, ui_acc, 0.72);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
            draw_text_centered(cr, g_status_toast.c_str(), x, y, 280, 34, 12.0, ui_txt, 0.96);
            y += 46;
        }
    }

    // Неотключаемый подвал страницы
    y += 12;
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11.0);
    set_rgb(cr, ui_mut, 0.75);
    cairo_move_to(cr, x, y + 12);
    draw_brand_label(cr, BrandLabel::Footer);
    y += 32;

    const int content_h = (y + g_settings_scroll) - (body_top + 1);
    const int view_h = std::max(1, ph - body_top - 1);
    g_settings_max_scroll = std::max(0, content_h - view_h);
    if (g_settings_scroll > g_settings_max_scroll) g_settings_scroll = g_settings_max_scroll;

    cairo_restore(cr);

    // Аккуратный скроллбар справа при переполнении
    if (g_settings_max_scroll > 0) {
        const double ratio = static_cast<double>(view_h) / static_cast<double>(content_h);
        const double thumb_h = std::max(36.0, view_h * ratio);
        const double t = static_cast<double>(g_settings_scroll) / static_cast<double>(g_settings_max_scroll);
        const double thumb_y = body_top + 4.0 + (view_h - 8.0 - thumb_h) * t;
        rounded_rect(cr, pw - 9.0, thumb_y, 4.5, thumb_h, 2.25);
        set_rgb(cr, ui_mut, 0.45);
        cairo_fill(cr);
    }
}

void render_and_commit() {
    if (!g_sub_surface_wl || !g_subsurface || !g_shm) return;

    if (!g_cfg_cached) {
        g_cached_cfg = get_current_config();
        g_cfg_cached = true;
    }
    if (!g_startup_font_set) {
        g_startup_font = g_cached_cfg.font.empty() ? "discord" : g_cached_cfg.font;
        g_startup_font_set = true;
    }
    const NativeConfig& cfg = g_cached_cfg;
    gpui_set_native_tab_enabled(cfg.ui_mode == "settings");

    // Если Настройки закрылись, автоматически выходим из встроенной вкладки
    if (g_native_tab_open && !gpui_is_settings_open()) {
        g_native_tab_open = false;
        g_panel_open = false;
        g_embedded_active = false;
        gpui_set_native_tab_open(false);
    }

    render_tab_row();

    // В режиме «В Настройках» прячем висящую пилюлю за пределами экрана Настроек
    // (а также когда активна нативная вкладка «by wess_on» в сайдбаре).
    if (!should_show_subsurface(cfg)) {
        if (g_sub_visible) {
            wl_surface_attach(g_sub_surface_wl, nullptr, 0, 0);
            wl_surface_commit(g_sub_surface_wl);
            if (g_display) wl_display_flush(g_display);
            g_sub_visible = false;
            g_pointer_on_sub = false;
            g_embedded_active = false;
            g_panel_ox = 0;
            g_panel_oy = 0;
            g_hits.clear();
        }
        return;
    }
    g_sub_visible = true;
    const ThemePalette& pal = cfg.palette;
    const Rgb ui_bg = cfg.enabled ? pal.surface : Rgb{0x1e, 0x1f, 0x22};
    const Rgb ui_card = cfg.enabled ? pal.elevated : Rgb{0x2b, 0x2d, 0x31};
    const Rgb ui_acc = cfg.enabled ? pal.accent : Rgb{0x58, 0x65, 0xf2};
    const Rgb ui_txt = cfg.enabled ? pal.text : Rgb{0xf2, 0xf3, 0xf5};
    const Rgb ui_mut = cfg.enabled ? pal.muted : Rgb{0x94, 0x9b, 0xa4};

    const bool use_embedded = (g_native_tab_open && gpui_is_settings_open());
    EmbeddedGeom eg;
    ShmBuf* sb = nullptr;
    if (use_embedded) {
        eg = compute_embedded_geom();
        g_embedded_active = true;
        g_embedded_x = eg.x;
        g_panel_pos_x = eg.x;
        g_panel_pos_y = eg.y;
        g_panel_ox = eg.ox;
        g_panel_oy = eg.oy;
        sb = acquire_buf_wh(g_panel_bufs, eg.w, eg.h);
    } else {
        g_embedded_active = false;
        g_panel_ox = 0;
        g_panel_oy = 0;
        sb = acquire_buf(g_panel_open);
    }
    if (!sb) return;

    std::memset(sb->data, 0, sb->size);
    cairo_surface_t* cs = cairo_image_surface_create_for_data(
        sb->data, CAIRO_FORMAT_ARGB32, sb->w, sb->h, sb->stride);
    cairo_t* cr = cairo_create(cs);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);

    g_hits.clear();

    if (use_embedded) {
        render_settings_page(cr, cfg, eg.w, eg.h, ui_bg, ui_card, ui_acc, ui_txt, ui_mut);
    } else if (!g_panel_open) {
        bool hovered = g_pointer_on_sub;
        rounded_rect(cr, 1.0, 1.0, kPillW - 2.0, kPillH - 2.0, 13.0);
        set_rgb(cr, hovered ? ui_card : ui_bg, 0.94);
        cairo_fill_preserve(cr);
        set_rgb(cr, ui_acc, hovered ? 0.88 : 0.48);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);

        cairo_arc(cr, 14.0, kPillH * 0.5, 4.0, 0.0, 6.2831853);
        set_rgb(cr, cfg.enabled ? ui_acc : ui_mut, 1.0);
        cairo_fill(cr);

        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 11.5);
        set_rgb(cr, ui_txt, 0.96);
        cairo_move_to(cr, 24.0, 18.0);
        draw_brand_label(cr, BrandLabel::Compact);

        cairo_move_to(cr, kPillW - 16.0, 12.0);
        cairo_line_to(cr, kPillW - 12.0, 16.5);
        cairo_line_to(cr, kPillW - 8.0, 12.0);
        set_rgb(cr, ui_mut, 0.9);
        cairo_set_line_width(cr, 1.6);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_stroke(cr);

        g_hits.push_back({0, 0, kPillW, kPillH, ACT_TOGGLE_PANEL, 0});
    } else {
        rounded_rect(cr, 1.0, 1.0, kPanelW - 2.0, kPanelH - 2.0, 14.0);
        set_rgb(cr, ui_bg, (cfg.wallpaper && cfg.enabled) ? 0.88 : 0.96);
        cairo_fill_preserve(cr);
        set_rgb(cr, ui_acc, 0.42);
        cairo_set_line_width(cr, 1.3);
        cairo_stroke(cr);

        // Шапка
        cairo_arc(cr, 20.0, 23.0, 5.0, 0.0, 6.2831853);
        set_rgb(cr, ui_acc, 1.0);
        cairo_fill(cr);

        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 14.0);
        set_rgb(cr, ui_txt, 1.0);
        cairo_move_to(cr, 32.0, 28.0);
        draw_brand_label(cr, BrandLabel::Compact);

        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 10.0);
        set_rgb(cr, ui_mut, 0.88);
        cairo_move_to(cr, 96.0, 27.5);
        draw_brand_label(cr, BrandLabel::Shortcut);

        HitRect close_r{kPanelW - 34, 10, 24, 24, ACT_TOGGLE_PANEL, 0};
        bool close_hov = g_pointer_on_sub && close_r.contains(g_mouse_x, g_mouse_y);
        rounded_rect(cr, close_r.x, close_r.y, close_r.w, close_r.h, 7.0);
        set_rgb(cr, ui_card, close_hov ? 1.0 : 0.6);
        cairo_fill(cr);
        set_rgb(cr, ui_txt, 0.9);
        cairo_set_line_width(cr, 1.7);
        cairo_move_to(cr, close_r.x + 7, close_r.y + 7);
        cairo_line_to(cr, close_r.x + 17, close_r.y + 17);
        cairo_move_to(cr, close_r.x + 17, close_r.y + 7);
        cairo_line_to(cr, close_r.x + 7, close_r.y + 17);
        cairo_stroke(cr);
        g_hits.push_back(close_r);

        const int tab_gap = 2;
        const int tab_w = (kPanelW - 28 - tab_gap * 5) / 6;
        for (int i = 0; i < 6; ++i) {
            HitRect tr{14 + i * (tab_w + tab_gap), 44, tab_w, 28, ACT_TAB, i};
            bool active = (g_active_tab == i);
            bool hov = g_pointer_on_sub && tr.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, tr.x, tr.y, tr.w, tr.h, 8.0);
            set_rgb(cr, active ? ui_acc : ui_card, active ? 0.92 : (hov ? 0.95 : 0.62));
            cairo_fill(cr);
            draw_text_centered(cr, kTabNames[i], tr.x, tr.y, tr.w, tr.h, 8.6,
                               active ? Rgb{255, 255, 255} : ui_txt, active ? 1.0 : 0.88);
            g_hits.push_back(tr);
        }

        if (g_active_tab == 5) {
            int y = 86;
            draw_plugins(cr,14,y,kPanelW-28,80,kPanelH,ui_card,ui_acc,ui_txt,ui_mut);
        } else if (g_active_tab == 0) {
            // === ВКЛАДКА «СТИЛЬ» ===
            draw_toggle_row(cr, {14, 82, kPanelW - 28, 34, ACT_TOGGLE_ENABLE, 0},
                            cfg.enabled ? "Кастомная тема: ВКЛ" : "Кастомная тема: ВЫКЛ",
                            cfg.enabled, ui_card, ui_acc, ui_txt, ui_mut);

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.5);
            set_rgb(cr, ui_mut, 0.9);
            cairo_move_to(cr, 16.0, 134.0);
            cairo_show_text(cr, "СТИЛИ ИЗ CLASSIC (ПАЛИТРА + FX)");

            const auto& presets = builtin_presets();
            const int col_w = (kPanelW - 28 - 8) / 2;
            const int card_h = 40;
            for (size_t i = 0; i < presets.size() && i < 8; ++i) {
                int col = static_cast<int>(i % 2);
                int row = static_cast<int>(i / 2);
                int cx = 14 + col * (col_w + 8);
                int cy = 142 + row * (card_h + 7);
                HitRect hr{cx, cy, col_w, card_h, ACT_PRESET, static_cast<int>(i)};

                bool active = cfg.enabled && (cfg.preset == presets[i].id);
                bool hov = g_pointer_on_sub && hr.contains(g_mouse_x, g_mouse_y);

                rounded_rect(cr, cx, cy, col_w, card_h, 9.0);
                set_rgb(cr, presets[i].surface, hov ? 1.0 : 0.92);
                cairo_fill_preserve(cr);
                set_rgb(cr, active ? presets[i].accent : ui_txt, active ? 0.98 : (hov ? 0.35 : 0.12));
                cairo_set_line_width(cr, active ? 2.0 : 1.0);
                cairo_stroke(cr);

                cairo_arc(cr, cx + 16, cy + 20, 5.5, 0.0, 6.2831853);
                set_rgb(cr, presets[i].accent, 1.0);
                cairo_fill(cr);

                cairo_arc(cr, cx + 28, cy + 20, 3.8, 0.0, 6.2831853);
                set_rgb(cr, presets[i].elevated, 1.0);
                cairo_fill(cr);

                cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
                cairo_set_font_size(cr, 11.4);
                set_rgb(cr, presets[i].text, 0.96);
                cairo_move_to(cr, cx + 38, cy + 24);
                cairo_show_text(cr, presets[i].name.c_str());

                g_hits.push_back(hr);
            }

            int ay = 342;
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.5);
            set_rgb(cr, ui_mut, 0.9);
            cairo_move_to(cr, 16.0, ay);
            cairo_show_text(cr, "БЫСТРЫЙ АКЦЕНТ");

            for (int i = 0; i < 8; ++i) {
                int cx = 16 + i * 35;
                int cy = ay + 9;
                HitRect ar{cx, cy, 26, 26, ACT_ACCENT, i};
                bool hov = g_pointer_on_sub && ar.contains(g_mouse_x, g_mouse_y);
                bool sel = cfg.enabled &&
                           cfg.palette.accent.r == kQuickAccents[i].r &&
                           cfg.palette.accent.g == kQuickAccents[i].g &&
                           cfg.palette.accent.b == kQuickAccents[i].b;
                cairo_arc(cr, cx + 13, cy + 13, hov ? 11.5 : 10.0, 0.0, 6.2831853);
                set_rgb(cr, kQuickAccents[i], 1.0);
                cairo_fill(cr);
                if (sel) {
                    cairo_arc(cr, cx + 13, cy + 13, 12.5, 0.0, 6.2831853);
                    cairo_set_source_rgba(cr, 1, 1, 1, 0.95);
                    cairo_set_line_width(cr, 1.8);
                    cairo_stroke(cr);
                }
                g_hits.push_back(ar);
            }

            char tint_buf[16];
            std::snprintf(tint_buf, sizeof(tint_buf), "%d / 16", cfg.tint);
            draw_slider_row(cr, {14, 392, kPanelW - 28, 36, ACT_SLIDER_TINT, 0},
                            "НАСЫЩЕННОСТЬ ФОНА", tint_buf,
                            cfg.tint / 16.0f, ui_card, ui_acc, ui_txt, ui_mut);

            // Селектор нативного шрифта + загрузка своего .ttf + кнопка мгновенного перезапуска
            bool font_dirty = (cfg.font != g_startup_font);
            const int fnt_w = font_dirty ? 156 : 228;
            HitRect fnt_r{14, 434, fnt_w, 34, ACT_CYCLE_FONT, 0};
            bool fnt_hov = g_pointer_on_sub && fnt_r.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, fnt_r.x, fnt_r.y, fnt_r.w, fnt_r.h, 8.0);
            set_rgb(cr, ui_card, fnt_hov ? 1.0 : 0.78);
            cairo_fill_preserve(cr);
            set_rgb(cr, font_dirty ? ui_acc : ui_txt, font_dirty ? 0.90 : (fnt_hov ? 0.22 : 0.10));
            cairo_set_line_width(cr, font_dirty ? 1.4 : 1.0);
            cairo_stroke(cr);
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.0);
            set_rgb(cr, ui_mut, 0.92);
            cairo_move_to(cr, fnt_r.x + 8, fnt_r.y + 21);
            cairo_show_text(cr, font_dirty ? "" : "Шрифт:");
            const char* flbl = font_preset_label(cfg.font);
            cairo_text_extents_t fext;
            cairo_text_extents(cr, flbl, &fext);
            set_rgb(cr, ui_acc, 0.98);
            if (font_dirty) {
                draw_text_centered(cr, flbl, fnt_r.x, fnt_r.y, fnt_r.w, fnt_r.h, 10.1, ui_acc, 0.98);
            } else {
                cairo_move_to(cr, fnt_r.x + fnt_r.w - fext.width - 10, fnt_r.y + 21);
                cairo_show_text(cr, flbl);
            }
            g_hits.push_back(fnt_r);

            HitRect pkf_r{14 + fnt_w + 6, 434, 54, 34, ACT_PICK_FONT, 0};
            bool pkf_hov = g_pointer_on_sub && pkf_r.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, pkf_r.x, pkf_r.y, pkf_r.w, pkf_r.h, 8.0);
            set_rgb(cr, ui_card, pkf_hov ? 1.0 : 0.78);
            cairo_fill_preserve(cr);
            set_rgb(cr, ui_acc, pkf_hov ? 0.90 : 0.45);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
            draw_text_centered(cr, "+.ttf", pkf_r.x, pkf_r.y, pkf_r.w, pkf_r.h, 10.0, ui_txt, 0.95);
            g_hits.push_back(pkf_r);

            if (font_dirty) {
                HitRect rs_r{236, 434, 66, 34, ACT_RESTART_DISCORD, 0};
                bool rs_hov = g_pointer_on_sub && rs_r.contains(g_mouse_x, g_mouse_y);
                rounded_rect(cr, rs_r.x, rs_r.y, rs_r.w, rs_r.h, 8.0);
                set_rgb(cr, ui_acc, rs_hov ? 1.0 : 0.88);
                cairo_fill(cr);
                draw_text_centered(cr, "Рестарт", rs_r.x, rs_r.y, rs_r.w, rs_r.h, 9.8, {255, 255, 255}, 0.98);
                g_hits.push_back(rs_r);
            }

            HitRect rst_r{14, 476, kPanelW - 28, 36, ACT_RESET_OFF, 0};
            bool rst_hov = g_pointer_on_sub && rst_r.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, rst_r.x, rst_r.y, rst_r.w, rst_r.h, 9.0);
            set_rgb(cr, ui_card, rst_hov ? 1.0 : 0.72);
            cairo_fill_preserve(cr);
            set_rgb(cr, ui_txt, rst_hov ? 0.25 : 0.10);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
            draw_text_centered(cr, "Стандартный Discord", rst_r.x, rst_r.y, rst_r.w, rst_r.h, 11.4, ui_txt, 0.92);
            g_hits.push_back(rst_r);
        } else if (g_active_tab == 1) {
            // === ВКЛАДКА «ФОН / ОБОИ» ===
            draw_toggle_row(cr, {14, 86, kPanelW - 28, 38, ACT_TOGGLE_WALLPAPER, 0},
                            "Обои под панелями", cfg.wallpaper,
                            ui_card, ui_acc, ui_txt, ui_mut);

            char abuf[16];
            std::snprintf(abuf, sizeof(abuf), "%d%%", cfg.panel_alpha);
            draw_slider_row(cr, {14, 140, kPanelW - 28, 38, ACT_SLIDER_PANEL_ALPHA, 0},
                            "ПРОЗРАЧНОСТЬ ПАНЕЛЕЙ", abuf,
                            (cfg.panel_alpha - 5) / 95.0f, ui_card, ui_acc, ui_txt, ui_mut);

            char dbuf[16];
            std::snprintf(dbuf, sizeof(dbuf), "%d%%", cfg.wallpaper_dim);
            draw_slider_row(cr, {14, 192, kPanelW - 28, 38, ACT_SLIDER_WP_DIM, 0},
                            "ЗАТЕМНЕНИЕ ОБОЕВ", dbuf,
                            cfg.wallpaper_dim / 90.0f, ui_card, ui_acc, ui_txt, ui_mut);

            draw_toggle_row(cr, {14, 244, kPanelW - 28, 38, ACT_TOGGLE_AUTO_ACCENT, 0},
                            "Авто-акцент из обоев", cfg.auto_accent,
                            ui_card, ui_acc, ui_txt, ui_mut);

            HitRect pkw_r{14, 296, 178, 36, ACT_PICK_WALLPAPER, 0};
            bool pkw_hov = g_pointer_on_sub && pkw_r.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, pkw_r.x, pkw_r.y, pkw_r.w, pkw_r.h, 9.0);
            set_rgb(cr, ui_acc, pkw_hov ? 1.0 : 0.86);
            cairo_fill(cr);
            draw_text_centered(cr, "Выбрать обои…",
                               pkw_r.x, pkw_r.y, pkw_r.w, pkw_r.h, 10.8, {255, 255, 255}, 0.98);
            g_hits.push_back(pkw_r);

            HitRect rel_r{198, 296, 104, 36, ACT_RELOAD_WALLPAPER, 0};
            bool rel_hov = g_pointer_on_sub && rel_r.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, rel_r.x, rel_r.y, rel_r.w, rel_r.h, 9.0);
            set_rgb(cr, ui_card, rel_hov ? 1.0 : 0.80);
            cairo_fill_preserve(cr);
            set_rgb(cr, ui_txt, 0.16);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
            draw_text_centered(cr, "Обновить",
                               rel_r.x, rel_r.y, rel_r.w, rel_r.h, 10.6, ui_txt, 0.95);
            g_hits.push_back(rel_r);

            // Информация о текущем файле обоев
            rounded_rect(cr, 14, 348, kPanelW - 28, 108, 10.0);
            set_rgb(cr, ui_card, 0.48);
            cairo_fill(cr);

            std::string wp_path = resolve_wallpaper_path(cfg);
            std::string wp_name = "(файл не найден)";
            if (!wp_path.empty()) {
                size_t sl = wp_path.find_last_of('/');
                wp_name = (sl != std::string::npos) ? wp_path.substr(sl + 1) : wp_path;
            }
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.8);
            set_rgb(cr, ui_txt, 0.94);
            cairo_move_to(cr, 26, 372);
            std::string st = "Файл: " + wp_name;
            cairo_show_text(cr, st.c_str());

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 10.0);
            set_rgb(cr, ui_mut, 0.88);
            cairo_move_to(cr, 26, 394);
            cairo_show_text(cr, "Положи свой JPEG или PNG в:");
            cairo_move_to(cr, 26, 412);
            cairo_show_text(cr, "~/.config/lss-ds/wallpaper.jpg");
            cairo_move_to(cr, 26, 434);
            cairo_show_text(cr, "По умолчанию берётся из Classic.");
        } else if (g_active_tab == 2) {
            // === ВКЛАДКА «ЭФФЕКТЫ» ===
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.5);
            set_rgb(cr, ui_mut, 0.9);
            cairo_move_to(cr, 16.0, 96.0);
            cairo_show_text(cr, "ЧАСТИЦЫ (CLICK-THROUGH)");

            const int fx_gap = 5;
            const int fx_w = (kPanelW - 28 - fx_gap * 4) / 5;
            for (int i = 0; i < 5; ++i) {
                HitRect fr{14 + i * (fx_w + fx_gap), 106, fx_w, 34, ACT_FX, i};
                bool active = (cfg.fx == kFxBtns[i].id) || (i == 0 && cfg.fx.empty());
                bool hov = g_pointer_on_sub && fr.contains(g_mouse_x, g_mouse_y);
                rounded_rect(cr, fr.x, fr.y, fr.w, fr.h, 8.0);
                set_rgb(cr, active ? ui_acc : ui_card, active ? 0.92 : (hov ? 0.95 : 0.72));
                cairo_fill_preserve(cr);
                set_rgb(cr, active ? ui_acc : ui_txt, active ? 1.0 : (hov ? 0.25 : 0.10));
                cairo_set_line_width(cr, 1.0);
                cairo_stroke(cr);
                draw_text_centered(cr, kFxBtns[i].label, fr.x, fr.y, fr.w, fr.h, 9.8,
                                   active ? Rgb{255, 255, 255} : ui_txt, 0.96);
                g_hits.push_back(fr);
            }

            char op_buf[16];
            std::snprintf(op_buf, sizeof(op_buf), "%d%%", static_cast<int>(std::lround(cfg.fx_opacity * 100.0f)));
            draw_slider_row(cr, {14, 158, kPanelW - 28, 36, ACT_SLIDER_OPACITY, 0},
                            "ЯРКОСТЬ ЭФФЕКТОВ", op_buf,
                            (cfg.fx_opacity - 0.15f) / 0.85f, ui_card, ui_acc, ui_txt, ui_mut);

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.5);
            set_rgb(cr, ui_mut, 0.9);
            cairo_move_to(cr, 16.0, 218.0);
            cairo_show_text(cr, "СТИЛЬ ФОНА");

            const int bg_gap = 6;
            const int bg_w = (kPanelW - 28 - bg_gap * 3) / 4;
            for (int i = 0; i < 4; ++i) {
                HitRect br{14 + i * (bg_w + bg_gap), 228, bg_w, 34, ACT_BG_STYLE, i};
                bool active = (cfg.bg_style == kBgBtns[i].id) || (i == 0 && cfg.bg_style.empty());
                bool hov = g_pointer_on_sub && br.contains(g_mouse_x, g_mouse_y);
                rounded_rect(cr, br.x, br.y, br.w, br.h, 8.0);
                set_rgb(cr, active ? ui_acc : ui_card, active ? 0.92 : (hov ? 0.95 : 0.72));
                cairo_fill_preserve(cr);
                set_rgb(cr, active ? ui_acc : ui_txt, active ? 1.0 : (hov ? 0.25 : 0.10));
                cairo_set_line_width(cr, 1.0);
                cairo_stroke(cr);
                draw_text_centered(cr, kBgBtns[i].label, br.x, br.y, br.w, br.h, 10.6,
                                   active ? Rgb{255, 255, 255} : ui_txt, 0.96);
                g_hits.push_back(br);
            }

            draw_toggle_row(cr, {14, 282, kPanelW - 28, 38, ACT_TOGGLE_LIVE_GLOW, 0},
                            "Живое свечение", cfg.live_glow, ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 330, kPanelW - 28, 38, ACT_TOGGLE_CURSOR_LIGHT, 0},
                            "Свет за курсором", cfg.cursor_light, ui_card, ui_acc, ui_txt, ui_mut);

            rounded_rect(cr, 14, 396, kPanelW - 28, 72, 10.0);
            set_rgb(cr, ui_card, 0.45);
            cairo_fill(cr);
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 10.2);
            set_rgb(cr, ui_mut, 0.88);
            cairo_move_to(cr, 26, 419);
            cairo_show_text(cr, "Эффекты работают в отдельном");
            cairo_move_to(cr, 26, 435);
            cairo_show_text(cr, "Wayland-слое: 100% кликов проходят");
            cairo_move_to(cr, 26, 451);
            cairo_show_text(cr, "насквозь в Discord, 0 мс задержки.");
        } else if (g_active_tab == 3) {
            // === ВКЛАДКА «ЛИШНЕЕ» (скрытие вкладок через GPUI Display::None) ===
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.3);
            set_rgb(cr, ui_mut, 0.9);
            cairo_move_to(cr, 16.0, 96.0);
            cairo_show_text(cr, "СКРЫТЬ ЛИШНИЕ ВКЛАДКИ И БЛОКИ");

            draw_toggle_row(cr, {14, 102, kPanelW - 28, 34, ACT_TOGGLE_HIDE_NITRO, 0},
                            "Скрыть вкладку Nitro", cfg.hide_nitro,
                            ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 141, kPanelW - 28, 34, ACT_TOGGLE_HIDE_SHOP, 0},
                            "Скрыть Магазин", cfg.hide_shop,
                            ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 180, kPanelW - 28, 34, ACT_TOGGLE_HIDE_QUESTS, 0},
                            "Скрыть Задания", cfg.hide_quests,
                            ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 219, kPanelW - 28, 34, ACT_TOGGLE_HIDE_FRIENDS, 0},
                            "Скрыть «Друзья»", cfg.hide_friends,
                            ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 258, kPanelW - 28, 34, ACT_TOGGLE_HIDE_ACTIVE_NOW, 0},
                            "Скрыть «Активные» (в Друзьях)", cfg.hide_active_now,
                            ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 297, kPanelW - 28, 34, ACT_TOGGLE_HIDE_MSG_REQ, 0},
                            "Скрыть «Запросы общения»", cfg.hide_message_requests,
                            ui_card, ui_acc, ui_txt, ui_mut);
            draw_toggle_row(cr, {14, 336, kPanelW - 28, 34, ACT_TOGGLE_HIDE_GIFT, 0},
                            "Скрыть «Подарки» в чате", cfg.hide_gift_button,
                            ui_card, ui_acc, ui_txt, ui_mut);

            const bool hook_ok = gpui_hook_active();
            const bool hide_ok = gpui_hide_supported();
            rounded_rect(cr, 14, 384, kPanelW - 28, 92, 10.0);
            set_rgb(cr, ui_card, 0.48);
            cairo_fill(cr);

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.4);
            set_rgb(cr, hide_ok ? ui_acc : ui_mut, 0.96);
            cairo_move_to(cr, 26, 407);
            cairo_show_text(cr, hide_ok
                ? "GPUI Display::None: активен"
                : (hook_ok ? "Хук активен, но смещение не найдено" : "GPUI-хук недоступен"));

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 9.6);
            set_rgb(cr, ui_mut, 0.90);
            cairo_move_to(cr, 26, 427);
            cairo_show_text(cr, "Переключение работает на лету —");
            cairo_move_to(cr, 26, 443);
            cairo_show_text(cr, "без рестарта Discord и без правки");
            cairo_move_to(cr, 26, 459);
            cairo_show_text(cr, "файлов на диске.");
        } else {
            // === ВКЛАДКА «ЕЩЁ» (Режим меню + Расписание + Профили) ===
            {
                const bool in_settings_mode = (cfg.ui_mode == "settings") && gpui_hook_active();
                const char* mode_lbl = in_settings_mode
                    ? "Меню: В Настройках"
                    : (gpui_hook_active() ? "Меню: Плавающая" : "Меню: Плавающая (резерв)");
                draw_toggle_row(cr, {14, 84, kPanelW - 28, 36, ACT_TOGGLE_UI_MODE, 0},
                                mode_lbl, in_settings_mode,
                                ui_card, ui_acc, ui_txt, ui_mut);
            }

            draw_toggle_row(cr, {14, 132, kPanelW - 28, 36, ACT_TOGGLE_SCHEDULE, 0},
                            "Расписание день / ночь", cfg.schedule_enabled,
                            ui_card, ui_acc, ui_txt, ui_mut);

            char buf[64];
            std::snprintf(buf, sizeof(buf), "День: %02d:00", cfg.day_start);
            HitRect ds{14, 178, 138, 34, ACT_CYCLE_DAY_START, 0};
            rounded_rect(cr, ds.x, ds.y, ds.w, ds.h, 8.0);
            set_rgb(cr, ui_card, 0.82);
            cairo_fill(cr);
            draw_text_centered(cr, buf, ds.x, ds.y, ds.w, ds.h, 10.6, ui_txt, 0.94);
            g_hits.push_back(ds);

            HitRect dp{164, 178, 138, 34, ACT_CYCLE_DAY_PRESET, 0};
            rounded_rect(cr, dp.x, dp.y, dp.w, dp.h, 8.0);
            set_rgb(cr, ui_card, 0.82);
            cairo_fill(cr);
            draw_text_centered(cr, preset_label_by_id(cfg.day_preset), dp.x, dp.y, dp.w, dp.h, 10.6, ui_acc, 0.98);
            g_hits.push_back(dp);

            std::snprintf(buf, sizeof(buf), "Ночь: %02d:00", cfg.night_start);
            HitRect ns{14, 218, 138, 34, ACT_CYCLE_NIGHT_START, 0};
            rounded_rect(cr, ns.x, ns.y, ns.w, ns.h, 8.0);
            set_rgb(cr, ui_card, 0.82);
            cairo_fill(cr);
            draw_text_centered(cr, buf, ns.x, ns.y, ns.w, ns.h, 10.6, ui_txt, 0.94);
            g_hits.push_back(ns);

            HitRect np{164, 218, 138, 34, ACT_CYCLE_NIGHT_PRESET, 0};
            rounded_rect(cr, np.x, np.y, np.w, np.h, 8.0);
            set_rgb(cr, ui_card, 0.82);
            cairo_fill(cr);
            draw_text_centered(cr, preset_label_by_id(cfg.night_preset), np.x, np.y, np.w, np.h, 10.6, ui_acc, 0.98);
            g_hits.push_back(np);

            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, 10.2);
            set_rgb(cr, ui_mut, 0.9);
            cairo_move_to(cr, 16.0, 276.0);
            cairo_show_text(cr, "СОХРАНЁННЫЕ ПРОФИЛИ");

            char slot_lbl[24];
            std::snprintf(slot_lbl, sizeof(slot_lbl), "Слот %d", g_profile_slot);
            HitRect sl{14, 286, 72, 36, ACT_CYCLE_SLOT, 0};
            rounded_rect(cr, sl.x, sl.y, sl.w, sl.h, 9.0);
            set_rgb(cr, ui_card, 0.88);
            cairo_fill_preserve(cr);
            set_rgb(cr, ui_acc, 0.65);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
            draw_text_centered(cr, slot_lbl, sl.x, sl.y, sl.w, sl.h, 10.8, ui_acc, 0.98);
            g_hits.push_back(sl);

            HitRect sv{94, 286, 102, 36, ACT_SAVE_PROFILE, 0};
            bool sv_hov = g_pointer_on_sub && sv.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, sv.x, sv.y, sv.w, sv.h, 9.0);
            set_rgb(cr, ui_acc, sv_hov ? 1.0 : 0.85);
            cairo_fill(cr);
            draw_text_centered(cr, "Сохранить", sv.x, sv.y, sv.w, sv.h, 10.8, {255, 255, 255}, 0.98);
            g_hits.push_back(sv);

            HitRect ld{204, 286, 98, 36, ACT_LOAD_PROFILE, 0};
            bool ld_hov = g_pointer_on_sub && ld.contains(g_mouse_x, g_mouse_y);
            rounded_rect(cr, ld.x, ld.y, ld.w, ld.h, 9.0);
            set_rgb(cr, ui_card, ld_hov ? 1.0 : 0.82);
            cairo_fill_preserve(cr);
            set_rgb(cr, ui_txt, 0.14);
            cairo_set_line_width(cr, 1.0);
            cairo_stroke(cr);
            draw_text_centered(cr, "Загрузить", ld.x, ld.y, ld.w, ld.h, 10.8, ui_txt, 0.94);
            g_hits.push_back(ld);

            rounded_rect(cr, 14, 342, kPanelW - 28, 66, 10.0);
            set_rgb(cr, ui_card, 0.45);
            cairo_fill(cr);
            cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 9.8);
            set_rgb(cr, ui_mut, 0.88);
            cairo_move_to(cr, 24, 362);
            draw_brand_label(cr, BrandLabel::Credit);
            cairo_move_to(cr, 24, 379);
            cairo_show_text(cr, "ManaTheme Native • нативное оформление");
            cairo_move_to(cr, 24, 396);
            cairo_show_text(cr, "Хоткей: F8 / Ctrl+Shift+L (всегда)");

            if (!g_status_toast.empty() && g_toast_ticks > 0) {
                --g_toast_ticks;
                rounded_rect(cr, 14, 424, kPanelW - 28, 34, 8.0);
                set_rgb(cr, ui_acc, 0.28);
                cairo_fill_preserve(cr);
                set_rgb(cr, ui_acc, 0.70);
                cairo_set_line_width(cr, 1.0);
                cairo_stroke(cr);
                draw_text_centered(cr, g_status_toast.c_str(), 14, 424, kPanelW - 28, 34, 10.8, ui_txt, 0.96);
            }
        }
    }

    cairo_destroy(cr);
    cairo_surface_destroy(cs);

    update_subsurface_position();
    sb->busy = true;
    wl_surface_attach(g_sub_surface_wl, sb->buf, 0, 0);
    wl_surface_damage_buffer(g_sub_surface_wl, 0, 0, sb->w, sb->h);
    wl_surface_commit(g_sub_surface_wl);
    if (g_display) wl_display_flush(g_display);
}

void try_create_subsurface() {
    if (g_subsurface || !g_compositor || !g_subcompositor || !g_shm || !g_parent_surface) {
        return;
    }

    // 1. Нижний слой: обои (либо сплошной фон темы, когда обои выключены)
    wallpaper_init(g_display, g_compositor, g_subcompositor, g_shm, g_parent_surface, g_win_w, g_win_h);
    wallpaper_update(get_current_config(), false);

    if (!fx_create_ui_surfaces(g_display, g_compositor, g_subcompositor, g_shm,
                               g_parent_surface, g_win_w, g_win_h,
                               g_tab_surface_wl, g_tab_subsurface,
                               g_sub_surface_wl, g_subsurface)) return;
    update_subsurface_position();
    render_and_commit();
    fx_update_config(get_current_config());
    ui_log("wl_subsurface stack attached (wp -> gpui -> fx -> tab -> ui) (%dx%d)", g_win_w, g_win_h);
}

void registry_global(void* /*data*/, struct wl_registry* reg, uint32_t name,
                     const char* iface, uint32_t version) {
    if (std::strcmp(iface, wl_compositor_interface.name) == 0 && !g_compositor) {
        g_compositor = static_cast<struct wl_compositor*>(
            wl_registry_bind(reg, name, &wl_compositor_interface, std::min(version, 4u)));
    } else if (std::strcmp(iface, wl_subcompositor_interface.name) == 0 && !g_subcompositor) {
        g_subcompositor = static_cast<struct wl_subcompositor*>(
            wl_registry_bind(reg, name, &wl_subcompositor_interface, 1u));
    } else if (std::strcmp(iface, wl_shm_interface.name) == 0 && !g_shm) {
        g_shm = static_cast<struct wl_shm*>(
            wl_registry_bind(reg, name, &wl_shm_interface, 1u));
    }
    try_create_subsurface();
}

void registry_global_remove(void* /*data*/, struct wl_registry* /*reg*/, uint32_t /*name*/) {}

const struct wl_registry_listener kRegListener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

void ensure_registry() {
    if (g_registry || !g_display) return;
    g_ui_queue = wl_display_create_queue(g_display);
    if (!g_ui_queue) return;
    void* reg_wrapper = wl_proxy_create_wrapper(g_display);
    if (!reg_wrapper) return;
    wl_proxy_set_queue(static_cast<struct wl_proxy*>(reg_wrapper), g_ui_queue);
    g_registry = wl_display_get_registry(static_cast<struct wl_display*>(reg_wrapper));
    wl_proxy_wrapper_destroy(reg_wrapper);
    if (g_registry) {
        wl_registry_add_listener(g_registry, &kRegListener, nullptr);
        wl_display_roundtrip_queue(g_display, g_ui_queue);
    }
}

void apply_slider_at(int slider_kind, const HitRect& r, double x) {
    float t = static_cast<float>(std::clamp((x - (r.x + 2.0)) / std::max(1.0, r.w - 4.0), 0.0, 1.0));
    NativeConfig cfg = get_current_config();
    if (slider_kind == 1) {
        int new_tint = static_cast<int>(std::lround(t * 16.0f));
        if (new_tint == cfg.tint) return;
        cfg.tint = new_tint;
        commit_and_sync(cfg, true, false);
        render_and_commit();
    } else if (slider_kind == 2) {
        float new_op = std::round((0.15f + t * 0.85f) * 20.0f) / 20.0f;
        if (std::fabs(new_op - cfg.fx_opacity) < 0.01f) return;
        cfg.fx_opacity = new_op;
        commit_and_sync(cfg, false, false);
        render_and_commit();
    } else if (slider_kind == 3) {
        int new_alpha = std::clamp(static_cast<int>(std::lround((5.0f + t * 95.0f) / 5.0f)) * 5, 5, 100);
        if (new_alpha == cfg.panel_alpha) return;
        cfg.panel_alpha = new_alpha;
        commit_and_sync(cfg, true, false);
        render_and_commit();
    } else if (slider_kind == 4) {
        int new_dim = std::clamp(static_cast<int>(std::lround((t * 90.0f) / 5.0f)) * 5, 0, 90);
        if (new_dim == cfg.wallpaper_dim) return;
        cfg.wallpaper_dim = new_dim;
        commit_and_sync(cfg, false, true);
        render_and_commit();
    }
}

void handle_click(double x, double y) {
    for (const auto& hr : g_hits) {
        if (!hr.contains(x, y))
            continue;
        if (g_embedded_active && hr.action >= ACT_PLUGIN_TOGGLE && y < 113)
            continue;
        if (hr.action != ACT_CHAT_CLEAR)
            confirm_clear = false;
        switch (hr.action) {
            case ACT_LOG_CONNECT:
            case ACT_LOG_STOP:
                history_layout(nullptr,0,{});
                log_index=log_page=0; log_current=false;
                if(hr.action==ACT_LOG_CONNECT)messages::start();
                else messages::stop();
                render_and_commit();
                return;
            case ACT_LOG_NAV:
            case ACT_LOG_SIDE:
            case ACT_LOG_TEXT:{
                int n=messages::view(log_index).count;
                if(!n)return;
                if(hr.action==ACT_LOG_NAV){
                    log_index=(log_index+n+hr.index)%n;
                    log_current=false;
                }
                if(hr.action==ACT_LOG_SIDE)log_current=hr.index;
                log_page=hr.action==ACT_LOG_TEXT?std::max(0,log_page+hr.index):0;
                render_and_commit();
                return;
            }
            case ACT_CHAT_VIEW:
                plugin_view = static_cast<PluginView>(hr.index);
                g_settings_scroll = 0;
                render_and_commit();
                return;
            case ACT_FILTER:
                plugin_filter = hr.index;
                plugin_page = 0;
                g_settings_scroll = 0;
                render_and_commit();
                return;
            case ACT_CHAT_READING:
                toggle_reading();
                render_and_commit();
                return;
            case ACT_CHAT_REPLY:
                chat::copy(plugins::reply(hr.index));
                render_and_commit();
                return;
            case ACT_CHAT_RUN:
                if (hr.index == 0 && !chat::view(-1).busy)
                    bookmark_index = version_index = text_page = 0;
                chat::execute(static_cast<chat::Action>(hr.index));
                render_and_commit();
                return;
            case ACT_REVISE:
            case ACT_LINK:
            case ACT_VERSION:
            case ACT_TEXT_STEP:
            case ACT_CHAT_STEP:
            case ACT_CHAT_COPY:
            case ACT_CHAT_DELETE:
            case ACT_CHAT_CLEAR: {
                auto v = chat::view(bookmark_index, version_index);
                if (v.busy || !v.count)
                    return;
                int n = v.count;
                if (hr.action == ACT_REVISE) {
                    version_index = text_page = 0;
                    chat::execute(chat::Action::Revise, bookmark_index);
                }
                if (hr.action == ACT_LINK) {
                    if (v.link.empty()) {
                        chat::execute(chat::Action::Link, bookmark_index);
                        version_index = text_page = 0;
                    } else
                        chat::copy(v.link);
                }
                if (hr.action == ACT_TEXT_STEP)
                    text_page = std::max(0, text_page + hr.index);
                if (hr.action == ACT_VERSION) {
                    version_index = (version_index + v.versions + hr.index) % v.versions;
                    text_page = 0;
                }
                if (hr.action == ACT_CHAT_STEP) {
                    bookmark_index = (bookmark_index + n + hr.index) % n;
                    version_index = text_page = 0;
                }
                if (hr.action == ACT_CHAT_DELETE || hr.action == ACT_CHAT_CLEAR) {
                    version_index = text_page = 0;
                    history_layout(nullptr, 0, {});
                }
                if (hr.action == ACT_CHAT_COPY && hr.index < n)
                    chat::copy(v.selected);
                if (hr.action == ACT_CHAT_DELETE)
                    chat::remove(hr.index);
                if (hr.action == ACT_CHAT_CLEAR) {
                    if (confirm_clear)
                        chat::clear();
                    confirm_clear = !confirm_clear;
                }
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_PANEL:
                if (g_native_tab_open) {
                    g_native_tab_open = false;
                    g_panel_open = false;
                    gpui_set_native_tab_open(false);
                    wake_gpui_repaint();
                } else {
                    g_panel_open = !g_panel_open;
                }
                g_drag_slider = 0;
                render_and_commit();
                return;
            case ACT_PLUGIN_PAGE: {
                int pages =
                    std::max(1, (static_cast<int>(filtered_cards(plugins::catalog()).size()) + 3) / 4);
                plugin_page = (plugin_page + pages + hr.index) % pages;
                g_settings_scroll = 0;
                render_and_commit();
                return;
            }
            case ACT_PLUGIN_FOLDER:
                plugins::open_folder();
                render_and_commit();
                return;
            case ACT_PLUGIN_REFRESH:
            case ACT_PLUGIN_MOVE:
            case ACT_PLUGIN_TOGGLE:
                if (hr.action == ACT_PLUGIN_REFRESH) {
                    plugins::reload();
                    g_settings_scroll = 0;
                } else if (hr.action == ACT_PLUGIN_MOVE)
                    plugins::move(hr.index);
                else
                    plugins::toggle(hr.index);
                fx_update_config(get_current_config());
                render_and_commit();
                return;
            case ACT_TAB:
                g_active_tab = hr.index;
                g_settings_scroll = 0;
                g_drag_slider = 0;
                render_and_commit();
                return;
            case ACT_TOGGLE_ENABLE: {
                NativeConfig cfg = get_current_config();
                cfg.enabled = !cfg.enabled;
                if (cfg.enabled && (cfg.preset == "off" || cfg.preset == "default" || cfg.preset.empty())) {
                    if (const auto* p = find_preset("sakura")) apply_preset_to_config(cfg, *p, false);
                }
                commit_and_sync(cfg, true, true);
                render_and_commit();
                return;
            }
            case ACT_PRESET: {
                const auto& presets = builtin_presets();
                if (hr.index >= 0 && static_cast<size_t>(hr.index) < presets.size()) {
                    NativeConfig cfg = get_current_config();
                    apply_preset_to_config(cfg, presets[hr.index], true);
                    commit_and_sync(cfg, true, true);
                    render_and_commit();
                }
                return;
            }
            case ACT_ACCENT:
                if (hr.index >= 0 && hr.index < 8) {
                    NativeConfig cfg = get_current_config();
                    cfg.enabled = true;
                    cfg.palette.accent = kQuickAccents[hr.index];
                    cfg.palette.border = kQuickAccents[hr.index];
                    cfg.has_custom_palette = true;
                    commit_and_sync(cfg, true, false);
                    render_and_commit();
                }
                return;
            case ACT_RESET_OFF: {
                NativeConfig cfg = get_current_config();
                cfg.enabled = false;
                cfg.preset = "off";
                cfg.fx = "none";
                cfg.bg_style = "flat";
                cfg.live_glow = false;
                cfg.cursor_light = false;
                cfg.wallpaper = false;
                cfg.has_custom_palette = false;
                commit_and_sync(cfg, true, true);
                render_and_commit();
                return;
            }
            case ACT_FX:
                if (hr.index >= 0 && hr.index < 5) {
                    NativeConfig cfg = get_current_config();
                    cfg.fx = kFxBtns[hr.index].id;
                    commit_and_sync(cfg, false, false);
                    render_and_commit();
                }
                return;
            case ACT_BG_STYLE:
                if (hr.index >= 0 && hr.index < 4) {
                    NativeConfig cfg = get_current_config();
                    cfg.bg_style = kBgBtns[hr.index].id;
                    commit_and_sync(cfg, false, false);
                    render_and_commit();
                }
                return;
            case ACT_TOGGLE_LIVE_GLOW: {
                NativeConfig cfg = get_current_config();
                cfg.live_glow = !cfg.live_glow;
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_CURSOR_LIGHT: {
                NativeConfig cfg = get_current_config();
                cfg.cursor_light = !cfg.cursor_light;
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_SLIDER_TINT:
                g_drag_slider = 1; g_drag_rect = hr; apply_slider_at(1, hr, x); return;
            case ACT_SLIDER_OPACITY:
                g_drag_slider = 2; g_drag_rect = hr; apply_slider_at(2, hr, x); return;
            case ACT_SLIDER_PANEL_ALPHA:
                g_drag_slider = 3; g_drag_rect = hr; apply_slider_at(3, hr, x); return;
            case ACT_SLIDER_WP_DIM:
                g_drag_slider = 4; g_drag_rect = hr; apply_slider_at(4, hr, x); return;
            case ACT_TOGGLE_WALLPAPER: {
                NativeConfig cfg = get_current_config();
                cfg.wallpaper = !cfg.wallpaper;
                if (cfg.wallpaper && !cfg.enabled) {
                    cfg.enabled = true;
                    if (const auto* p = find_preset("sakura")) apply_preset_to_config(cfg, *p, false);
                }
                if (cfg.wallpaper && cfg.auto_accent) {
                    Rgb acc;
                    if (wallpaper_extract_accent(resolve_wallpaper_path(cfg), acc)) {
                        cfg.palette.accent = acc;
                        cfg.palette.border = acc;
                        cfg.has_custom_palette = true;
                    }
                }
                commit_and_sync(cfg, true, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_AUTO_ACCENT: {
                NativeConfig cfg = get_current_config();
                cfg.auto_accent = !cfg.auto_accent;
                if (cfg.auto_accent) {
                    Rgb acc;
                    if (wallpaper_extract_accent(resolve_wallpaper_path(cfg), acc)) {
                        cfg.enabled = true;
                        cfg.palette.accent = acc;
                        cfg.palette.border = acc;
                        cfg.has_custom_palette = true;
                    }
                }
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_RELOAD_WALLPAPER: {
                NativeConfig cfg = get_current_config();
                if (cfg.auto_accent) {
                    Rgb acc;
                    if (wallpaper_extract_accent(resolve_wallpaper_path(cfg), acc)) {
                        cfg.palette.accent = acc;
                        cfg.palette.border = acc;
                        cfg.has_custom_palette = true;
                    }
                }
                commit_and_sync(cfg, true, true, true);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_UI_MODE: {
                NativeConfig cfg = get_current_config();
                cfg.ui_mode = (cfg.ui_mode == "settings") ? "pill" : "settings";
                gpui_set_native_tab_enabled(cfg.ui_mode == "settings");
                if (cfg.ui_mode != "settings") {
                    g_native_tab_open = false;
                    gpui_set_native_tab_open(false);
                }
                commit_and_sync(cfg, true, false);
                g_status_toast = (cfg.ui_mode == "settings")
                    ? "Вкладка «by wess_on» в Настройках"
                    : "Плавающая кнопка включена";
                g_toast_ticks = 4;
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_NITRO: {
                NativeConfig cfg = get_current_config();
                cfg.hide_nitro = !cfg.hide_nitro;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_SHOP: {
                NativeConfig cfg = get_current_config();
                cfg.hide_shop = !cfg.hide_shop;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_QUESTS: {
                NativeConfig cfg = get_current_config();
                cfg.hide_quests = !cfg.hide_quests;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_ACTIVE_NOW: {
                NativeConfig cfg = get_current_config();
                cfg.hide_active_now = !cfg.hide_active_now;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_FRIENDS: {
                NativeConfig cfg = get_current_config();
                cfg.hide_friends = !cfg.hide_friends;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_MSG_REQ: {
                NativeConfig cfg = get_current_config();
                cfg.hide_message_requests = !cfg.hide_message_requests;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_HIDE_GIFT: {
                NativeConfig cfg = get_current_config();
                cfg.hide_gift_button = !cfg.hide_gift_button;
                commit_and_sync(cfg, true, false);
                render_and_commit();
                return;
            }
            case ACT_TOGGLE_SCHEDULE: {
                NativeConfig cfg = get_current_config();
                cfg.schedule_enabled = !cfg.schedule_enabled;
                cfg.schedule_last.clear();
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_CYCLE_DAY_START: {
                NativeConfig cfg = get_current_config();
                cfg.day_start = (cfg.day_start + 1) % 24;
                cfg.schedule_last.clear();
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_CYCLE_NIGHT_START: {
                NativeConfig cfg = get_current_config();
                cfg.night_start = (cfg.night_start + 1) % 24;
                cfg.schedule_last.clear();
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_CYCLE_DAY_PRESET: {
                NativeConfig cfg = get_current_config();
                cfg.day_preset = next_preset_id(cfg.day_preset);
                cfg.schedule_last.clear();
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_CYCLE_NIGHT_PRESET: {
                NativeConfig cfg = get_current_config();
                cfg.night_preset = next_preset_id(cfg.night_preset);
                cfg.schedule_last.clear();
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_CYCLE_FONT: {
                NativeConfig cfg = get_current_config();
                cfg.font = next_font_preset_id(cfg.font);
                commit_and_sync(cfg, false, false);
                render_and_commit();
                return;
            }
            case ACT_PICK_FONT:
                launch_file_picker(true);
                return;
            case ACT_PICK_WALLPAPER:
                launch_file_picker(false);
                return;
            case ACT_RESTART_DISCORD: {
                // Получаем реальный путь к бинарнику, чтобы после execl /proc/self/comm остался "discord-phoenix"
                char exe_path[4096]{};
                ssize_t n = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
                if (n > 0) {
                    exe_path[n] = '\0';
                    execl(exe_path, "discord-phoenix", nullptr);
                }
                execl("/proc/self/exe", "discord-phoenix", nullptr);
                _exit(1);
            }
            case ACT_CYCLE_SLOT:
                g_profile_slot = (g_profile_slot % 3) + 1;
                render_and_commit();
                return;
            case ACT_SAVE_PROFILE: {
                bool ok = save_user_profile(get_current_config(), g_profile_slot);
                g_status_toast = ok ? ("Слот " + std::to_string(g_profile_slot) + " сохранён!") : "Ошибка сохранения";
                g_toast_ticks = 4;
                render_and_commit();
                return;
            }
            case ACT_LOAD_PROFILE: {
                NativeConfig loaded;
                bool ok = load_user_profile(loaded, g_profile_slot);
                if (ok) {
                    g_cached_cfg = loaded;
                    g_cfg_cached = true;
                    wallpaper_update(loaded, true);
                    fx_update_config(loaded);
                    wake_gpui_repaint();
                    g_status_toast = "Слот " + std::to_string(g_profile_slot) + " загружен!";
                } else {
                    g_status_toast = "Слот " + std::to_string(g_profile_slot) + " пуст";
                }
                g_toast_ticks = 4;
                render_and_commit();
                return;
            }
            default:
                return;
            }
    }
}

// --- Перехват Wayland-диспетчера ---

int hooked_dispatcher(const void* impl, void* target, uint32_t opcode,
                      const struct wl_message* message, union wl_argument* args) {
    auto* w = static_cast<DispWrap*>(const_cast<void*>(impl));
    if (!w || !w->orig) return 0;

    if(messages::refreshed() && g_panel_open && g_active_tab==5 && plugin_view==MessageLog){
        log_index=log_page=0; log_current=false;
        render_and_commit();
    }
    if (chat::refreshed() && g_panel_open && g_active_tab==5) render_and_commit();
    if (g_need_ui_refresh.exchange(false, std::memory_order_acq_rel)) {
        g_cached_cfg = get_current_config();
        g_cfg_cached = true;
        wallpaper_update(g_cached_cfg, false);
        fx_update_config(g_cached_cfg);
        render_and_commit();
        wake_gpui_repaint();
    } else if (g_sub_surface_wl && g_cfg_cached && g_cached_cfg.ui_mode == "settings" && gpui_hook_active()) {
        static bool s_last_page_hidden = false;
        bool want = should_show_subsurface(g_cached_cfg);
        bool want_tab = should_use_native_tab(g_cached_cfg);
        bool hidden_now = gpui_native_page_hidden();
        if (want != g_sub_visible || want_tab != g_tab_visible || hidden_now != s_last_page_hidden) {
            s_last_page_hidden = hidden_now;
            render_and_commit();
        }
    }

    if (w->kind == 3) {
        if (opcode == 0) {
            w->target = target;
            w->last_msg = message;
            w->last_serial = args[0].u;
            w->has_serial = true;
            // Привязываемся ТОЛЬКО к главному xdg_surface, игнорируя попапы/тултипы/модалки
            if (!g_main_xdg_surface || target == g_main_xdg_surface) {
                std::lock_guard<std::mutex> lk(g_ui_mu);
                g_xdg_surface_disp = w;
            }
            ensure_registry();
            try_create_subsurface();
        }
        return w->orig(w->orig_impl, target, opcode, message, args);
    }

    if (w->kind == 4) {
        if (opcode == 0) {
            int32_t nw = args[0].i;
            int32_t nh = args[1].i;
            if (nw > 200 && nh > 200 && (nw != g_win_w || nh != g_win_h)) {
                g_win_w = nw;
                g_win_h = nh;
                wallpaper_set_size(g_win_w, g_win_h);
                fx_set_size(g_win_w, g_win_h);
                if (g_embedded_active) {
                    render_and_commit();
                } else {
                    update_subsurface_position();
                    if (g_sub_surface_wl) wl_surface_commit(g_sub_surface_wl);
                }
            }
        }
        return w->orig(w->orig_impl, target, opcode, message, args);
    }

    if (w->kind == 2) {
        if (opcode == 3) {
            uint32_t key = args[2].u;
            uint32_t state = args[3].u;
            if (key == KEY_LEFTCTRL || key == KEY_RIGHTCTRL) w->ctrl = (state != 0);
            if (key == KEY_LEFTSHIFT || key == KEY_RIGHTSHIFT) w->shift = (state != 0);
            if (chat::available() && (key == KEY_F9 || key == KEY_F10) && !w->ctrl && !w->shift) {
                if (state == 1) {
                    if (key == KEY_F10)
                        toggle_reading();
                    else {
                        const bool close = g_panel_open && g_active_tab == 5 && plugin_view==ChatPanel;
                        g_active_tab = 5;
                        plugin_view=ChatPanel;
                        g_settings_scroll = 0;
                        g_drag_slider = 0;
                        confirm_clear = false;
                        g_panel_open = !close;
                        if (close && g_native_tab_open) {
                            g_native_tab_open = false;
                            gpui_set_native_tab_open(false);
                            wake_gpui_repaint();
                        }
                    }
                    render_and_commit();
                }
                return 0;
            }
            if (state == 1 && (key == KEY_F8 || (w->ctrl && w->shift && key == KEY_L))) {
                if (g_native_tab_open) {
                    g_native_tab_open = false;
                    g_panel_open = false;
                    gpui_set_native_tab_open(false);
                    wake_gpui_repaint();
                } else {
                    g_panel_open = !g_panel_open;
                }
                g_drag_slider = 0;
                render_and_commit();
                return 0;
            }
            if (state == 1 && key == KEY_ESC && g_native_tab_open) {
                g_native_tab_open = false;
                g_panel_open = false;
                gpui_set_native_tab_open(false);
                g_drag_slider = 0;
                render_and_commit();
                wake_gpui_repaint();
            }
        }
        return w->orig(w->orig_impl, target, opcode, message, args);
    }

    if (w->kind == 1) {
        if (opcode == 0) {
            auto* surf = reinterpret_cast<struct wl_surface*>(args[1].o);
            double sx = wl_fixed_to_double(args[2].f);
            double sy = wl_fixed_to_double(args[3].f);
            if (g_tab_surface_wl && surf == g_tab_surface_wl) {
                g_pointer_on_tab = true;
                render_tab_row();
                return 0;
            }
            if (g_sub_surface_wl && surf == g_sub_surface_wl) {
                g_pointer_on_sub = true;
                g_mouse_x = sx;
                g_mouse_y = sy;
                fx_set_pointer(g_panel_pos_x + sx, g_panel_pos_y + sy, true);
                render_and_commit();
                return 0;
            }
            g_main_mouse_x = sx;
            g_main_mouse_y = sy;
            fx_set_pointer(sx, sy, true);
            if (g_pointer_on_tab) {
                g_pointer_on_tab = false;
                render_tab_row();
            }
            if (g_pointer_on_sub) {
                g_pointer_on_sub = false;
                g_drag_slider = 0;
                g_mouse_x = -1.0;
                g_mouse_y = -1.0;
                render_and_commit();
            }
            return w->orig(w->orig_impl, target, opcode, message, args);
        }
        if (opcode == 1) {
            auto* surf = reinterpret_cast<struct wl_surface*>(args[1].o);
            if (g_tab_surface_wl && surf == g_tab_surface_wl) {
                g_pointer_on_tab = false;
                render_tab_row();
                return 0;
            }
            if (g_sub_surface_wl && surf == g_sub_surface_wl) {
                g_pointer_on_sub = false;
                g_drag_slider = 0;
                g_mouse_x = -1.0;
                g_mouse_y = -1.0;
                render_and_commit();
                return 0;
            }
            fx_set_pointer(-1000.0, -1000.0, false);
            return w->orig(w->orig_impl, target, opcode, message, args);
        }
        if (g_pointer_on_tab) {
            if (opcode == 3) {
                uint32_t btn = args[2].u;
                uint32_t state = args[3].u;
                if (btn == BTN_LEFT && state == 1) {
                    g_native_tab_open = !g_native_tab_open;
                    g_panel_open = g_native_tab_open;
                    gpui_set_native_tab_open(g_native_tab_open);
                    g_settings_scroll = 0;
                    g_drag_slider = 0;
                    render_and_commit();
                    wake_gpui_repaint();
                }
            }
            return 0;
        }
        if (g_pointer_on_sub) {
            if (opcode == 4 && g_embedded_active && args[1].u == 0) {
                double delta = wl_fixed_to_double(args[2].f);
                int ns = std::clamp(g_settings_scroll + static_cast<int>(std::lround(delta * 2.5)),
                                    0, g_settings_max_scroll);
                if (ns != g_settings_scroll) {
                    g_settings_scroll = ns;
                    render_and_commit();
                }
                return 0;
            }
            if (opcode == 2) {
                g_mouse_x = wl_fixed_to_double(args[1].f);
                g_mouse_y = wl_fixed_to_double(args[2].f);
                fx_set_pointer(g_panel_pos_x + g_mouse_x, g_panel_pos_y + g_mouse_y, true);

                const double lx = g_mouse_x - g_panel_ox;
                const double ly = g_mouse_y - g_panel_oy;
                if (g_drag_slider != 0) {
                    apply_slider_at(g_drag_slider, g_drag_rect, lx);
                    return 0;
                }
                int new_hov = -1;
                for (size_t i = 0; i < g_hits.size(); ++i) {
                    if (g_hits[i].contains(lx, ly)) {
                        new_hov = static_cast<int>(i);
                        break;
                    }
                }
                if (new_hov != g_hover_idx) {
                    g_hover_idx = new_hov;
                    render_and_commit();
                }
                return 0;
            }
            if (opcode == 3) {
                uint32_t btn = args[2].u;
                uint32_t state = args[3].u;
                if (btn == BTN_LEFT) {
                    if (state == 1) handle_click(g_mouse_x - g_panel_ox, g_mouse_y - g_panel_oy);
                    else g_drag_slider = 0;
                }
                return 0;
            }
            return 0;
        }
        if (opcode == 2) {
            g_main_mouse_x = wl_fixed_to_double(args[1].f);
            g_main_mouse_y = wl_fixed_to_double(args[2].f);
            fx_set_pointer(g_main_mouse_x, g_main_mouse_y, true);
        }
        if (opcode == 3 && g_native_tab_open && args[2].u == BTN_LEFT && args[3].u == 1) {
            // Клик в левом сайдбаре Настроек мимо «by wess_on» возвращает на выбранную вкладку Discord
            if (g_main_mouse_x >= 0.0 && g_main_mouse_x < static_cast<double>(g_embedded_x)) {
                g_native_tab_open = false;
                g_panel_open = false;
                gpui_set_native_tab_open(false);
                g_drag_slider = 0;
                render_and_commit();
                wake_gpui_repaint();
            }
        }
        return w->orig(w->orig_impl, target, opcode, message, args);
    }

    return w->orig(w->orig_impl, target, opcode, message, args);
}

// --- Лёгкий перехват compositeAlpha (1 бит при создании swapchain, 0.000 мс оверхеда) ---

int hooked_vk_create_swapchain(void* dev, const void* info, const void* alloc, void* sc) {
    if (info) {
        uint8_t copy[104];
        std::memcpy(copy, info, sizeof(copy));
        uint32_t ca = 0;
        std::memcpy(&ca, copy + 84, 4);
        if (ca == 1) {  // VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR -> PRE_MULTIPLIED (2)
            uint32_t pm = 2;
            std::memcpy(copy + 84, &pm, 4);
            ui_log("swapchain compositeAlpha: OPAQUE -> PRE_MULTIPLIED (for live wallpaper)");
        }
        return real_vk_create_sc(dev, copy, alloc, sc);
    }
    return real_vk_create_sc(dev, info, alloc, sc);
}

PFN_vkVoidFunction hooked_vk_gdpa(void* dev, const char* name) {
    PFN_vkVoidFunction fn = real_vk_gdpa(dev, name);
    if (fn && name && std::strcmp(name, "vkCreateSwapchainKHR") == 0) {
        real_vk_create_sc = reinterpret_cast<PFN_vkCreateSwapchainKHR>(fn);
        return reinterpret_cast<PFN_vkVoidFunction>(hooked_vk_create_swapchain);
    }
    return fn;
}

PFN_vkVoidFunction hooked_vk_gipa(void* inst, const char* name) {
    PFN_vkVoidFunction fn = real_vk_gipa(inst, name);
    if (fn && name && std::strcmp(name, "vkGetDeviceProcAddr") == 0) {
        real_vk_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(fn);
        return reinterpret_cast<PFN_vkVoidFunction>(hooked_vk_gdpa);
    }
    return fn;
}

// --- Перехват Wayland connect / marshal / dispatcher ---

struct wl_display* hooked_wl_display_connect(const char* name) {
    struct wl_display* dpy = real_wl_display_connect(name);
    if (dpy && !g_display) {
        g_display = dpy;
        ui_log("captured wl_display=%p (connect)", static_cast<void*>(dpy));
    }
    return dpy;
}

struct wl_display* hooked_wl_display_connect_to_fd(int fd) {
    struct wl_display* dpy = real_wl_display_connect_to_fd(fd);
    if (dpy && !g_display) {
        g_display = dpy;
        ui_log("captured wl_display=%p (connect_to_fd)", static_cast<void*>(dpy));
    }
    return dpy;
}

void hooked_marshal_array(struct wl_proxy* proxy, uint32_t opcode, union wl_argument* args) {
    // Убираем opaque_region с главного окна Discord, чтобы через прозрачные панели были видны обои
    if (proxy && g_parent_surface && proxy == reinterpret_cast<struct wl_proxy*>(g_parent_surface) &&
        opcode == WL_SURFACE_SET_OPAQUE_REGION && args) {
        union wl_argument patched[1];
        patched[0].o = nullptr;
        real_marshal_array(proxy, opcode, patched);
        return;
    }
    real_marshal_array(proxy, opcode, args);
}

void hooked_wl_proxy_destroy(struct wl_proxy* proxy) {
    if (proxy) {
        std::lock_guard<std::mutex> lk(g_ui_mu);
        auto it = g_disps.find(proxy);
        if (it != g_disps.end()) {
            DispWrap* w = it->second;
            if (g_xdg_surface_disp == w) {
                g_xdg_surface_disp = nullptr;
            }
            w->target = nullptr;
            w->has_serial = false;
            g_disps.erase(it);
        }
        if (proxy == g_main_xdg_surface) {
            g_main_xdg_surface = nullptr;
            g_xdg_surface_disp = nullptr;
            ui_log("main xdg_surface destroyed, cleared repaint target");
        }
        if (proxy == reinterpret_cast<struct wl_proxy*>(g_parent_surface)) {
            g_parent_surface = nullptr;
            g_native_tab_open = false;
            g_panel_open = false;
            gpui_set_native_tab_open(false);
            g_tab_visible = false;
            g_sub_visible = false;
            ui_log("main wl_surface destroyed");
        }
    }
    real_wl_proxy_destroy(proxy);
}

void record_main_xdg_surface(struct wl_proxy* wm_proxy, uint32_t opcode,
                             union wl_argument* args, struct wl_proxy* ret_xdg) {
    if (!wm_proxy || !real_get_class || !args || !ret_xdg) return;
    const char* cls = real_get_class(wm_proxy);
    if (cls && std::strcmp(cls, "xdg_wm_base") == 0 && opcode == 2) {
        auto* surf = reinterpret_cast<struct wl_surface*>(args[1].o);
        // Не перезаписываем главное окно попапами, тултипами или вторичными окнами (Настройки/модалки)
        if (surf && surf != g_sub_surface_wl && surf != g_tab_surface_wl && !g_parent_surface) {
            g_parent_surface = surf;
            g_main_xdg_surface = ret_xdg;
            ui_log("captured Discord main wl_surface=%p xdg_surface=%p",
                   static_cast<void*>(surf), static_cast<void*>(ret_xdg));
        } else if (surf && surf != g_parent_surface) {
            ui_log("ignored secondary xdg_surface=%p (wl_surface=%p)",
                   static_cast<void*>(ret_xdg), static_cast<void*>(surf));
        }
    }
}

struct wl_proxy* hooked_marshal_ctor(struct wl_proxy* proxy, uint32_t opcode,
                                     union wl_argument* args,
                                     const struct wl_interface* interface) {
    struct wl_proxy* ret = real_marshal_ctor(proxy, opcode, args, interface);
    record_main_xdg_surface(proxy, opcode, args, ret);
    return ret;
}

struct wl_proxy* hooked_marshal_ctor_ver(struct wl_proxy* proxy, uint32_t opcode,
                                         union wl_argument* args,
                                         const struct wl_interface* interface,
                                         uint32_t version) {
    struct wl_proxy* ret = real_marshal_ctor_ver(proxy, opcode, args, interface, version);
    record_main_xdg_surface(proxy, opcode, args, ret);
    return ret;
}

int hooked_add_dispatcher(struct wl_proxy* proxy, wl_dispatcher_func_t disp,
                          const void* impl, void* data) {
    if (proxy && disp && real_get_class) {
        const char* cls = real_get_class(proxy);
        int kind = 0;
        if (cls) {
            if (std::strcmp(cls, "wl_pointer") == 0) kind = 1;
            else if (std::strcmp(cls, "wl_keyboard") == 0) kind = 2;
            else if (std::strcmp(cls, "xdg_surface") == 0) kind = 3;
            else if (std::strcmp(cls, "xdg_toplevel") == 0) kind = 4;
        }
        if (kind != 0) {
            auto* w = new DispWrap();
            w->orig = disp;
            w->orig_impl = impl;
            w->target = proxy;
            w->kind = kind;
            {
                std::lock_guard<std::mutex> lk(g_ui_mu);
                g_disps[proxy] = w;
            }
            ui_log("hooked dispatcher for %s", cls);
            return real_add_dispatcher(proxy, hooked_dispatcher, w, data);
        }
    }
    return real_add_dispatcher(proxy, disp, impl, data);
}

}  // namespace

void notify_ui_theme_changed(const NativeConfig& /*cfg*/) {
    g_need_ui_refresh.store(true, std::memory_order_release);
}

}  // namespace wess::native

extern "C" __attribute__((visibility("default")))
void* dlsym(void* handle, const char* symbol) {
    using namespace wess::native;
    auto real_fn = get_real_dlsym();
    if (!real_fn) return nullptr;
    volatile const char* sym_check = symbol;
    if (!sym_check || g_in_dlsym) return real_fn(handle, symbol);

    static std::atomic<int> is_phoenix{-1};
    int cached = is_phoenix.load(std::memory_order_relaxed);
    if (cached < 0) {
        cached = is_discord_phoenix_process() ? 1 : 0;
        is_phoenix.store(cached, std::memory_order_relaxed);
    }
    if (!cached) return real_fn(handle, symbol);

    g_in_dlsym = true;
    void* res = real_fn(handle, symbol);
    if (res) {
        if (std::strcmp(symbol, "vkGetInstanceProcAddr") == 0) {
            real_vk_gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(res);
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_vk_gipa);
        }
        if (std::strcmp(symbol, "wl_display_connect") == 0) {
            real_wl_display_connect = reinterpret_cast<PFN_wl_display_connect>(res);
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_wl_display_connect);
        }
        if (std::strcmp(symbol, "wl_display_connect_to_fd") == 0) {
            real_wl_display_connect_to_fd = reinterpret_cast<PFN_wl_display_connect_to_fd>(res);
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_wl_display_connect_to_fd);
        }
        if (std::strcmp(symbol, "wl_proxy_marshal_array") == 0) {
            real_marshal_array = reinterpret_cast<PFN_wl_proxy_marshal_array>(res);
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_marshal_array);
        }
        if (std::strcmp(symbol, "wl_proxy_marshal_array_constructor") == 0) {
            real_marshal_ctor = reinterpret_cast<PFN_wl_proxy_marshal_array_constructor>(res);
            if (!real_get_class) {
                real_get_class = reinterpret_cast<PFN_wl_proxy_get_class>(real_fn(handle, "wl_proxy_get_class"));
            }
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_marshal_ctor);
        }
        if (std::strcmp(symbol, "wl_proxy_marshal_array_constructor_versioned") == 0) {
            real_marshal_ctor_ver = reinterpret_cast<PFN_wl_proxy_marshal_array_constructor_versioned>(res);
            if (!real_get_class) {
                real_get_class = reinterpret_cast<PFN_wl_proxy_get_class>(real_fn(handle, "wl_proxy_get_class"));
            }
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_marshal_ctor_ver);
        }
        if (std::strcmp(symbol, "wl_proxy_add_dispatcher") == 0) {
            real_add_dispatcher = reinterpret_cast<PFN_wl_proxy_add_dispatcher>(res);
            if (!real_get_class) {
                real_get_class = reinterpret_cast<PFN_wl_proxy_get_class>(real_fn(handle, "wl_proxy_get_class"));
            }
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_add_dispatcher);
        }
        if (std::strcmp(symbol, "wl_proxy_destroy") == 0) {
            real_wl_proxy_destroy = reinterpret_cast<PFN_wl_proxy_destroy>(res);
            g_in_dlsym = false;
            return reinterpret_cast<void*>(hooked_wl_proxy_destroy);
        }
    }
    g_in_dlsym = false;
    return res;
}
