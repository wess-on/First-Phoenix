#include "chat_tools.hpp"
#include "plugins.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
namespace fs = std::filesystem;
using namespace wess::native::plugins;
int main(int argc, char **argv) {
    using namespace wess::native::chat;
    assert(transform(Action::Quote, "один\nдва").text == "> один\n> два");
    assert(transform(Action::Code, "a+b").text == "```\na+b\n```");
    assert(!transform(Action::Code, "```").error.empty());
    assert(transform(Action::Clean, "https://a.org/ш?utm_medium=ads&x=3&gclid=q#part").text ==
           "https://a.org/ш?x=3#part");
    assert(transform(Action::Clean, "https://x.org/?fbclid=1#hi").text == "https://x.org/#hi");
    assert(!transform(Action::Clean, "file:///etc/hosts").error.empty());
    assert(!transform(Action::Save, std::string(16385, 'a')).error.empty());
    assert(!transform(Action::Save, std::string("a\0b", 3)).error.empty());
    assert(transform(Action::Plain,"сло\u200bво 👩‍💻").text=="слово 👩‍💻");
    assert(transform(Action::Count,"Привет мир").text=="Слов: 2   ·   Символов: 10");
    Bookmarks marks;
    for (int i = 0; i < 35; ++i)
        marks.add(std::to_string(i));
    assert(marks.all().size() == 30 && marks.all().back().versions.front().text == "5");
    marks.add("6");
    assert(marks.all().front().versions.front().text == "6" && marks.all().size() == 30);
    marks.erase(0);
    marks.erase(100);
    assert(marks.all().size() == 29);
    marks.clear();
    assert(marks.all().empty());
    const std::string dm = "https://discord.com/channels/@me/111111111111111111/222222222222222222";
    const std::string guild =
        "https://discord.com/channels/111111111111111111/333333333333333333/222222222222222222";
    marks.add("same");
    assert(!marks.link(0, "https://discord.com.evil/channels/@me/111111111111111111/222222222222222222"));
    assert(marks.link(0, dm + "?x=3") && marks.all()[0].link == dm);
    marks.add("same");
    assert(marks.link(0, guild));
    assert(marks.all().size() == 2);
    marks.add("same");
    assert(marks.link(0, dm));
    assert(marks.all().size() == 2 && marks.all()[0].versions.size() == 1);
    for (int i = 0; i < 12; i++) {
        marks.add("edit" + std::to_string(i));
        assert(marks.link(0, dm));
    }
    assert(marks.all()[0].versions.size() == 10 && marks.all()[0].versions.back().text == "edit2");
    assert(marks.all()[1].versions.front().text == "same");
    assert(!marks.revise(0, "edit11"));
    assert(marks.revise(0, "new") && marks.all()[0].versions.size() == 10);
    assert(marks.all()[0].versions[1].text == "edit11");
    assert(marks.all()[1].versions.size() == 1);
    assert(argc == 2);
    char temp[] = "/tmp/wess-plugins-XXXXXX";
    if (!mkdtemp(temp))
        return 1;
    auto dir = fs::path(temp) / "phoenix-plugins";
    auto original = fs::current_path();
    auto examples = fs::absolute(argv[1]);
    fs::current_path(temp);
    std::ofstream("mock-paste") << "#!/bin/sh\nprintf 'hello'\n";
    std::ofstream("mock-copy") << "#!/bin/sh\ncat > result\n";
    for (auto path : {"mock-paste", "mock-copy"})
        fs::permissions(path, fs::perms::owner_all);
    unsetenv("WESS_PLUGINS_OFF");
    auto wait = []() {
        for (int i = 0; i < 200 && view().busy; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        assert(!view().busy && refreshed());
    };
    execute(Action::Save);
    wait();
    assert(view().count == 1 && view().selected == "hello");
    std::ofstream("mock-paste") << "#!/bin/sh\nprintf '" << dm << "'\n";
    execute(Action::Link);
    wait();
    assert(view().link == dm && !fs::exists("result"));
    std::ofstream("mock-paste") << "#!/bin/sh\nprintf 'updated'\n";
    execute(Action::Revise);
    wait();
    assert(view().versions == 2 && view(0, 1).selected == "hello" && view().selected == "updated" &&
           !fs::exists("result"));
    std::ofstream("mock-paste") << "#!/bin/sh\nprintf 'hello'\n";
    execute(Action::Quote);
    wait();
    std::string result;
    std::getline(std::ifstream("result"), result);
    assert(result == "> hello");
    copy("Ответ");
    wait();
    std::getline(std::ifstream("result"), result);
    assert(result == "Ответ");
    clear();
    assert(view().count == 0);
    fs::current_path(original);
    setenv("WESS_NATIVE_CONFIG", (fs::path(temp) / "test.json").c_str(), 1);
    unsetenv("WESS_PLUGINS_OFF");
    reload();
    assert(catalog().cards.empty());
    for (auto &file : fs::directory_iterator(examples))
        fs::copy(file, dir / file.path().filename());
    reload();
    assert(!active() && catalog().cards.size() == 5);
    assert(catalog().cards[4].choices.size() == 4);
    toggle(4);
    assert(!active() && reply(4).starts_with("Встречаемся <t:"));
    auto before = reply(4);
    move(4);
    reload();
    assert(catalog().cards[4].corner == 1 && reply(4) != before);
    toggle(4);
    assert(catalog().cards[3].reply && reply(3).empty());
    toggle(3);
    assert(!active() && reply(3).starts_with("Сейчас занят"));
    assert(reply(0).empty() && reply(-1).empty());
    toggle(3);
    assert(reply(3).empty());
    for (int i = 0; i < 3; i++) {
        toggle(i);
        assert(catalog().cards[i].enabled);
    }
    move(1);
    assert(update());
    assert(!update());
    auto *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
    auto *cr = cairo_create(surface);
    draw(cr, 800, 600);
    assert(cairo_status(cr) == CAIRO_STATUS_SUCCESS);
    cairo_surface_flush(surface);
    auto *pixels = (uint32_t *)cairo_image_surface_get_data(surface);
    assert(pixels[560 * 800 + 14] && pixels[560 * 800 + 785]);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    reload();
    assert(catalog().cards[1].corner == 1 && catalog().cards[1].enabled);
    std::ofstream(dir / "clock.lua") << "return 'changed'";
    reload();
    assert(!catalog().cards[1].enabled && !catalog().cards[1].status.empty());
    toggle(1);
    toggle(1);
    assert(!catalog().cards[1].enabled);
    for (auto script :
         {"while true do end", "return os.date()", "return io.open('a')", "return package.path", "return (",
          "return 3", "local x='a' for i=1,30 do x=x..x end return x", "return '\\255'"}) {
        std::ofstream(dir / "clock.lua") << script;
        reload();
        toggle(1);
        auto cards = catalog().cards;
        assert(!cards[1].enabled && !cards[1].status.empty() && cards[0].enabled && cards[2].enabled);
    }
    fs::remove(dir / "clock.lua");
    reload();
    assert(catalog().cards.size() == 4);
    setenv("WESS_PLUGINS_OFF", "1", 1);
    reload();
    assert(!active() && catalog().cards.empty() && !available());
    assert(update());
    fs::remove_all(temp);
    std::cout << "Phoenix plugins OK\n";
}
