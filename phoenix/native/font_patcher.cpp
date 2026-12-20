// Нативная подмена встроенного шрифта Discord Phoenix (gg sans) в оперативной памяти.
// Файлы Discord на диске не изменяются. Поиск функции загрузки шрифтов идёт по уникальной
// байтовой сигнатуре (mov edi, 0x138; mov esi, 8 + Cow::Borrowed tag).
// Чтобы GPUI подхватил любой сторонний .ttf под именем "gg sans", пересобирается только
// таблица 'name' в heap-копии шрифта с пересчётом контрольных сумм SFNT.

#include "font_patcher.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <filesystem>
#include <fstream>
#include <glib.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace wess::native {

namespace {

struct CowSlice {
    int64_t tag;     // -1 = Cow::Borrowed
    const uint8_t* ptr;
    uint64_t len;
};

struct FontSlotBackup {
    CowSlice entries[13]{};
    bool valid = false;
};

// Глобальные данные живут до конца процесса (Rust держит &'static [u8])
FontSlotBackup g_orig_fonts;
std::vector<uint8_t> g_custom_regular;
std::vector<uint8_t> g_custom_bold;
std::vector<uint8_t> g_custom_ginto;
bool g_debug_fonts = false;

void* __attribute__((used)) fill_patched_fonts(CowSlice* out) {
    if (g_debug_fonts) {
        std::fprintf(stderr, "[wess-font] fill_patched_fonts CALLED (reg=%zu bold=%zu ginto=%zu)\n",
                     g_custom_regular.size(), g_custom_bold.size(), g_custom_ginto.size());
        std::fflush(stderr);
    }
    for (int i = 0; i < 13; ++i) {
        out[i] = g_orig_fonts.entries[i];
    }
    if (!g_custom_regular.empty()) {
        // Слоты 0..5: ggsans 400/500/600 (normal + italic)
        for (int i = 0; i < 6; ++i) {
            out[i].tag = -1;
            out[i].ptr = g_custom_regular.data();
            out[i].len = static_cast<uint64_t>(g_custom_regular.size());
        }
        // Слоты 6..9: ggsans 700/800 (bold / extrabold + italic)
        const std::vector<uint8_t>& b = g_custom_bold.empty() ? g_custom_regular : g_custom_bold;
        for (int i = 6; i < 10; ++i) {
            out[i].tag = -1;
            out[i].ptr = b.data();
            out[i].len = static_cast<uint64_t>(b.size());
        }
    }
    // Слот 12: ABC Ginto Discord Nord (крупные заголовки)
    if (!g_custom_ginto.empty()) {
        out[12].tag = -1;
        out[12].ptr = g_custom_ginto.data();
        out[12].len = static_cast<uint64_t>(g_custom_ginto.size());
    }
    return out;
}

uint16_t read_be16(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}
uint32_t read_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}
void write_be16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>((v >> 8) & 0xff);
    p[1] = static_cast<uint8_t>(v & 0xff);
}
void write_be32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xff);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xff);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xff);
    p[3] = static_cast<uint8_t>(v & 0xff);
}

uint32_t calc_sfnt_checksum(const uint8_t* data, size_t len) {
    uint32_t sum = 0;
    size_t i = 0;
    for (; i + 4 <= len; i += 4) {
        sum += read_be32(data + i);
    }
    if (i < len) {
        uint8_t tail[4]{};
        for (size_t k = 0; i + k < len; ++k) tail[k] = data[i + k];
        sum += read_be32(tail);
    }
    return sum;
}

std::vector<uint8_t> to_utf16be(const std::string& ascii) {
    std::vector<uint8_t> out;
    out.reserve(ascii.size() * 2);
    for (unsigned char c : ascii) {
        out.push_back(0);
        out.push_back(c);
    }
    return out;
}

