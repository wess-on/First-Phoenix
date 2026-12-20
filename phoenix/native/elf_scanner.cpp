#include "elf_scanner.hpp"

#include <cstring>
#include <elf.h>
#include <fstream>
#include <link.h>
#include <string>
#include <unistd.h>

namespace wess::native {

namespace {

struct ScanCtx {
    uintptr_t pie_base = 0;
    std::vector<MemRange> ro_ranges;
    std::vector<MemRange> rx_ranges;
    std::vector<MemRange> rw_ranges;
    bool found_main = false;
};

int phdr_callback(struct dl_phdr_info* info, size_t /*size*/, void* data) {
    auto* ctx = static_cast<ScanCtx*>(data);
    // Главный исполняемый файл всегда имеет пустое имя dlpi_name
    if (ctx->found_main) return 0;
    if (info->dlpi_name != nullptr && info->dlpi_name[0] != '\0') return 0;

    ctx->found_main = true;
    ctx->pie_base = static_cast<uintptr_t>(info->dlpi_addr);

    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr)& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD || ph.p_memsz == 0) continue;

        MemRange r;
        r.start = ctx->pie_base + ph.p_vaddr;
        r.size = ph.p_memsz;
        r.flags = ph.p_flags;

        if ((ph.p_flags & PF_X) != 0) {
            ctx->rx_ranges.push_back(r);
        } else if ((ph.p_flags & PF_W) != 0) {
            ctx->rw_ranges.push_back(r);
        } else if ((ph.p_flags & PF_R) != 0) {
            ctx->ro_ranges.push_back(r);
        }
    }
    return 1;
}

bool addr_in_ranges(uintptr_t addr, size_t len, const std::vector<MemRange>& ranges) {
    for (const auto& r : ranges) {
        if (addr >= r.start && addr + len <= r.start + r.size) return true;
    }
    return false;
}

}  // namespace

bool is_discord_phoenix_process() {
    // Проверяем реальный путь бинарника через /proc/self/exe, а не /proc/self/comm:
    // при перезапуске через execl("/proc/self/exe", ...) comm становится "exe"!
    char buf[4096]{};
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        const std::string exe_path(buf, static_cast<size_t>(n));
        const size_t sl = exe_path.find_last_of('/');
        const std::string base = (sl != std::string::npos) ? exe_path.substr(sl + 1) : exe_path;
        return base == "discord-phoenix";
    }
    std::ifstream f("/proc/self/comm");
    std::string comm;
    if (!std::getline(f, comm)) return false;
    return comm.find("discord-phoenix") != std::string::npos;
}

PhoenixTargets scan_phoenix_binary() {
    PhoenixTargets out;
    ScanCtx ctx;
    dl_iterate_phdr(phdr_callback, &ctx);
    if (!ctx.found_main) return out;
    out.pie_base = ctx.pie_base;

    // 1. Ищем встроенный JSON Mana Theme в read-only сегменте (.rodata)
    static constexpr const char kMarker[] = "\"generated\": \"mana-gpui/tools/gen_tokens.py; do not edit\"";
    static constexpr size_t kMarkerLen = sizeof(kMarker) - 1;
    static constexpr const char kEndMarker[] = "built-in theme file parses";
    static constexpr size_t kEndMarkerLen = sizeof(kEndMarker) - 1;

    for (const auto& ro : ctx.ro_ranges) {
        const auto* base = reinterpret_cast<const uint8_t*>(ro.start);
        const void* hit = memmem(base, ro.size, kMarker, kMarkerLen);
        if (!hit) continue;

        const auto* marker_ptr = static_cast<const uint8_t*>(hit);
        // Идём назад до открывающей '{' корневого JSON-объекта (макс. 512 байт)
        const uint8_t* start = marker_ptr;
        const uint8_t* min_back = (marker_ptr - base > 512) ? (marker_ptr - 512) : base;
        while (start > min_back && *start != '{') --start;
        if (*start != '{') continue;

        // Идём вперёд до строки-якоря "built-in theme file parses" (макс. 1 МБ)
        size_t max_fwd = std::min<size_t>(static_cast<size_t>((base + ro.size) - marker_ptr), 1024 * 1024);
        const void* end_hit = memmem(marker_ptr, max_fwd, kEndMarker, kEndMarkerLen);
        if (!end_hit) continue;

        const auto* end = static_cast<const uint8_t*>(end_hit);
        out.theme_json_ptr = reinterpret_cast<char*>(const_cast<uint8_t*>(start));
        out.theme_json_len = static_cast<size_t>(end - start);
        break;
    }

    if (!out.theme_json_ptr || out.theme_json_len < 1024) {
        return out;
    }

    // 2. Ищем в .text:
    //    (a) lea rsi, [rip + disp32] -> theme_json_ptr (48 8d 35 xx xx xx xx) -> пролог init_builtin_themes
    //    (b) imul rcx, rax, 0xc28; lea rax, [rip + disp32] -> BUILTIN_THEMES в .bss
    const uintptr_t json_addr = reinterpret_cast<uintptr_t>(out.theme_json_ptr);

    for (const auto& rx : ctx.rx_ranges) {
        const auto* tx = reinterpret_cast<const uint8_t*>(rx.start);
        const size_t sz = rx.size;

        for (size_t i = 0; i + 14 <= sz; ++i) {
            // (a) Поиск init_builtin_themes через xref на theme_json_ptr
            if (!out.init_builtin_themes && tx[i] == 0x48 && tx[i + 1] == 0x8d && tx[i + 2] == 0x35) {
                int32_t disp = 0;
                std::memcpy(&disp, tx + i + 3, 4);
                uintptr_t target = static_cast<uintptr_t>(static_cast<intptr_t>(rx.start + i + 7) + disp);
                if (target == json_addr) {
                    // Ищем пролог функции push r15; push r14; push rbx (41 57 41 56 53) в пределах 256 байт назад
                    size_t back_limit = (i > 256) ? (i - 256) : 0;
                    for (size_t p = i; p > back_limit + 5; --p) {
                        if (tx[p - 5] == 0x41 && tx[p - 4] == 0x57 &&
                            tx[p - 3] == 0x41 && tx[p - 2] == 0x56 && tx[p - 1] == 0x53) {
                            out.init_builtin_themes = reinterpret_cast<void (*)(void***)>(rx.start + p - 5);
                            break;
                        }
                    }
                }
            }

            // (b) Поиск BUILTIN_THEMES через imul rcx, rax, 0xc28 (48 69 c8 28 0c 00 00) + lea rax, [rip+disp32] (48 8d 05)
            if (!out.builtin_themes_bss &&
                tx[i] == 0x48 && tx[i + 1] == 0x69 && tx[i + 2] == 0xc8 &&
                tx[i + 3] == 0x28 && tx[i + 4] == 0x0c && tx[i + 5] == 0x00 && tx[i + 6] == 0x00 &&
                tx[i + 7] == 0x48 && tx[i + 8] == 0x8d && tx[i + 9] == 0x05) {
                int32_t disp = 0;
                std::memcpy(&disp, tx + i + 10, 4);
                uintptr_t target = static_cast<uintptr_t>(static_cast<intptr_t>(rx.start + i + 14) + disp);
                if (addr_in_ranges(target, out.builtin_themes_size + 4, ctx.rw_ranges)) {
                    out.builtin_themes_bss = reinterpret_cast<uint8_t*>(target);
                }
            }

            if (out.init_builtin_themes && out.builtin_themes_bss) break;
        }
        if (out.init_builtin_themes && out.builtin_themes_bss) break;
    }

    return out;
}

}  // namespace wess::native
