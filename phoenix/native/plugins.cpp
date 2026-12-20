#include "plugins.hpp"
#include "theme_presets.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <glib.h>
#include <lua.hpp>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

namespace wess::native::plugins {
namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
constexpr int limit = 32;
struct Plugin {
    Card card;
    std::string source, hash, text;
    fs::path file;
    Clock::time_point started;
};
struct Manager {
    std::mutex mutex;
    std::vector<Plugin> list;
    std::string notice;
    Clock::time_point next;
    bool dirty = true, disabled = false;
};
// The FX thread can still be exiting during shared library teardown.
Manager &manager() {
    static auto *m = new Manager;
    return *m;
}
fs::path folder() { return fs::path(default_config_path()).parent_path() / "phoenix-plugins"; }

std::string read_file(const fs::path &path) {
    int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return {};
    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > 16384) {
        close(fd);
        return {};
    }
    char buf[16385];
    size_t total = 0;
    while (total < sizeof(buf)) {
        auto n = read(fd, buf + total, sizeof(buf) - total);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        total += static_cast<size_t>(n);
    }
    close(fd);
    if (total == 0 || total > 16384 || !g_utf8_validate(buf, static_cast<gssize>(total), nullptr))
        return {};
    return {buf, total};
}
bool printable(const std::string &s, size_t max) {
    if (s.empty() || s.size() > max || !g_utf8_validate(s.data(), s.size(), nullptr))
        return false;
    for (unsigned char c : s)
        if (c < 32 || c == 127)
            return false;
    return true;
}
std::string header(const std::string &src, std::string key, std::string fallback) {
    size_t i = src.find("-- " + key + ": ");
    if (i == std::string::npos || (i && src[i - 1] != '\n'))
        return fallback;
    i += key.size() + 5;
    auto s = src.substr(i, src.find_first_of("\r\n", i) - i);
    return printable(s, 128) ? s : fallback;
}

