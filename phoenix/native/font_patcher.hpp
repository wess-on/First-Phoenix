#pragma once

#include "elf_scanner.hpp"
#include "theme_presets.hpp"

#include <cstdint>
#include <string>

namespace wess::native {

struct FontPatchResult {
    bool patched = false;
    std::string active_font = "discord";
    std::string font_file;
};

// Инициализируется один раз в конструкторе (ДО main()), пока GPUI ещё не загрузил шрифты.
// Находит вектор встроенных шрифтов Discord по сигнатуре (без хардкодных адресов) и при
// выбранном шрифте != "discord" подменяет слоты ggsans-400..800 на выбранный .ttf в RAM
// с перезаписью TTF-таблицы 'name' под семейство "gg sans".
FontPatchResult apply_font_patch_if_needed(const NativeConfig& cfg);

// Возвращает человекочитаемое название пресета шрифта.
const char* font_preset_label(const std::string& id);
std::string next_font_preset_id(const std::string& id);

}  // namespace wess::native
