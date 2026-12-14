// 하는 일: image.h 구현. 아이콘 테마(kdeglobals [Icons] Theme, 기본 DelayOS) → 상속 → hicolor → pixmaps
//          순서로 찾고, 찾은 경로는 이름별로 기억해요. 디코드는 요청한 크기로만 해요.
#include "gfx/image.h"
#include "gfx/picture.h"
#include <strings.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <png.h>
#include "core/log.h"
#include <sys/stat.h>
#include <nanosvg/nanosvg.h>
#include <nanosvg/nanosvgrast.h>

namespace ds::icon {
namespace {
struct Img { pixman_image_t *img; bool used; };
std::unordered_map<std::string, std::string> g_path;   // name -> file ("" = not found)
std::unordered_map<std::string, Img> g_img;            // name@px -> image
std::vector<std::string> g_themes, g_bases;

bool exists(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

std::string ini_value(const std::string &file, const char *group, const char *key) {
    FILE *f = fopen(file.c_str(), "re");
    if (!f) return {};
    char line[512];
    bool in = false;
    std::string out;
    size_t kl = strlen(key);
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '[') { in = !strncmp(line + 1, group, strlen(group)) && line[1 + strlen(group)] == ']'; continue; }
        if (in && !strncmp(line, key, kl) && line[kl] == '=') {
            out = line + kl + 1;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
            break;
        }
    }
    fclose(f);
    return out;
}

void setup() {
    if (!g_bases.empty()) return;
    const char *home = getenv("HOME");
    const char *xdh = getenv("XDG_DATA_HOME");
    if (xdh && *xdh) g_bases.push_back(std::string(xdh) + "/icons");
    else if (home) g_bases.push_back(std::string(home) + "/.local/share/icons");
    if (home) g_bases.push_back(std::string(home) + "/.icons");
    const char *xdd = getenv("XDG_DATA_DIRS");
    std::string dirs = xdd && *xdd ? xdd : "/usr/local/share:/usr/share";
    for (size_t a = 0; a <= dirs.size();) {
        size_t b = dirs.find(':', a);
        if (b == std::string::npos) b = dirs.size();
        if (b > a) g_bases.push_back(dirs.substr(a, b - a) + "/icons");
        a = b + 1;
    }
    std::string theme;
    if (home) theme = ini_value(std::string(home) + "/.config/kdeglobals", "Icons", "Theme");
    if (theme.empty()) theme = ini_value("/etc/xdg/kdeglobals", "Icons", "Theme");
    if (theme.empty()) theme = "DelayOS";
    // theme + its Inherits= chain (index.theme), then hicolor
    for (int depth = 0; depth < 6 && !theme.empty(); depth++) {
        g_themes.push_back(theme);
        std::string inh;
        for (auto &b : g_bases) {
            inh = ini_value(b + "/" + theme + "/index.theme", "Icon Theme", "Inherits");
            if (!inh.empty()) break;
        }
        theme = inh.substr(0, inh.find(','));
        for (auto &t : g_themes) if (t == theme) theme.clear();
    }
    g_themes.push_back("hicolor");
}

std::string resolve(std::string_view name, int px) {
    if (!name.empty() && name[0] == '/') return exists(std::string(name)) ? std::string(name) : std::string();
    std::string n(name), key = n + '@' + std::to_string(px);
    auto it = g_path.find(key);
    if (it != g_path.end()) return it->second;
    setup();
    static const char *cats[] = {"apps", "places", "devices", "status", "actions", "mimetypes", "categories", "emblems", "preferences"};
    static const int sizes[] = {256, 128, 96, 64, 48, 32, 24, 22, 16};
    std::string found;
    for (auto &t : g_themes) {
        for (auto &b : g_bases) {
            std::string root = b + "/" + t + "/";
            struct stat st;
            if (stat(root.c_str(), &st)) continue;
            for (auto c : cats) {
                // a size folder drawn (hinted) for exactly this pixel size wins over the scalable design (as in Qt:
                // its pixel grid only fits at that size; any other size draws the scalable one)
                {
                    std::string ss = std::to_string(px);
                    for (auto p : {root + ss + "x" + ss + "/" + c + "/" + n + ".svg", root + ss + "x" + ss + "/" + c + "/" + n + ".png",
                                   root + c + "/" + ss + "/" + n + ".svg"})
                        if (exists(p)) { found = p; goto done; }
                }
                for (auto p : {root + "scalable/" + c + "/" + n + ".svg", root + c + "/scalable/" + n + ".svg",
                               root + "symbolic/" + c + "/" + n + ".svg", root + c + "/symbolic/" + n + ".svg"})
                    if (exists(p)) { found = p; goto done; }
                // the smallest raster/svg size that is >= px, else the largest one below it (Papirus: 16/22/24 only)
                for (int j = 0; j < 2 * int(sizeof sizes / sizeof *sizes); j++) {
                    int ns = int(sizeof sizes / sizeof *sizes), i = j < ns ? ns - 1 - j : j - ns;
                    if (j < ns ? sizes[i] < px : sizes[i] >= px) continue;
                    std::string s = std::to_string(sizes[i]);
                    for (auto p : {root + s + "x" + s + "/" + c + "/" + n + ".png", root + c + "/" + s + "/" + n + ".svg",
                                   root + s + "x" + s + "/" + c + "/" + n + ".svg"})
                        if (exists(p)) { found = p; goto done; }
                }
            }
        }
    }
    for (auto p : {"/usr/share/pixmaps/" + n + ".svg", "/usr/share/pixmaps/" + n + ".png"})
        if (exists(p)) { found = p; break; }
done:
    LOGD("icon %s@%d -> %s", n.c_str(), px, found.empty() ? "-" : found.c_str());
    g_path.emplace(key, found);
    return found;
}

pixman_image_t *from_rgba(const uint8_t *rgba, int w, int h, bool premultiplied) {
    pixman_image_t *img = pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, 0);
    auto *d = pixman_image_get_data(img);
    int st = pixman_image_get_stride(img) / 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t *p = rgba + (size_t(y) * w + x) * 4;
            uint32_t a = p[3], r = p[0], g = p[1], b = p[2];
            if (!premultiplied) { r = r * a / 255; g = g * a / 255; b = b * a / 255; }
            d[y * st + x] = a << 24 | r << 16 | g << 8 | b;
        }
    return img;
}

