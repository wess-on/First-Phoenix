// Статичный Wayland wl_subsurface ПОД основным окном Discord (wl_subsurface_place_below).
// Декодирует JPEG/PNG через libjpeg/libpng с безопасной обработкой ошибок (setjmp),
// масштабирует в режиме cover, накладывает wallpaperDim и извлекает доминирующий цвет (autoAccent).

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "wallpaper.hpp"

#include <algorithm>
#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <jpeglib.h>
#include <mutex>
#include <png.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace wess::native {

namespace {

struct DecodedImg {
    int w = 0;
    int h = 0;
    std::vector<uint8_t> rgb;  // w * h * 3
    bool empty() const { return w <= 0 || h <= 0 || rgb.empty(); }
};

struct JpegErrMgr {
    jpeg_error_mgr pub;
    jmp_buf env;
};

void jpeg_err_exit(j_common_ptr cinfo) {
    auto* mgr = reinterpret_cast<JpegErrMgr*>(cinfo->err);
    longjmp(mgr->env, 1);
}

bool decode_jpeg(const std::string& path, DecodedImg& out) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;

    jpeg_decompress_struct cinfo{};
    JpegErrMgr jerr{};
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpeg_err_exit;

    if (setjmp(jerr.env)) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return false;
    }

    jpeg_create_decompress(&cinfo);
    jpeg_stdio_src(&cinfo, fp);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return false;
    }

    constexpr uint64_t kMaxPixels = 33554432ull;
    if (cinfo.image_width == 0 || cinfo.image_height == 0 ||
        cinfo.image_width > 8192 || cinfo.image_height > 8192 ||
        static_cast<uint64_t>(cinfo.image_width) * static_cast<uint64_t>(cinfo.image_height) > kMaxPixels) {
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return false;
    }

    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    const int w = static_cast<int>(cinfo.output_width);
    const int h = static_cast<int>(cinfo.output_height);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192 ||
        static_cast<uint64_t>(w) * static_cast<uint64_t>(h) > kMaxPixels) {
        jpeg_abort_decompress(&cinfo);
        jpeg_destroy_decompress(&cinfo);
        std::fclose(fp);
        return false;
    }

    out.w = w;
    out.h = h;
    out.rgb.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);

    while (cinfo.output_scanline < cinfo.output_height) {
        JSAMPROW row = out.rgb.data() + static_cast<size_t>(cinfo.output_scanline) * static_cast<size_t>(w) * 3;
        jpeg_read_scanlines(&cinfo, &row, 1);
    }

    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    std::fclose(fp);
    return true;
}

bool decode_png(const std::string& path, DecodedImg& out) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;

    uint8_t sig[8]{};
    if (std::fread(sig, 1, 8, fp) != 8 || png_sig_cmp(sig, 0, 8) != 0) {
        std::fclose(fp);
        return false;
    }

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) {
        std::fclose(fp);
        return false;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        std::fclose(fp);
        return false;
    }

    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return false;
    }

    png_init_io(png, fp);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);

    const png_uint_32 w = png_get_image_width(png, info);
    const png_uint_32 h = png_get_image_height(png, info);
    constexpr uint64_t kMaxPixels = 33554432ull;
    if (w == 0 || h == 0 || w > 8192 || h > 8192 ||
        static_cast<uint64_t>(w) * static_cast<uint64_t>(h) > kMaxPixels) {
        png_destroy_read_struct(&png, &info, nullptr);
        std::fclose(fp);
        return false;
    }

    const png_byte color_type = png_get_color_type(png, info);
    const png_byte bit_depth = png_get_bit_depth(png, info);

    if (bit_depth == 16) png_set_strip_16(png);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    // Убираем альфа-канал (подмешиваем к чёрному), чтобы на выходе всегда был RGB24
    png_color_16 black{0, 0, 0, 0, 0};
    png_set_background(png, &black, PNG_BACKGROUND_GAMMA_SCREEN, 0, 1.0);
    png_set_strip_alpha(png);
    png_read_update_info(png, info);

    out.w = static_cast<int>(w);
    out.h = static_cast<int>(h);
    out.rgb.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
    std::vector<png_bytep> rows(h);
    for (png_uint_32 y = 0; y < h; ++y) {
        rows[y] = out.rgb.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 3;
    }
    png_read_image(png, rows.data());
    png_destroy_read_struct(&png, &info, nullptr);
    std::fclose(fp);
    return true;
}

