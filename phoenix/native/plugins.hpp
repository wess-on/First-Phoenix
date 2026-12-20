#pragma once
#include <cairo/cairo.h>
#include <string>
#include <vector>

namespace wess::native::plugins {
struct Card {
    std::string name, description, status;
    bool enabled = false, reply = false;
    int corner = 0;
    std::vector<std::string> choices;
};
struct Catalog {
    std::vector<Card> cards;
    std::string notice;
};
void reload();
void toggle(int index);
void move(int index);
std::string reply(int index);
void open_folder();
Catalog catalog();
bool active();
// Called by the FX thread. True only when the rendered content changed.
bool update();
void draw(cairo_t *cr, int width, int height);
} // namespace wess::native::plugins
