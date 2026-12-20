#include "message_log.hpp"
#include "chat_tools.hpp"
#include <algorithm>
#include <atomic>
#include <deque>
#include <filesystem>
#include <fstream>
#include <gio/gio.h>
#include <mutex>
#include <thread>
#include <vector>
namespace wess::native::messages {
namespace {
struct Change {
    std::string kind, previous, current;
};
struct Session {
    std::mutex mutex;
    unsigned generation = 0;
    bool running = false;
    std::atomic<bool> dirty = false;
    GSubprocess *child = nullptr;
    std::string channel, status = "Отключено";
    std::deque<Change> changes;
};
Session &session() {
    static auto *s = new Session;
    return *s;
}
std::string unpack(const char *value) {
    gsize n = 0;
    auto bytes = g_base64_decode(value, &n);
    std::string out;
    if (n && n <= 16384 && g_utf8_validate(reinterpret_cast<char *>(bytes), n, nullptr))
        out.assign(reinterpret_cast<char *>(bytes), n);
    g_free(bytes);
    return out;
}
void process(Session &s, const char *line) {
    gchar **args = g_strsplit(line, " ", 5);
    int n = g_strv_length(args);
    const std::string kind = n ? args[0] : "";
    if (kind == "live")
        s.status = "Подписка активна";
    else if (kind == "consent")
        s.status = "Подтвердите доступ в Discord";
    else if (kind == "authorize")
        s.status = "Discord не выдал разрешение RPC";
    else if (kind == "ipc")
        s.status = "Нет ответа Discord IPC";
    else if (kind == "exchange")
        s.status = "Ошибка OAuth · проверьте PKCE";
    else if (kind == "auth")
        s.status = "Нет доступа rpc / messages.read";
    else if (kind == "subscribe")
        s.status = "Discord не подтвердил подписку";
    else if (kind == "offline")
        s.status = "Соединение закрыто";
    else if ((kind == "deleted" && n == 3) || (kind == "edited" && n == 4)) {
        auto prev = unpack(args[2]);
        auto cur = n == 4 ? unpack(args[3]) : std::string{};
        if (!prev.empty() && (n == 3 || !cur.empty())) {
            s.changes.push_front({kind, std::move(prev), std::move(cur)});
            if (s.changes.size() > 50)
                s.changes.pop_back();
        }
    }
    g_strfreev(args);
    s.dirty = true;
}
void worker(unsigned generation) {
    auto &s = session();
    auto link = chat::clipboard_link();
    std::unique_lock lock(s.mutex);
    if (generation != s.generation)
        return;
    auto fail = [&](std::string message) {
        s.running = false;
        s.status = std::move(message);
        s.dirty = true;
    };
    if (!link.error.empty())
        return fail(link.error);
    auto last = link.text.rfind('/');
    auto first = link.text.rfind('/', last - 1) + 1;
    s.channel = link.text.substr(first, last - first);
    auto script_env = getenv("WESS_PHOENIX_RPC_MODULE");
    if (!script_env || !script_env[0])
        return fail("Нет модуля RPC · обновите лаунчер");
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(script_env, ec);
    if (ec || !std::filesystem::is_regular_file(st))
        return fail("Недопустимый модуль RPC");
    const auto script_canon = std::filesystem::canonical(script_env, ec);
    if (ec || script_canon.extension() != ".mjs")
        return fail("Недопустимый путь модуля RPC");
    const auto expected_env = getenv("WESS_PHOENIX_RPC_SHA256");
    const char* embedded_sha =
#ifdef WESS_EXPECTED_RPC_SHA256
        WESS_EXPECTED_RPC_SHA256;
#else
        "";
#endif
    const bool need_hash = (embedded_sha && embedded_sha[0]) || (expected_env && expected_env[0]);
    if (need_hash) {
        std::ifstream sf(script_canon, std::ios::binary | std::ios::ate);
        if (!sf)
            return fail("Не удалось прочитать модуль RPC");
        const auto sz = sf.tellg();
        if (sz <= 0 || sz > 256 * 1024)
            return fail("Недопустимый размер модуля RPC");
        sf.seekg(0, std::ios::beg);
        std::vector<char> bytes(static_cast<size_t>(sz));
        if (!sf.read(bytes.data(), sz))
            return fail("Ошибка чтения модуля RPC");
        gchar* actual = g_compute_checksum_for_data(
            G_CHECKSUM_SHA256, reinterpret_cast<const guchar*>(bytes.data()), bytes.size());
        bool ok_sha = (actual != nullptr);
        if (ok_sha && embedded_sha && embedded_sha[0])
            ok_sha = (g_ascii_strcasecmp(actual, embedded_sha) == 0);
        if (ok_sha && expected_env && expected_env[0])
            ok_sha = (g_ascii_strcasecmp(actual, expected_env) == 0);
        g_free(actual);
        if (!ok_sha)
            return fail("Нарушена целостность модуля RPC");
    }
    const std::string script_str = script_canon.string();
    auto flags = GSubprocessFlags(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                  G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    auto launcher = g_subprocess_launcher_new(flags);
    for (auto key : {"LD_PRELOAD", "LD_LIBRARY_PATH", "NODE_OPTIONS", "NODE_PATH", "NODE_DEBUG",
                     "NODE_EXTRA_CA_CERTS", "NODE_TLS_REJECT_UNAUTHORIZED", "NODE_USE_ENV_PROXY",
                     "NODE_REPL_EXTERNAL_MODULE", "NODE_PENDING_DEPRECATION", "NODE_REDIRECT_WARNINGS",
                     "SSLKEYLOGFILE"})
        g_subprocess_launcher_unsetenv(launcher, key);
    auto child =
        g_subprocess_launcher_spawn(launcher, nullptr, "/usr/bin/node", script_str.c_str(), s.channel.c_str(), nullptr);
    g_object_unref(launcher);
    if (!child)
        return fail("Не удалось запустить Node.js");
    s.child = child;
    s.status = "Подключение к Discord…";
    s.dirty = true;
    lock.unlock();
    auto raw_stream = g_subprocess_get_stdout_pipe(child);
    std::string line_buf;
    char chunk[2048];
    constexpr size_t kMaxLineBytes = 65536;
    for (;;) {
        gssize got = g_input_stream_read(raw_stream, chunk, sizeof(chunk), nullptr, nullptr);
        if (got <= 0) break;
        line_buf.append(chunk, static_cast<size_t>(got));
        size_t nl;
        while ((nl = line_buf.find('\n')) != std::string::npos) {
            if (nl <= kMaxLineBytes) {
                std::string line = line_buf.substr(0, nl);
                std::lock_guard guard(s.mutex);
                if (generation == s.generation)
                    process(s, line.c_str());
            }
            line_buf.erase(0, nl + 1);
        }
        if (line_buf.size() > kMaxLineBytes) {
            line_buf.clear();
            break;
        }
    }
    g_subprocess_wait(child, nullptr, nullptr);
    lock.lock();
    if (generation == s.generation) {
        s.child = nullptr;
        s.running = false;
        if (!g_subprocess_get_successful(child))
            s.status = "Процесс RPC завершился с ошибкой";
        s.dirty = true;
    }
    g_object_unref(child);
}
} // namespace
void start() {
    if (!chat::available())
        return;
    auto &s = session();
    std::lock_guard lock(s.mutex);
    if (s.running)
        return;
    s.running = true;
    s.status = "Проверка ссылки…";
    s.channel.clear();
    s.changes.clear();
    std::thread(worker, ++s.generation).detach();
}
void stop() {
    auto &s = session();
    std::lock_guard lock(s.mutex);
    ++s.generation;
    if (s.child)
        g_subprocess_force_exit(s.child);
    s.child = nullptr;
    s.running = false;
    s.status = "Отключено";
    s.changes.clear();
    s.channel.clear();
    s.dirty = true;
}
View view(int index) {
    auto &s = session();
    std::lock_guard lock(s.mutex);
    View v;
    v.running = s.running;
    v.status = s.status;
    v.channel = s.channel;
    v.count = s.changes.size();
    if (v.count) {
        auto &e = s.changes[std::clamp(index, 0, v.count - 1)];
        v.kind = e.kind;
        v.previous = e.previous;
        v.current = e.current;
    }
    return v;
}
bool refreshed() { return session().dirty.exchange(false); }
} // namespace wess::native::messages
