#pragma once
#include <cairo/cairo.h>

namespace wess::native {
enum class BrandLabel { Title, Header, Footer, Compact, Shortcut, Credit };
// Использует текущий шрифт, цвет и позицию Cairo.
void draw_brand_label(cairo_t* cr, BrandLabel label);
}