bool decode_image(const std::string& path, DecodedImg& out) {
    out = DecodedImg{};
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    uint8_t magic[8]{};
    size_t n = std::fread(magic, 1, sizeof(magic), fp);
    std::fclose(fp);
    if (n >= 8 && png_sig_cmp(magic, 0, 8) == 0) {
        return decode_png(path, out);
    }
    if (n >= 3 && magic[0] == 0xff && magic[1] == 0xd8 && magic[2] == 0xff) {
        return decode_jpeg(path, out);
    }
    return false;
}

void rgb_to_hsv(uint8_t r8, uint8_t g8, uint8_t b8, float& h, float& s, float& v) {
    const float r = r8 / 255.0f;
    const float g = g8 / 255.0f;
    const float b = b8 / 255.0f;
    const float mx = std::max({r, g, b});
    const float mn = std::min({r, g, b});
    const float d = mx - mn;
    v = mx;
    s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    h = 0.0f;
    if (d > 1e-5f) {
        if (mx == r) h = 60.0f * std::fmod((g - b) / d + (g < b ? 6.0f : 0.0f), 6.0f);
        else if (mx == g) h = 60.0f * ((b - r) / d + 2.0f);
        else h = 60.0f * ((r - g) / d + 4.0f);
        if (h < 0.0f) h += 360.0f;
    }
}

Rgb hsv_to_rgb(float h, float s, float v) {
    const float c = v * s;
    const float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    const float m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 60.0f) { r = c; g = x; }
    else if (h < 120.0f) { r = x; g = c; }
    else if (h < 180.0f) { g = c; b = x; }
    else if (h < 240.0f) { g = x; b = c; }
    else if (h < 300.0f) { r = x; b = c; }
    else { r = c; b = x; }
    return {
        static_cast<uint8_t>(std::clamp(std::lround((r + m) * 255.0f), 0l, 255l)),
        static_cast<uint8_t>(std::clamp(std::lround((g + m) * 255.0f), 0l, 255l)),
        static_cast<uint8_t>(std::clamp(std::lround((b + m) * 255.0f), 0l, 255l)),
    };
}

// Точный порт accentFromSource из Classic (24 корзины оттенков, вес = s * v)
Rgb compute_dominant_accent(const DecodedImg& img) {
    struct Bucket { float w = 0, h = 0, s = 0, v = 0; };
    Bucket b[24];
    const int step_x = std::max(1, img.w / 48);
    const int step_y = std::max(1, img.h / 48);
    for (int y = 0; y < img.h; y += step_y) {
        for (int x = 0; x < img.w; x += step_x) {
            const uint8_t* p = img.rgb.data() + (static_cast<size_t>(y) * img.w + x) * 3;
            float h, s, v;
            rgb_to_hsv(p[0], p[1], p[2], h, s, v);
            if (s < 0.25f || v < 0.25f) continue;
            float w = s * v;
            int idx = static_cast<int>(h / 15.0f) % 24;
            b[idx].w += w;
            b[idx].h += h * w;
            b[idx].s += s * w;
            b[idx].v += v * w;
        }
    }
    int best = 0;
    for (int i = 1; i < 24; ++i) {
        if (b[i].w > b[best].w) best = i;
    }
    if (b[best].w <= 0.0f) return {0xe5, 0xe7, 0xeb};
    const float bh = b[best].h / b[best].w;
    const float bs = std::clamp(b[best].s / b[best].w, 0.55f, 1.0f);
    const float bv = std::clamp(b[best].v / b[best].w, 0.85f, 1.0f);
    return hsv_to_rgb(bh, bs, bv);
}

struct WpShmBuf {
    struct wl_buffer* buf = nullptr;
    uint32_t* pixels = nullptr;
    size_t size = 0;
    int w = 0;
    int h = 0;
};

std::mutex g_wp_mu;
struct wl_display* g_dpy = nullptr;
struct wl_shm* g_shm = nullptr;
struct wl_surface* g_parent = nullptr;
struct wl_surface* g_wp_surf = nullptr;
struct wl_subsurface* g_wp_sub = nullptr;

WpShmBuf g_buf;
int g_win_w = 1280;
int g_win_h = 720;

DecodedImg g_img;
std::string g_loaded_path;
bool g_img_loaded = false;
bool g_wp_enabled = false;
int g_dim = 35;
Rgb g_solid_bg = {0x12, 0x12, 0x14};

// Состояние последнего отрисованного буфера, чтобы не перерисовывать лишний раз
int g_drawn_w = 0;
int g_drawn_h = 0;
bool g_drawn_wp = false;
int g_drawn_dim = -1;
std::string g_drawn_path;
Rgb g_drawn_bg = {0, 0, 0};

