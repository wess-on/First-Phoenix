#pragma once
#include <string>
#include <vector>

namespace wess::native::chat {
enum class Action { Save, Quote, Code, Clean, Link, Revise, Count, Plain };
struct Result {
    std::string text, error;
};
Result clipboard_link();
Result transform(Action action, const std::string &input);
struct Revision {
    std::string text, saved;
};
struct Entry {
    std::string link;
    std::vector<Revision> versions;
};
class Bookmarks {
    std::vector<Entry> items;

  public:
    void add(std::string text);
    bool revise(size_t index, std::string text);
    bool link(size_t index, const std::string &url);
    void erase(size_t index);
    void clear();
    const auto &all() const { return items; }
};
struct View {
    std::string notice;
    std::string selected;
    int count;
    bool busy;
    int versions = 0;
    std::string link, saved;
};
View view(int index = 0, int revision = 0);
bool available();
void execute(Action action, int index = 0);
void copy(std::string text);
void remove(size_t index);
void clear();
bool refreshed();
} // namespace wess::native::chat