// Переписывает таблицу 'name' у TTF-файла в памяти, чтобы семейство называлось "gg sans"
// (так GPUI/cosmic_text_system автоматически использует выбранный шрифт вместо встроенного).
bool rewrite_ttf_family(std::vector<uint8_t>& ttf, const std::string& fam,
                        const std::string& subfamily,
                        const std::string& full_name, const std::string& ps_name) {
    if (ttf.size() < 32) return false;
    // Только TrueType SFNT (0x00010000); OpenType CFF ('OTTO') и коллекции ('ttcf') безопасно пропускаем
    if (read_be32(ttf.data()) != 0x00010000u) return false;

    const uint16_t num_tables = read_be16(ttf.data() + 4);
    if (num_tables < 4 || num_tables > 64 || ttf.size() < 12u + num_tables * 16u) return false;

    int name_idx = -1;
    int head_idx = -1;
    for (uint16_t i = 0; i < num_tables; ++i) {
        const uint8_t* rec = ttf.data() + 12 + i * 16;
        if (std::memcmp(rec, "name", 4) == 0) name_idx = i;
        if (std::memcmp(rec, "head", 4) == 0) head_idx = i;
    }
    if (name_idx < 0 || head_idx < 0) return false;

    const uint32_t head_off = read_be32(ttf.data() + 12 + head_idx * 16 + 8);
    const uint32_t head_len = read_be32(ttf.data() + 12 + head_idx * 16 + 12);
    if (head_len < 12 || static_cast<size_t>(head_off) + head_len > ttf.size()) return false;

    struct NameRec { uint16_t platform, encoding, language, id; std::vector<uint8_t> bytes; };
    std::vector<NameRec> recs;

    auto add_pair = [&](uint16_t id, const std::string& s) {
        // platform 1 (Mac Roman)
        recs.push_back({1, 0, 0, id, std::vector<uint8_t>(s.begin(), s.end())});
        // platform 3 (Windows Unicode BMP UTF-16BE, en-US)
        recs.push_back({3, 1, 0x0409, id, to_utf16be(s)});
    };

    add_pair(1, fam);        // Family
    add_pair(2, subfamily);  // Subfamily
    add_pair(3, "wess:" + ps_name);
    add_pair(4, full_name);  // Full Name
    add_pair(6, ps_name);    // PostScript Name
    add_pair(16, fam);       // Typographic Family
    add_pair(17, subfamily); // Typographic Subfamily

    // Сортируем записи по (platform, encoding, language, id) согласно спецификации OpenType
    std::sort(recs.begin(), recs.end(), [](const NameRec& a, const NameRec& b) {
        if (a.platform != b.platform) return a.platform < b.platform;
        if (a.encoding != b.encoding) return a.encoding < b.encoding;
        if (a.language != b.language) return a.language < b.language;
        return a.id < b.id;
    });

    std::vector<uint8_t> str_pool;
    std::vector<uint8_t> name_tbl;
    name_tbl.resize(6 + recs.size() * 12, 0);
    write_be16(name_tbl.data() + 0, 0);  // format 0
    write_be16(name_tbl.data() + 2, static_cast<uint16_t>(recs.size()));
    write_be16(name_tbl.data() + 4, static_cast<uint16_t>(6 + recs.size() * 12));

    for (size_t i = 0; i < recs.size(); ++i) {
        if (recs[i].bytes.size() > 65535 || str_pool.size() > 65535) return false;
        uint8_t* p = name_tbl.data() + 6 + i * 12;
        write_be16(p + 0, recs[i].platform);
        write_be16(p + 2, recs[i].encoding);
        write_be16(p + 4, recs[i].language);
        write_be16(p + 6, recs[i].id);
        write_be16(p + 8, static_cast<uint16_t>(recs[i].bytes.size()));
        write_be16(p + 10, static_cast<uint16_t>(str_pool.size()));
        str_pool.insert(str_pool.end(), recs[i].bytes.begin(), recs[i].bytes.end());
    }
    name_tbl.insert(name_tbl.end(), str_pool.begin(), str_pool.end());

    // Выравниваем размер TTF до 4 байт и дописываем новую таблицу 'name'
    while (ttf.size() % 4 != 0) ttf.push_back(0);
    const uint32_t new_name_off = static_cast<uint32_t>(ttf.size());
    const uint32_t new_name_len = static_cast<uint32_t>(name_tbl.size());
    ttf.insert(ttf.end(), name_tbl.begin(), name_tbl.end());
    while (ttf.size() % 4 != 0) ttf.push_back(0);

    uint8_t* nrec = ttf.data() + 12 + name_idx * 16;
    write_be32(nrec + 4, calc_sfnt_checksum(name_tbl.data(), name_tbl.size()));
    write_be32(nrec + 8, new_name_off);
    write_be32(nrec + 12, new_name_len);

    // Пересчитываем checkSumAdjustment в таблице 'head'
    write_be32(ttf.data() + head_off + 8, 0);
    uint32_t whole = calc_sfnt_checksum(ttf.data(), ttf.size());
    write_be32(ttf.data() + head_off + 8, 0xB1B0AFBAu - whole);
    return true;
}

