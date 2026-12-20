#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wess::native {

struct MemRange {
    uintptr_t start = 0;
    size_t size = 0;
    uint32_t flags = 0;  // PF_R, PF_W, PF_X
};

struct PhoenixTargets {
    uintptr_t pie_base = 0;

    // Встроенный JSON-файл Mana Theme в .rodata
    char* theme_json_ptr = nullptr;
    size_t theme_json_len = 0;

    // Функция инициализации OnceLock<BuiltInThemes> (парсит theme_json_ptr в буфер 0x30a0)
    // Сигнатура: void init_builtin_themes(void*** arg_box)
    // где *arg_box указывает на указатель буфера (обнуляется после чтения)
    void (*init_builtin_themes)(void***) = nullptr;

    // Статический глобал BUILTIN_THEMES в .bss (размер 0x30a0 + 4 байта флага OnceLock)
    uint8_t* builtin_themes_bss = nullptr;
    size_t builtin_themes_size = 0x30a0;
};

bool is_discord_phoenix_process();
PhoenixTargets scan_phoenix_binary();

}  // namespace wess::native