void destroy_buf() {
    if (g_buf.buf) { wl_buffer_destroy(g_buf.buf); g_buf.buf = nullptr; }
    if (g_buf.pixels) { munmap(g_buf.pixels, g_buf.size); g_buf.pixels = nullptr; }
    g_buf.w = 0; g_buf.h = 0; g_buf.size = 0;
}

bool ensure_buf(int w, int h) {
    if (g_buf.buf && g_buf.w == w && g_buf.h == h) return true;
    destroy_buf();
    if (!g_shm || w < 64 || h < 64) return false;
    const int stride = w * 4;
    const size_t size = static_cast<size_t>(stride) * static_cast<size_t>(h);
    int fd = memfd_create("wess-wp-shm", MFD_CLOEXEC);
    if (fd < 0) return false;
    if (ftruncate(fd, static_cast<off_t>(size)) != 0) { close(fd); return false; }
    void* mem = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) { close(fd); return false; }
    struct wl_shm_pool* pool = wl_shm_create_pool(g_shm, fd, static_cast<int32_t>(size));
    close(fd);
    if (!pool) { munmap(mem, size); return false; }
    g_buf.buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (!g_buf.buf) { munmap(mem, size); return false; }
    g_buf.pixels = static_cast<uint32_t*>(mem);
    g_buf.size = size;
    g_buf.w = w;
    g_buf.h = h;
    return true;
}

void draw_and_commit_locked(bool force) {
    if (!g_wp_surf || !g_wp_sub || !g_shm) return;
    if (!force &&
        g_drawn_w == g_win_w && g_drawn_h == g_win_h &&
        g_drawn_wp == g_wp_enabled &&
        g_drawn_dim == g_dim &&
        g_drawn_path == g_loaded_path &&
        g_drawn_bg.r == g_solid_bg.r && g_drawn_bg.g == g_solid_bg.g && g_drawn_bg.b == g_solid_bg.b) {
        return;
    }

    if (!ensure_buf(g_win_w, g_win_h)) return;

    const int w = g_win_w;
    const int h = g_win_h;
    uint32_t* dst = g_buf.pixels;

    if (g_wp_enabled && g_img_loaded && !g_img.empty()) {
        // Cover-масштабирование с билинейной интерполяцией и затемнением
        const float src_aspect = static_cast<float>(g_img.w) / static_cast<float>(g_img.h);
        const float dst_aspect = static_cast<float>(w) / static_cast<float>(h);
        float crop_w = static_cast<float>(g_img.w);
        float crop_h = static_cast<float>(g_img.h);
        float off_x = 0.0f;
        float off_y = 0.0f;
        if (src_aspect > dst_aspect) {
            crop_w = g_img.h * dst_aspect;
            off_x = (g_img.w - crop_w) * 0.5f;
        } else {
            crop_h = g_img.w / dst_aspect;
            off_y = (g_img.h - crop_h) * 0.5f;
        }
        const float dim_k = 1.0f - std::clamp(g_dim, 0, 90) / 100.0f;
        const float sx_step = crop_w / static_cast<float>(w);
        const float sy_step = crop_h / static_cast<float>(h);
        const uint8_t* src = g_img.rgb.data();
        const int iw = g_img.w;
        const int ih = g_img.h;

        for (int y = 0; y < h; ++y) {
            float fy = std::clamp(off_y + (y + 0.5f) * sy_step - 0.5f, 0.0f, static_cast<float>(ih - 1));
            int y0 = static_cast<int>(fy);
            int y1 = std::min(y0 + 1, ih - 1);
            float wy = fy - y0;
            uint32_t* row = dst + static_cast<size_t>(y) * w;
            for (int x = 0; x < w; ++x) {
                float fx = std::clamp(off_x + (x + 0.5f) * sx_step - 0.5f, 0.0f, static_cast<float>(iw - 1));
                int x0 = static_cast<int>(fx);
                int x1 = std::min(x0 + 1, iw - 1);
                float wx = fx - x0;

                const uint8_t* p00 = src + (static_cast<size_t>(y0) * iw + x0) * 3;
                const uint8_t* p10 = src + (static_cast<size_t>(y0) * iw + x1) * 3;
                const uint8_t* p01 = src + (static_cast<size_t>(y1) * iw + x0) * 3;
                const uint8_t* p11 = src + (static_cast<size_t>(y1) * iw + x1) * 3;

                float w00 = (1.0f - wx) * (1.0f - wy);
                float w10 = wx * (1.0f - wy);
                float w01 = (1.0f - wx) * wy;
                float w11 = wx * wy;

                uint32_t r = static_cast<uint32_t>((p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11) * dim_k);
                uint32_t g = static_cast<uint32_t>((p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11) * dim_k);
                uint32_t b = static_cast<uint32_t>((p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11) * dim_k);
                row[x] = 0xff000000u | (r << 16) | (g << 8) | b;
            }
        }
    } else {
        // Обои выключены: сплошной цвет темы, чтобы не просвечивал рабочий стол
        const uint32_t solid = 0xff000000u | (uint32_t(g_solid_bg.r) << 16) |
                               (uint32_t(g_solid_bg.g) << 8) | uint32_t(g_solid_bg.b);
        const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
        std::fill_n(dst, total, solid);
    }

    wl_subsurface_place_below(g_wp_sub, g_parent);
    wl_subsurface_set_position(g_wp_sub, 0, 0);
    wl_surface_attach(g_wp_surf, g_buf.buf, 0, 0);
    wl_surface_damage_buffer(g_wp_surf, 0, 0, w, h);
    wl_surface_commit(g_wp_surf);
    if (g_dpy) wl_display_flush(g_dpy);

    g_drawn_w = w;
    g_drawn_h = h;
    g_drawn_wp = g_wp_enabled;
    g_drawn_dim = g_dim;
    g_drawn_path = g_loaded_path;
    g_drawn_bg = g_solid_bg;
}

}  // namespace