bool read_file_bytes(const std::string& path, std::vector<uint8_t>& out) {
    std::error_code ec;
    const auto st = std::filesystem::symlink_status(path, ec);
    if (ec || !std::filesystem::is_regular_file(st)) return false;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    std::streamsize sz = f.tellg();
    if (sz < 1024 || sz > 24 * 1024 * 1024) return false;
    f.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(sz));
    return f.read(reinterpret_cast<char*>(out.data()), sz).good();
}

std::string run_fc_match(const char* query) {
    if (!query || !query[0]) return "";
    gchar exe[] = "/usr/bin/fc-match";
    gchar fmt_flag[] = "-f";
    gchar fmt_val[] = "%{file}";
    gchar* argv[] = {exe, fmt_flag, fmt_val, const_cast<gchar*>(query), nullptr};
    gchar** env = g_environ_unsetenv(g_get_environ(), "LD_PRELOAD");
    env = g_environ_unsetenv(env, "LD_LIBRARY_PATH");
    gchar* out_buf = nullptr;
    gint exit_status = -1;
    std::string out;
    if (g_spawn_sync(nullptr, argv, env, G_SPAWN_STDERR_TO_DEV_NULL,
                     nullptr, nullptr, &out_buf, nullptr, &exit_status, nullptr) &&
        exit_status == 0 && out_buf) {
        out = out_buf;
        size_t nl = out.find_first_of("\r\n");
        if (nl != std::string::npos) out.resize(nl);
    }
    g_free(out_buf);
    g_strfreev(env);
    return out;
}

bool resolve_font_files(const std::string& id, std::string& out_reg, std::string& out_bold) {
    out_reg.clear();
    out_bold.clear();
    if (id == "discord" || id.empty()) return false;

    if (id == "custom") {
        std::filesystem::path dir = std::filesystem::path(default_config_path()).parent_path() / "fonts";
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) return false;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".ttf") {
                out_reg = entry.path().string();
                break;
            }
        }
        return !out_reg.empty();
    }

    if (id == "mono") {
        out_reg = run_fc_match("JetBrainsMono Nerd Font:style=Regular");
        out_bold = run_fc_match("JetBrainsMono Nerd Font:style=Bold");
    } else if (id == "iosevka") {
        out_reg = run_fc_match("Iosevka Nerd Font:style=Regular");
        out_bold = run_fc_match("Iosevka Nerd Font:style=Bold");
    } else if (id == "google") {
        out_reg = run_fc_match("Google Sans:style=Regular");
        out_bold = run_fc_match("Google Sans:style=Bold");
    } else if (id == "sans") {
        out_reg = run_fc_match("Adwaita Sans:style=Regular");
    } else if (id == "serif") {
        out_reg = run_fc_match("Noto Serif:style=Regular");
        out_bold = run_fc_match("Noto Serif:style=Bold");
    } else {
        return false;
    }

    // Проверяем, что файл существует и заканчивается на .ttf
    std::error_code ec;
    if (out_reg.empty() || !std::filesystem::exists(out_reg, ec)) return false;
    if (out_bold.empty() || !std::filesystem::exists(out_bold, ec)) out_bold = out_reg;
    return true;
}

struct RxRange { uintptr_t start = 0; size_t size = 0; };

int rx_cb(struct dl_phdr_info* info, size_t, void* data) {
    auto* vec = static_cast<std::vector<RxRange>*>(data);
    if (info->dlpi_name && info->dlpi_name[0] != '\0') return 0;
    uintptr_t base = static_cast<uintptr_t>(info->dlpi_addr);
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type == PT_LOAD && (ph.p_flags & PF_X) != 0) {
            vec->push_back({base + ph.p_vaddr, static_cast<size_t>(ph.p_memsz)});
        }
    }
    return 1;
}