pixman_image_t *scale_to(pixman_image_t *src, int w, int h) {
    int sw = pixman_image_get_width(src), sh = pixman_image_get_height(src);
    if (sw == w && sh == h) return src;
    pixman_image_t *dst = pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, 0);
    pixman_transform_t t;
    pixman_transform_init_scale(&t, pixman_double_to_fixed(double(sw) / w), pixman_double_to_fixed(double(sh) / h));
    pixman_image_set_transform(src, &t);
    // box-filtered downscale (separable convolution) so big PNGs do not alias
    int nparams = 0;
    pixman_fixed_t *params = pixman_filter_create_separable_convolution(&nparams,
        pixman_double_to_fixed(double(sw) / w), pixman_double_to_fixed(double(sh) / h),
        PIXMAN_KERNEL_IMPULSE, PIXMAN_KERNEL_IMPULSE, PIXMAN_KERNEL_BOX, PIXMAN_KERNEL_BOX, 4, 4);
    pixman_image_set_filter(src, PIXMAN_FILTER_SEPARABLE_CONVOLUTION, params, nparams);
    free(params);
    pixman_image_composite32(PIXMAN_OP_SRC, src, nullptr, dst, 0, 0, 0, 0, 0, 0, w, h);
    pixman_image_unref(src);
    return dst;
}

pixman_image_t *decode(const std::string &path, int w, int h) {
    size_t n = path.size();
    if (n > 4 && !strcmp(path.c_str() + n - 4, ".svg")) {
        std::string svg;
        if (FILE *f = fopen(path.c_str(), "rb")) {
            char buf[16384];
            for (size_t r; (r = fread(buf, 1, sizeof buf, f)) > 0;) svg.append(buf, r);
            fclose(f);
        }
        if (svg.empty()) return nullptr;
        picture::svg_current_color(svg);   // UI-test 30: symbolic icons were grey blobs
        NSVGimage *im = nsvgParse(svg.data(), "px", 96);
        if (!im) return nullptr;
        float k = std::fmin(im->width > 0 ? w / im->width : 1.f, im->height > 0 ? h / im->height : 1.f);
        static NSVGrasterizer *r = nsvgCreateRasterizer();
        std::vector<uint8_t> rgba(size_t(w) * h * 4);
        float ox = (w - im->width * k) / 2, oy = (h - im->height * k) / 2;
        nsvgRasterize(r, im, ox, oy, k, rgba.data(), w, h, w * 4);
        nsvgDelete(im);
        return from_rgba(rgba.data(), w, h, false);
    }
    png_image p{};
    p.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&p, path.c_str())) return nullptr;
    p.format = PNG_FORMAT_RGBA;
    std::vector<uint8_t> rgba(PNG_IMAGE_SIZE(p));
    if (!png_image_finish_read(&p, nullptr, rgba.data(), 0, nullptr)) { png_image_free(&p); return nullptr; }
    pixman_image_t *img = from_rgba(rgba.data(), int(p.width), int(p.height), false);
    return scale_to(img, w, h);
}
} // namespace

pixman_image_t *get(std::string_view name, int px) {
    if (name.empty() || px <= 0) return nullptr;
    std::string key = std::string(name) + "@" + std::to_string(px);
    auto it = g_img.find(key);
    if (it != g_img.end()) { it->second.used = true; return it->second.img; }
    std::string path = resolve(name, px);
    pixman_image_t *img = path.empty() ? nullptr : decode(path, px, px);
    g_img.emplace(key, Img{img, true});
    return img;
}

void reset() {
    for (auto &i : g_img) if (i.second.img) pixman_image_unref(i.second.img);
    g_img.clear();
    g_path.clear();
    g_themes.clear();
    g_bases.clear();
}

void trim() {
    for (auto it = g_img.begin(); it != g_img.end();) {
        if (!it->second.used) { if (it->second.img) pixman_image_unref(it->second.img); it = g_img.erase(it); }
        else { it->second.used = false; ++it; }
    }
}

pixman_image_t *load_file(const char *path, int w, int h) {
    size_t n = strlen(path);
    bool svg_png = n > 4 && (!strcasecmp(path + n - 4, ".svg") || !strcasecmp(path + n - 4, ".png"));
    if (svg_png) return decode(path, w, h);
    // JPEG / WebP / GIF (wallpapers, avatars): the picture decoder, stretched to w x h like decode()
    picture::Ptr p = picture::load(path, w, h, picture::Fit::Stretch);
    if (!p || !p->img) return nullptr;
    pixman_image_t *img = pixman_image_ref(p->img);
    return scale_to(img, w, h);
}

} // namespace ds::icon
