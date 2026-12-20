#include "elf_scanner.hpp"
#include "font_patcher.hpp"
#include "fx_overlay.hpp"
#include "message_log.hpp"
#include "gpui_hook.hpp"
#include "theme_patcher.hpp"
#include "theme_presets.hpp"
#include "wallpaper.hpp"
#include "wayland_ui.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <sys/inotify.h>
#include <thread>
#include <unistd.h>

namespace {

using namespace wess::native;

ThemePatcher& patcher() {
    static ThemePatcher p;
    return p;
}
std::mutex& state_mutex() {
    static std::mutex m;
    return m;
}
std::string& config_path() {
    static std::string s;
    return s;
}
NativeConfig& current_cfg() {
    static NativeConfig c;
    return c;
}
std::atomic<bool> g_running{false};
std::atomic<uint64_t> g_self_write_ts{0};
bool g_debug = false;

void log_msg(const char* msg) {
    if (!g_debug) return;
    std::fprintf(stderr, "[wess-phoenix-native] %s\n", msg);
}

uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

const char* current_period(int day_start, int night_start) {
    std::time_t t = std::time(nullptr);
    std::tm lt{};
    localtime_r(&t, &lt);
    const int h = lt.tm_hour;
    if (day_start == night_start) return "day";
    bool is_day = (day_start < night_start)
                      ? (h >= day_start && h < night_start)
                      : (h >= day_start || h < night_start);
    return is_day ? "day" : "night";
}

bool maybe_apply_schedule_locked(bool notify_ui, bool persist) {
    NativeConfig& cur = current_cfg();
    if (!cur.schedule_enabled) return false;
    const std::string period = current_period(cur.day_start, cur.night_start);
    if (period == cur.schedule_last) return false;

    const std::string& target_id = (period == "day") ? cur.day_preset : cur.night_preset;
    const ThemePalette* p = find_preset(target_id);
    if (!p) return false;

    apply_preset_to_config(cur, *p, true);
    cur.schedule_last = period;
    bool ok = patcher().apply(cur);
    if (persist) {
        g_self_write_ts.store(now_ms(), std::memory_order_relaxed);
        save_config(config_path(), cur);
    }
    if (g_debug) {
        std::fprintf(stderr, "[wess-phoenix-native] schedule switched -> %s (%s) ok=%d\n",
                     period.c_str(), target_id.c_str(), ok ? 1 : 0);
    }
    if (notify_ui && ok) notify_ui_theme_changed(cur);
    return ok;
}

uint32_t cfg_hide_flags(const NativeConfig& cfg) {
    uint32_t f = 0;
    if (cfg.hide_nitro) f |= kHideNitro;
    if (cfg.hide_shop) f |= kHideShop;
    if (cfg.hide_quests) f |= kHideQuests;
    if (cfg.hide_active_now) f |= kHideActiveNow;
    if (cfg.hide_friends) f |= kHideFriends;
    if (cfg.hide_message_requests) f |= kHideMessageRequests;
    if (cfg.hide_gift_button) f |= kHideGiftButton;
    return f;
}

void reload_config_locked(bool notify_ui) {
    NativeConfig cfg = load_config(config_path());
    if (cfg.enabled && cfg.auto_accent && cfg.wallpaper) {
        Rgb extracted;
        if (wallpaper_extract_accent(resolve_wallpaper_path(cfg), extracted)) {
            cfg.palette.accent = extracted;
            cfg.palette.border = extracted;
            cfg.has_custom_palette = true;
        }
    }
    current_cfg() = cfg;
    bool ok = patcher().apply(cfg);
    gpui_set_hide_flags(cfg_hide_flags(cfg));
    if (g_debug) {
        std::fprintf(stderr, "[wess-phoenix-native] applied preset=%s fx=%s bg=%s wp=%d alpha=%d ok=%d\n",
                     cfg.preset.c_str(), cfg.fx.c_str(), cfg.bg_style.c_str(),
                     cfg.wallpaper ? 1 : 0, cfg.panel_alpha, ok ? 1 : 0);
    }
    if (notify_ui && ok) {
        notify_ui_theme_changed(cfg);
    }
}

void config_watcher_loop() {
    const std::filesystem::path cfg_p(config_path());
    const std::string dir = cfg_p.parent_path().string();
    const std::string filename = cfg_p.filename().string();

    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    int wd = (fd >= 0) ? inotify_add_watch(fd, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE) : -1;

    uint64_t last_sched_check = 0;
    alignas(struct inotify_event) char buf[4096];

    while (g_running.load(std::memory_order_relaxed)) {
        if (fd >= 0 && wd >= 0) {
            ssize_t len = read(fd, buf, sizeof(buf));
            if (len > 0) {
                bool matched = false;
                for (ssize_t i = 0; i < len;) {
                    const auto* ev = reinterpret_cast<const struct inotify_event*>(buf + i);
                    if (ev->len > 0 && filename == ev->name) matched = true;
                    i += static_cast<ssize_t>(sizeof(struct inotify_event)) + ev->len;
                }
                if (matched && now_ms() - g_self_write_ts.load(std::memory_order_relaxed) >= 300) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(25));
                    std::lock_guard<std::mutex> lk(state_mutex());
                    reload_config_locked(true);
                }
            }
        }