// Ищет начало блока записи 13 Cow::Borrowed слотов и парсит исходные (ptr, len)
bool find_and_backup_font_loader(uintptr_t& out_patch_start, uintptr_t& out_patch_end) {
    std::vector<RxRange> ranges;
    dl_iterate_phdr(rx_cb, &ranges);

    // Сигнатура: mov edi, 0x138; mov esi, 0x8
    static constexpr uint8_t kSig[] = {0xbf, 0x38, 0x01, 0x00, 0x00, 0xbe, 0x08, 0x00, 0x00, 0x00};

    for (const auto& r : ranges) {
        const auto* base = reinterpret_cast<const uint8_t*>(r.start);
        size_t pos = 0;
        while (pos + sizeof(kSig) + 0x200 <= r.size) {
            const void* hit = memmem(base + pos, r.size - pos, kSig, sizeof(kSig));
            if (!hit) break;
            size_t off = static_cast<const uint8_t*>(hit) - base;
            // Ищем mov qword ptr [rax], -1 (48 c7 00 ff ff ff ff) в пределах 64 байт
            static constexpr uint8_t kCowTag[] = {0x48, 0xc7, 0x00, 0xff, 0xff, 0xff, 0xff};
            const void* tag_hit = memmem(base + off, 64, kCowTag, sizeof(kCowTag));
            if (!tag_hit) {
                pos = off + 1;
                continue;
            }
            size_t start_off = static_cast<const uint8_t*>(tag_hit) - base;

            // Ищем конец блока: mov qword ptr [rbx], 0xd (48 c7 03 0d 00 00 00)
            static constexpr uint8_t kEnd[] = {0x48, 0xc7, 0x03, 0x0d, 0x00, 0x00, 0x00};
            const void* end_hit = memmem(base + start_off, 0x200, kEnd, sizeof(kEnd));
            if (!end_hit) {
                pos = off + 1;
                continue;
            }
            size_t end_off = static_cast<const uint8_t*>(end_hit) - base;

            // Парсим все 13 lea rcx, [rip + disp32] (48 8d 0d xx xx xx xx) и mov qword [rax+...], imm32 (48 c7 ...)
            std::vector<const uint8_t*> ptrs;
            std::vector<uint64_t> lens;
            for (size_t p = start_off; p + 7 <= end_off; ++p) {
                if (base[p] == 0x48 && base[p + 1] == 0x8d && base[p + 2] == 0x0d) {
                    int32_t disp = 0;
                    std::memcpy(&disp, base + p + 3, 4);
                    uintptr_t target = static_cast<uintptr_t>(static_cast<intptr_t>(r.start + p + 7) + disp);
                    ptrs.push_back(reinterpret_cast<const uint8_t*>(target));
                    p += 6;
                } else if (base[p] == 0x48 && base[p + 1] == 0xc7 &&
                           (base[p + 2] == 0x40 || base[p + 2] == 0x80)) {
                    int imm_off = (base[p + 2] == 0x40) ? 4 : 7;
                    if (p + imm_off + 4 <= end_off) {
                        uint32_t val = 0;
                        std::memcpy(&val, base + p + imm_off, 4);
                        if (val != 0xffffffffu) {
                            lens.push_back(static_cast<uint64_t>(val));
                        }
                        p += static_cast<size_t>(imm_off + 3);
                    }
                }
            }

            if (ptrs.size() == 13 && lens.size() == 13) {
                for (int i = 0; i < 13; ++i) {
                    g_orig_fonts.entries[i].tag = -1;
                    g_orig_fonts.entries[i].ptr = ptrs[i];
                    g_orig_fonts.entries[i].len = lens[i];
                }
                g_orig_fonts.valid = true;
                out_patch_start = r.start + start_off;
                out_patch_end = r.start + end_off;
                return true;
            }
            pos = off + 1;
        }
    }
    return false;
}

}  // namespace

const char* font_preset_label(const std::string& id) {
    if (id == "google") return "Google Sans";
    if (id == "sans") return "Adwaita Sans";
    if (id == "mono") return "JetBrains Mono";
    if (id == "iosevka") return "Iosevka Nerd";
    if (id == "serif") return "Noto Serif";
    if (id == "custom") return "Свой (.ttf)";
    return "Discord (gg sans)";
}

