#include "chat_tools.hpp"
#include <algorithm>
#include <atomic>
#include <fcntl.h>
#include <glib.h>
#include <mutex>
#include <signal.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace wess::native::chat {
namespace {
#ifdef WESS_MOCK_CLIPBOARD
const auto paste_bin = "./mock-paste";
const auto copy_bin = "./mock-copy";
#else
constexpr auto paste_bin = "/usr/bin/wl-paste";
constexpr auto copy_bin = "/usr/bin/wl-copy";
#endif
constexpr size_t maxBytes = 16384;
std::string clean(const std::string &input) {
    auto begin = input.find('?'), end = input.find('#');
    if (begin == std::string::npos || begin > end)
        return input;
    auto out = input.substr(0, begin);
    bool first = true;
    while (begin < input.size() && begin < end) {
        auto next = std::min(input.find('&', begin + 1), end);
        auto part = input.substr(begin + 1, next - begin - 1);
        auto key = part.substr(0, part.find('='));
        for (auto &c : key)
            c = g_ascii_tolower(c);
        if (!key.starts_with("utm_") && key != "fbclid" && key != "gclid" && key != "msclkid" &&
            key != "igshid") {
            out += first ? '?' : '&';
            out += part;
            first = false;
        }
        begin = next;
    }
    if (end != std::string::npos)
        out += input.substr(end);
    return out;
}
struct State {
    std::mutex mutex;
    Bookmarks bookmarks;
    std::string notice;
    bool busy = false;
    std::atomic<bool> dirty = false;
};
State &state() {
    static auto *s = new State;
    return *s;
}

// No shell, no clipboard contents in arguments or logs. Bound the reader even for huge selections.
Result paste() {
    auto env = g_environ_unsetenv(g_get_environ(), "LD_PRELOAD");
    env = g_environ_unsetenv(env, "LD_LIBRARY_PATH");
    const char *argv[] = {"/usr/bin/timeout", "-k", "1", "2", paste_bin, "-n", "-t", "text", nullptr};
    GPid pid;
    int fd;
    bool ok = g_spawn_async_with_pipes(nullptr, const_cast<char **>(argv), env,
                                       GSpawnFlags(G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDERR_TO_DEV_NULL),
                                       nullptr, nullptr, &pid, nullptr, &fd, nullptr, nullptr);
    g_strfreev(env);
    if (!ok)
        return {{}, "Нужен wl-clipboard"};
    std::string data;
    char buf[2048];
    while (data.size() <= maxBytes) {
        auto n = read(fd, buf, sizeof(buf));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            if (n < 0)
                data.clear();
            break;
        }
        data.append(buf, n);
    }
    close(fd);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            status = -1;
            break;
        }
    }
    g_spawn_close_pid(pid);
    if (data.size() > maxBytes)
        return {{}, "Лимит 16 КиБ"};
    if (status || data.empty())
        return {{}, "Скопируйте текст · нужен wl-clipboard"};
    return {std::move(data), {}};
}
bool put(const std::string &text) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0)
        return false;
    auto env = g_environ_unsetenv(g_get_environ(), "LD_PRELOAD");
    env = g_environ_unsetenv(env, "LD_LIBRARY_PATH");
    const char *argv[] = {"/usr/bin/timeout",         "-k",   "1", "2", copy_bin, "--type",
                          "text/plain;charset=utf-8", nullptr};
    GPid pid;
    bool ok = g_spawn_async_with_fds(nullptr, const_cast<char **>(argv), env, G_SPAWN_DO_NOT_REAP_CHILD,
                                     nullptr, nullptr, &pid, fds[0], -1, -1, nullptr);
    g_strfreev(env);
    close(fds[0]);
    if (!ok) {
        close(fds[1]);
        return false;
    }
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &mask, nullptr);
    size_t off = 0;
    while (off < text.size()) {
        auto n = write(fds[1], text.data() + off, text.size() - off);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        off += n;
    }
    close(fds[1]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            status = -1;
            break;
        }
    }
    g_spawn_close_pid(pid);
    return status == 0 && off == text.size();
}
void start(Action action, std::string text, int index = 0) {
    if (!available())
        return;
    auto &s = state();
    std::lock_guard lock(s.mutex);
    if (s.busy)
        return;
    s.busy = true;
    s.notice = "Обработка…";
    std::thread([action, index, text = std::move(text)] {
        bool save = text.empty() && action == Action::Save;
        Result r{text, {}};
        if (text.empty()) {
            r = paste();
            if (r.error.empty())
                r = transform(action, r.text);
        }
        if (!save && action != Action::Count && action != Action::Link && action != Action::Revise && r.error.empty() && !put(r.text))
            r.error = "Ошибка записи · нужен wl-clipboard";
        auto &s = state();
        std::lock_guard lock(s.mutex);
        if (!r.error.empty())
            s.notice = r.error;
        else if (action == Action::Count)
            s.notice=r.text;
        else if (action == Action::Revise) {
            s.notice =
                s.bookmarks.revise(index, std::move(r.text)) ? "Версия сохранена" : "Текст не изменился";
        } else if (action == Action::Link) {
            s.notice = s.bookmarks.link(index, r.text) ? "Ссылка сохранена" : "Выберите запись без ссылки";
        } else if (save) {
            s.bookmarks.add(std::move(r.text));
            s.notice = "Закладка добавлена до выхода";
        } else
            s.notice = "Скопировано · вставьте через Ctrl+V";
        s.busy = false;
        s.dirty = true;
    }).detach();
}
} // namespace
Result clipboard_link() {
    auto r = paste();
    return r.error.empty() ? transform(Action::Link, r.text) : r;
}
Result transform(Action a, const std::string &input) {
    if (input.empty() || input.size() > maxBytes || !g_utf8_validate(input.data(), input.size(), nullptr))
        return {{}, "Нужен текст UTF-8 до 16 КиБ"};
    if (a == Action::Link) {
        // Keep only an explicit Discord permalink. Never fetch the URL.
        auto url = input.substr(0, input.find_first_of("?#"));
        for (auto host : {"https://canary.discord.com/", "https://ptb.discord.com/"})
            if (url.starts_with(host))
                url = "https://discord.com/" + url.substr(std::string_view(host).size());
        if (!g_regex_match_simple(
                "\\Ahttps://discord[.]com/channels/(@me|[0-9]{15,20})/[0-9]{15,20}/[0-9]{15,20}\\z",
                url.c_str(), G_REGEX_DEFAULT, G_REGEX_MATCH_DEFAULT))
            return {{}, "Нужна ссылка на сообщение Discord"};
        return {url, {}};
    }
    if(a==Action::Count || a==Action::Plain){
        unsigned words=0,characters=0;
        bool word=false;
        std::string plain;
        for(auto ptr=input.c_str();*ptr;ptr=g_utf8_next_char(ptr)){
            auto c=g_utf8_get_char(ptr);
            if(!g_unichar_isspace(c)){
                if(!word)++words;
                word=true;
            }else word=false;
            ++characters;
            // Keep ZWJ/ZWNJ: they are meaningful in emoji and many writing systems.
            if(c==0xfeff || c==0x200b || c==0x2060 || c==0xad || (c>=0x202a && c<=0x202e) ||
               (c>=0x2066 && c<=0x2069))continue;
            plain.append(ptr,g_utf8_next_char(ptr)-ptr);
        }
        if(a==Action::Count)return {"Слов: "+std::to_string(words)+"   ·   Символов: "+std::to_string(characters),{}};
        if(plain.empty() || plain==input)return {{},"Нет текста для очистки"};
        return {plain,{}};
    }
    if (a == Action::Quote) {
        std::string out = "> ";
        for (char c : input) {
            out += c;
            if (c == '\n')
                out += "> ";
        }
        return {out, {}};
    }
    if (a == Action::Code) {
        if (input.find("```") != std::string::npos)
            return {{}, "В тексте уже есть блок кода"};
        return {"```\n" + input + "\n```", {}};
    }
    if (a == Action::Clean) {
        if (!(input.starts_with("https://") || input.starts_with("http://")) ||
            input.find_first_of(" \t\r\n") != std::string::npos ||
            !g_uri_is_valid(input.c_str(), G_URI_FLAGS_NONE, nullptr))
            return {{}, "Скопируйте одну HTTP(S) ссылку"};
        auto out = clean(input);
        if (out == input)
            return {{}, "Нет известных меток"};
        return {out, {}};
    }
    return {input, {}};
}
static std::string saved_time() {
    auto *now = g_date_time_new_now_local();
    auto *stamp = g_date_time_format(now, "%d.%m %H:%M:%S");
    std::string value = stamp;
    g_free(stamp);
    g_date_time_unref(now);
    return value;
}
void Bookmarks::add(std::string text) {
    if (!items.empty() && items.front().link.empty() && items.front().versions.front().text == text)
        return;
    items.insert(items.begin(), Entry{"", {{std::move(text), saved_time()}}});
    if (items.size() > 30) {
        // Prefer dropping unlinked clips when the list is full.
        auto it =
            std::find_if(items.rbegin(), items.rend() - 1, [](const Entry &e) { return e.link.empty(); });
        if (it == items.rend() - 1)
            items.pop_back();
        else
            items.erase(std::next(it).base());
    }
}
bool Bookmarks::revise(size_t index, std::string text) {
    if (index >= items.size() || items[index].link.empty())
        return false;
    auto &revisions = items[index].versions;
    if (revisions.front().text == text)
        return false;
    revisions.insert(revisions.begin(), Revision{std::move(text), saved_time()});
    if (revisions.size() > 10)
        revisions.resize(10);
    return true;
}
bool Bookmarks::link(size_t index, const std::string &url) {
    if (index >= items.size() || !items[index].link.empty())
        return false;
    auto parsed = transform(Action::Link, url);
    if (!parsed.error.empty())
        return false;
    auto &entry = items[index];
    auto it = std::find_if(items.begin(), items.end(), [&](const Entry &e) { return e.link == parsed.text; });
    if (it == items.end()) {
        entry.link = parsed.text;
        return true;
    }
    auto &revisions = it->versions;
    if (revisions.front().text != entry.versions.front().text)
        revisions.insert(revisions.begin(), std::move(entry.versions.front()));
    if (revisions.size() > 10)
        revisions.resize(10);
    entry = std::move(*it);
    items.erase(it);
    return true;
}
void Bookmarks::erase(size_t i) {
    if (i < items.size())
        items.erase(items.begin() + i);
}
void Bookmarks::clear() { items.clear(); }
bool available() {
    auto off = getenv("WESS_PLUGINS_OFF");
    return !off || std::string_view(off) != "1";
}
View view(int index, int revision) {
    auto &s = state();
    std::lock_guard lock(s.mutex);
    const auto &items = s.bookmarks.all();
    int count = static_cast<int>(items.size());
    View v{s.notice, {}, count, s.busy, 0, {}, {}};
    if (index >= 0 && count) {
        const auto &item = items[std::min(index, count - 1)];
        v.link = item.link;
        v.versions = static_cast<int>(item.versions.size());
        const auto &r = item.versions[std::clamp(revision, 0, v.versions - 1)];
        v.selected = r.text;
        v.saved = r.saved;
    }
    return v;
}
bool refreshed() { return state().dirty.exchange(false); }
void execute(Action a, int i) { start(a, {}, i); }
void copy(std::string text) {
    if (!text.empty())
        start(Action::Save, std::move(text));
}
void remove(size_t index) {
    auto &s = state();
    std::lock_guard lock(s.mutex);
    s.bookmarks.erase(index);
    s.notice = "Закладка удалена";
}
void clear() {
    auto &s = state();
    std::lock_guard lock(s.mutex);
    s.bookmarks.clear();
    s.notice.clear();
}
} // namespace wess::native::chat