void wallpaper_init(struct wl_display* display,
                    struct wl_compositor* compositor,
                    struct wl_subcompositor* subcompositor,
                    struct wl_shm* shm,
                    struct wl_surface* parent_surface,
                    int win_w,
                    int win_h) {
    std::lock_guard<std::mutex> lk(g_wp_mu);
    if (g_wp_surf || !display || !compositor || !subcompositor || !shm || !parent_surface) return;

    g_dpy = display;
    g_shm = shm;
    g_parent = parent_surface;
    g_win_w = std::max(200, win_w);
    g_win_h = std::max(200, win_h);

    g_wp_surf = wl_compositor_create_surface(compositor);
    if (!g_wp_surf) return;

    struct wl_region* empty_region = wl_compositor_create_region(compositor);
    if (empty_region) {
        wl_surface_set_input_region(g_wp_surf, empty_region);
        wl_region_destroy(empty_region);
    }

    g_wp_sub = wl_subcompositor_get_subsurface(subcompositor, g_wp_surf, parent_surface);
    if (!g_wp_sub) {
        wl_surface_destroy(g_wp_surf);
        g_wp_surf = nullptr;
        return;
    }

    wl_subsurface_set_desync(g_wp_sub);
    wl_subsurface_place_below(g_wp_sub, parent_surface);
    wl_subsurface_set_position(g_wp_sub, 0, 0);
    draw_and_commit_locked(true);
}

void wallpaper_set_size(int win_w, int win_h) {
    if (win_w < 200 || win_h < 200) return;
    std::lock_guard<std::mutex> lk(g_wp_mu);
    g_win_w = win_w;
    g_win_h = win_h;
    draw_and_commit_locked(false);
}

void wallpaper_update(const NativeConfig& cfg, bool force_reload) {
    std::lock_guard<std::mutex> lk(g_wp_mu);
    g_wp_enabled = cfg.wallpaper && cfg.enabled;
    g_dim = cfg.wallpaper_dim;
    g_solid_bg = cfg.enabled ? cfg.palette.bg : Rgb{0x12, 0x12, 0x14};

    const std::string path = resolve_wallpaper_path(cfg);
    if (g_wp_enabled && !path.empty() && (force_reload || path != g_loaded_path || !g_img_loaded)) {
        DecodedImg tmp;
        if (decode_image(path, tmp)) {
            g_img = std::move(tmp);
            g_loaded_path = path;
            g_img_loaded = true;
            force_reload = true;
        } else {
            g_img_loaded = false;
            g_loaded_path.clear();
        }
    }
    draw_and_commit_locked(force_reload);
}

void wallpaper_shutdown() {
    std::lock_guard<std::mutex> lk(g_wp_mu);
    destroy_buf();
}

bool wallpaper_extract_accent(const std::string& path, Rgb& out_accent) {
    if (path.empty()) return false;
    DecodedImg img;
    if (!decode_image(path, img)) return false;
    out_accent = compute_dominant_accent(img);
    return true;
}

bool wallpaper_is_loaded() {
    std::lock_guard<std::mutex> lk(g_wp_mu);
    return g_img_loaded;
}

std::string wallpaper_current_path() {
    std::lock_guard<std::mutex> lk(g_wp_mu);
    return g_loaded_path;
}

}  // namespace wess::native