std::string next_font_preset_id(const std::string& id) {
    static constexpr const char* kIds[] = {"discord", "google", "sans", "mono", "iosevka", "serif", "custom"};
    for (size_t i = 0; i < 7; ++i) {
        if (id == kIds[i]) return kIds[(i + 1) % 7];
    }
    return "discord";
}

FontPatchResult apply_font_patch_if_needed(const NativeConfig& cfg) {
    if (const char* dbg = std::getenv("WESS_NATIVE_DEBUG"); dbg && dbg[0] == '1') {
        g_debug_fonts = true;
    }
    FontPatchResult res;
    res.active_font = cfg.font.empty() ? "discord" : cfg.font;
    if (res.active_font == "discord") return res;

    std::string reg_path, bold_path;
    if (!resolve_font_files(res.active_font, reg_path, bold_path)) {
        return res;
    }

    std::vector<uint8_t> reg_raw, bold_raw;
    if (!read_file_bytes(reg_path, reg_raw)) return res;

    std::vector<uint8_t> reg_bytes = reg_raw;
    if (!rewrite_ttf_family(reg_bytes, "gg sans", "Regular", "gg sans Normal", "ggsans-Normal")) return res;

    std::vector<uint8_t> bold_bytes;
    bool have_bold = (!bold_path.empty() && bold_path != reg_path && read_file_bytes(bold_path, bold_raw));
    if (have_bold) {
        bold_bytes = bold_raw;
        if (!rewrite_ttf_family(bold_bytes, "gg sans", "Bold", "gg sans Bold", "ggsans-Bold")) {
            bold_bytes.clear();
        }
    }

    std::vector<uint8_t> ginto_bytes = have_bold ? bold_raw : reg_raw;
    if (!rewrite_ttf_family(ginto_bytes, "ABC Ginto Discord Nord", "Bold",
                            "ABC Ginto Discord Nord Bold", "ABCGintoDiscordNord-Bold")) {
        ginto_bytes.clear();
    }

    uintptr_t patch_start = 0, patch_end = 0;
    if (!find_and_backup_font_loader(patch_start, patch_end) || patch_end - patch_start < 32) {
        return res;
    }

    g_custom_regular = std::move(reg_bytes);
    g_custom_bold = std::move(bold_bytes);
    g_custom_ginto = std::move(ginto_bytes);

    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) return res;
    uintptr_t aligned = patch_start & ~static_cast<uintptr_t>(page_size - 1);
    size_t len = ((patch_end - aligned) + page_size - 1) & ~static_cast<size_t>(page_size - 1);

    if (mprotect(reinterpret_cast<void*>(aligned), len, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        return res;
    }

    // Стаб (21 байт):
    //   mov rdi, rax                 (48 89 c7)
    //   movabs r11, &fill_patched_fonts (49 bb <u64>)
    //   call r11                     (41 ff d3)  -> возвращает rax (= out)
    //   jmp rel32 -> patch_end       (e9 <i32>)
    uint8_t* p = reinterpret_cast<uint8_t*>(patch_start);
    uint8_t stub[21];
    stub[0] = 0x48; stub[1] = 0x89; stub[2] = 0xc7;
    stub[3] = 0x49; stub[4] = 0xbb;
    uint64_t fn_addr = reinterpret_cast<uintptr_t>(&fill_patched_fonts);
    std::memcpy(stub + 5, &fn_addr, 8);
    stub[13] = 0x41; stub[14] = 0xff; stub[15] = 0xd3;
    stub[16] = 0xe9;
    int32_t rel = static_cast<int32_t>(static_cast<intptr_t>(patch_end) - static_cast<intptr_t>(patch_start + 21));
    std::memcpy(stub + 17, &rel, 4);

    std::memcpy(p, stub, sizeof(stub));
    std::memset(p + sizeof(stub), 0x90, (patch_end - patch_start) - sizeof(stub));
    __builtin___clear_cache(reinterpret_cast<char*>(patch_start), reinterpret_cast<char*>(patch_end));
    mprotect(reinterpret_cast<void*>(aligned), len, PROT_READ | PROT_EXEC);

    res.patched = true;
    res.font_file = reg_path;
    return res;
}

}  // namespace wess::native
