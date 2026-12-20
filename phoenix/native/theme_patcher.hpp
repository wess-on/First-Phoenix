#pragma once

#include "elf_scanner.hpp"
#include "theme_presets.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wess::native {

struct TokenSlot {
    std::string theme_id;   // "dark", "light", "midnight", "darker"
    std::string token_name; // например "background-base-lowest"
    size_t hex_offset = 0;  // смещение 8 hex-символов (после '#') внутри theme_json_ptr
    uint8_t orig_r = 0;
    uint8_t orig_g = 0;
    uint8_t orig_b = 0;
    uint8_t orig_a = 0;
};

class ThemePatcher {
public:
    bool init(const PhoenixTargets& targets);
    bool apply(const NativeConfig& cfg);

    size_t slot_count() const { return slots_.size(); }
    bool can_hot_reload() const {
        return targets_.init_builtin_themes != nullptr && targets_.builtin_themes_bss != nullptr;
    }

private:
    PhoenixTargets targets_;
    std::string original_json_;
    std::vector<TokenSlot> slots_;
    bool initialized_ = false;

    bool write_rodata_json(const std::string& patched);
    bool refresh_runtime_table();
};

}  // namespace wess::native