        const uint64_t t = now_ms();
        if (t - last_sched_check >= 15000) {
            last_sched_check = t;
            std::lock_guard<std::mutex> lk(state_mutex());
            maybe_apply_schedule_locked(true, true);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(180));
    }

    if (fd >= 0) {
        if (wd >= 0) inotify_rm_watch(fd, wd);
        close(fd);
    }
}

__attribute__((constructor))
void wess_phoenix_native_init() {
    if (const char* dbg = std::getenv("WESS_NATIVE_DEBUG"); dbg && dbg[0] == '1') {
        g_debug = true;
    }

    if (!is_discord_phoenix_process()) {
        return;
    }

    config_path() = default_config_path();
    save_default_config_if_missing(config_path());

    PhoenixTargets targets = scan_phoenix_binary();
    if (!targets.theme_json_ptr) {
        log_msg("ManaTheme JSON not found in .rodata; failing open safely.");
        return;
    }

    if (!patcher().init(targets)) {
        log_msg("Failed to index ManaTheme JSON tokens; failing open safely.");
        return;
    }

    if (g_debug) {
        std::fprintf(stderr,
                     "[wess-phoenix-native] ready: slots=%zu json_len=%zu hot_reload=%d\n",
                     patcher().slot_count(), targets.theme_json_len,
                     patcher().can_hot_reload() ? 1 : 0);
    }

    {
        std::lock_guard<std::mutex> lk(state_mutex());
        reload_config_locked(false);
        maybe_apply_schedule_locked(false, true);
        FontPatchResult fr = apply_font_patch_if_needed(current_cfg());
        if (g_debug && fr.active_font != "discord") {
            std::fprintf(stderr, "[wess-phoenix-native] font=%s patched=%d file=%s\n",
                         fr.active_font.c_str(), fr.patched ? 1 : 0, fr.font_file.c_str());
        }
    }

    bool gpui_ok = gpui_hook_install();
    if (g_debug) {
        std::fprintf(stderr, "[wess-phoenix-native] gpui settings hook=%d\n", gpui_ok ? 1 : 0);
    }

    if (patcher().can_hot_reload()) {
        g_running.store(true, std::memory_order_relaxed);
        std::thread(config_watcher_loop).detach();
    }
}

__attribute__((destructor))
void wess_phoenix_native_fini() {
    g_running.store(false, std::memory_order_relaxed);
    messages::stop();
    fx_shutdown();
    wallpaper_shutdown();
}

}  // namespace

namespace wess::native {

NativeConfig get_current_config() {
    std::lock_guard<std::mutex> lk(state_mutex());
    return current_cfg();
}

void apply_and_persist_config(const NativeConfig& cfg) {
    std::lock_guard<std::mutex> lk(state_mutex());
    current_cfg() = cfg;
    bool ok = patcher().apply(cfg);
    gpui_set_hide_flags(cfg_hide_flags(cfg));
    g_self_write_ts.store(now_ms(), std::memory_order_relaxed);
    save_config(config_path(), cfg);
    if (g_debug) {
        std::fprintf(stderr, "[wess-phoenix-native] ui applied preset=%s fx=%s bg=%s wp=%d alpha=%d ok=%d\n",
                     cfg.preset.c_str(), cfg.fx.c_str(), cfg.bg_style.c_str(),
                     cfg.wallpaper ? 1 : 0, cfg.panel_alpha, ok ? 1 : 0);
    }
}

bool save_user_profile(const NativeConfig& cfg, int slot) {
    std::lock_guard<std::mutex> lk(state_mutex());
    return save_config(user_profile_path(slot), cfg);
}

bool load_user_profile(NativeConfig& out_cfg, int slot) {
    const std::string p = user_profile_path(slot);
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return false;
    out_cfg = load_config(p);
    std::lock_guard<std::mutex> lk(state_mutex());
    current_cfg() = out_cfg;
    bool ok = patcher().apply(out_cfg);
    gpui_set_hide_flags(cfg_hide_flags(out_cfg));
    g_self_write_ts.store(now_ms(), std::memory_order_relaxed);
    save_config(config_path(), out_cfg);
    return ok;
}

}  // namespace wess::native