// Fresh Lua state per tick. No standard libraries, package loader or host callbacks.
void *allocate(void *ctx, void *ptr, size_t old, size_t size) {
    auto &used = *static_cast<size_t *>(ctx);
    if (!ptr)
        old = 0;
    if (!size) {
        free(ptr);
        used -= old;
        return nullptr;
    }
    constexpr size_t kMaxMem = 256 * 1024;
    if (used < old || (used - old) > kMaxMem || size > kMaxMem - (used - old))
        return nullptr;
    auto *p = realloc(ptr, size);
    if (p)
        used = used - old + size;
    return p;
}
void interrupt(lua_State *L, lua_Debug *) { luaL_error(L, "instruction limit"); }
bool run(Plugin &p, Clock::time_point now) {
    size_t used = 0;
    lua_State *L = lua_newstate(allocate, &used);
    if (!L)
        return false;
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char date[32]{}, time[16]{};
    strftime(date, sizeof(date), "%d.%m.%Y", &tm);
    strftime(time, sizeof(time), "%H:%M:%S", &tm);
    lua_pushinteger(L, t);
    lua_setglobal(L, "unix");
    lua_pushinteger(L, p.card.corner + 1);
    lua_setglobal(L, "choice");
    lua_pushstring(L, date);
    lua_setglobal(L, "date");
    lua_pushstring(L, time);
    lua_setglobal(L, "time");
    lua_pushinteger(L, tm.tm_hour);
    lua_setglobal(L, "hour");
    lua_pushinteger(L, std::chrono::duration_cast<std::chrono::seconds>(now - p.started).count());
    lua_setglobal(L, "elapsed");
    lua_sethook(L, interrupt, LUA_MASKCOUNT, 20000);
    bool ok = luaL_loadbufferx(L, p.source.data(), p.source.size(), "widget", "t") == LUA_OK &&
              lua_pcall(L, 0, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TSTRING;
    if (ok) {
        size_t len = 0;
        auto *s = lua_tolstring(L, -1, &len);
        p.text.assign(s, len);
        ok = printable(p.text, p.card.reply ? 2000 : 128);
    }
    lua_close(L);
    return ok;
}
fs::path state_file(const Plugin &p) {
    return folder().parent_path() / "phoenix-plugin-state" / p.file.filename().replace_extension(".txt");
}
bool save(Plugin &p, bool enabled, int corner) {
    auto path = state_file(p);
    auto value = p.hash + " " + std::to_string(corner) + " " + (enabled ? "1" : "0");
    if (g_mkdir_with_parents(path.parent_path().c_str(), 0700) ||
        !g_file_set_contents(path.c_str(), value.c_str(), value.size(), nullptr)) {
        manager().notice = "Не удалось сохранить настройки";
        return false;
    }
    p.card.enabled = enabled;
    p.card.corner = corner;
    p.card.status.clear();
    manager().dirty = true;
    manager().next = {};
    return true;
}
void fail(Plugin &p) {
    save(p, false, p.card.corner);
    p.card.enabled = false;
    p.card.status = "Ошибка Lua или результата";
}
struct Label {
    std::string text;
    int corner;
    bool operator==(const Label &) const = default;
};
// Only the FX thread uses this snapshot.
std::vector<Label> &labels() {
    static auto *l = new std::vector<Label>;
    return *l;
}
} // namespace
void reload() {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    auto previous = std::move(m.list);
    m.list.clear();
    m.notice.clear();
    m.dirty = true;
    m.next = {};
    auto *off = getenv("WESS_PLUGINS_OFF");
    m.disabled = off && std::string(off) == "1";
    if (m.disabled) {
        m.notice = "Безопасный режим · плагины выключены";
        return;
    }
    std::error_code ec;
    fs::create_directories(folder(), ec);
    fs::directory_iterator it(folder(), ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
        auto file = it->path();
        if (file.extension() != ".lua" || !fs::is_regular_file(it->symlink_status(ec)))
            continue;
        auto id = file.stem().string();
        if (!printable(id, 64) || id.front() == '.')
            continue;
        if (m.list.size() == limit) {
            m.notice = "Лимит 32 плагина";
            break;
        }
        Plugin p;
        p.file = file;
        p.source = read_file(file);
        p.card.reply = header(p.source, "type", "widget") == "reply";
        p.card.name = header(p.source, "name", id);
        p.card.description = header(p.source, "description", file.filename());
        if (p.card.reply) {
            auto values = header(p.source, "choices", "");
            if (!values.empty()) {
                gchar **parts = g_strsplit(values.c_str(), "|", -1);
                for (int j = 0; parts[j]; ++j) {
                    if (j >= 4 || !printable(parts[j], 32) || g_utf8_strlen(parts[j], -1) > 10) {
                        p.card.choices.clear();
                        break;
                    }
                    p.card.choices.emplace_back(parts[j]);
                }
                g_strfreev(parts);
                if (p.card.choices.size() < 2) {
                    p.card.status = "Нужно 2–4 коротких варианта";
                    p.source.clear();
                    m.list.push_back(std::move(p));
                    continue;
                }
            }
        }
        if (p.source.empty()) {
            p.card.status = "Проверьте UTF-8 и размер файла";
        } else {
            auto *hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, p.source.data(), p.source.size());
            p.hash = hash;
            g_free(hash);
            auto state = read_file(state_file(p));
            if (state.size() == 68 && state[65] >= '0' && state[65] <= '3') {
                p.card.corner = state[65] - '0';
                if (p.card.reply && size_t(p.card.corner) >= p.card.choices.size())
                    p.card.corner = 0;
                if (state.substr(0, 64) != p.hash)
                    p.card.status = "Файл изменён · включите заново";
                else if (state[67] == '1') {
                    const auto now = Clock::now();
                    p.started = now;
                    for (const auto &old : previous)
                        if (old.card.enabled && old.file == file && old.hash == p.hash)
                            p.started = old.started;
                    p.card.enabled = true;
                    if (!run(p, now))
                        fail(p);
                }
            }
        }
        m.list.push_back(std::move(p));
    }
    if (ec)
        m.notice = "Не удалось открыть папку";
    std::sort(m.list.begin(), m.list.end(), [](auto &a, auto &b) { return a.file < b.file; });
}
void toggle(int i) {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    if (i < 0 || size_t(i) >= m.list.size())
        return;
    auto &p = m.list[i];
    if (p.source.empty())
        return;
    if (!p.card.enabled) {
        if (read_file(p.file) != p.source) {
            p.card.status = "Обновите список";
            return;
        }
        p.started = Clock::now();
        if (!run(p, p.started)) {
            fail(p);
            return;
        }
    }
    save(p, !p.card.enabled, p.card.corner);
}
std::string reply(int i) {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    if (i < 0 || size_t(i) >= m.list.size())
        return {};
    auto &p = m.list[i];
    if (!p.card.enabled || !p.card.reply)
        return {};
    if (!run(p, Clock::now())) {
        fail(p);
        return {};
    }
    return p.text;
}
void move(int i) {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    if (i >= 0 && size_t(i) < m.list.size()) {
        auto &p = m.list[i];
        int count = p.card.reply ? static_cast<int>(p.card.choices.size()) : 4;
        if (p.card.enabled && count)
            save(p, true, (p.card.corner + 1) % count);
    }
}
void open_folder() {
    auto dir = folder();
    std::error_code ec;
    if (fs::is_symlink(dir, ec)) {
        auto &m = manager();
        std::lock_guard lock(m.mutex);
        m.notice = "Недопустимая ссылка вместо папки";
        return;
    }
    auto path = fs::absolute(dir).string();
    gchar exe[] = "xdg-open";
    gchar *args[] = {exe, path.data(), nullptr};
    auto env = g_environ_unsetenv(g_get_environ(), "LD_PRELOAD");
    env = g_environ_unsetenv(env, "LD_LIBRARY_PATH");
    if (!g_spawn_async(nullptr, args, env, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr)) {
        auto &m = manager();
        std::lock_guard lock(m.mutex);
        m.notice = "Не найден xdg-open";
    }
    g_strfreev(env);
}
Catalog catalog() {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    Catalog c;
    c.notice = m.notice;
    for (auto &p : m.list)
        c.cards.push_back(p.card);
    if (c.notice.empty())
        c.notice = c.cards.empty() ? "Добавьте .lua в папку и обновите список"
                                   : "Включайте только проверенные файлы .lua";
    return c;
}
bool active() {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    return std::any_of(m.list.begin(), m.list.end(), [](auto &p) { return p.card.enabled && !p.card.reply; });
}
bool update() {
    auto &m = manager();
    std::lock_guard lock(m.mutex);
    auto now = Clock::now();
    if (!m.dirty && now < m.next)
        return false;
    m.dirty = false;
    m.next = now + std::chrono::seconds(1);
    std::vector<Label> next;
    for (auto &p : m.list)
        if (p.card.enabled && !p.card.reply) {
            if (!run(p, now)) {
                fail(p);
                continue;
            }
            next.push_back({p.text, p.card.corner});
        }
    if (next == labels())
        return false;
    labels() = std::move(next);
    return true;
}
void draw(cairo_t *cr, int w, int h) {
    int offsets[4] = {};
    for (auto &l : labels()) {
        int c = l.corner;
        int offset = offsets[c]++ * 32;
        if (offset + 90 > h / 2)
            continue;
        cairo_save(cr);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 13);
        cairo_text_extents_t ext{};
        cairo_text_extents(cr, l.text.c_str(), &ext);
        double width = std::min(w / 2.0 - 20, ext.x_advance + 24);
        double x = c % 2 ? w - width - 12 : 12, y = c < 2 ? h - 46 - offset : 54 + offset;
        cairo_rectangle(cr, x, y, width, 26);
        cairo_clip(cr);
        cairo_set_source_rgba(cr, .06, .05, .09, .85);
        cairo_paint(cr);
        cairo_set_source_rgb(cr, 1, .95, .98);
        cairo_move_to(cr, x + 12, y + 18);
        cairo_show_text(cr, l.text.c_str());
        cairo_restore(cr);
    }
}
} // namespace wess::native::plugins
