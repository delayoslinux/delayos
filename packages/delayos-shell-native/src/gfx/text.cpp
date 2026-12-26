// 하는 일: text.h 구현.
//  1. UTF-8 → UTF-32, FriBidi 로 문단 방향과 단계(level)를 구해요.
//  2. 글자마다 그 글자가 있는 첫 글꼴(fontconfig 정렬 목록)을 골라, (단계, 글꼴)이 같은 구간으로 나눠요.
//  3. 구간마다 HarfBuzz 로 셰이핑하고, 단계 규칙(L2)대로 구간 순서를 화면 순서로 뒤집어요.
#include "gfx/text.h"
#include "gfx/canvas.h"
#include "core/i18n.h"
#include <algorithm>
#include <atomic>
#include <thread>
#include <cmath>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SIZES_H
#include <fontconfig/fontconfig.h>
#include <fribidi.h>
#include <hb-ft.h>
#include <hb.h>

namespace ds {

struct Face {
    FT_Face ft = nullptr;
    FT_Size size = nullptr;   // this face's px on the FT_Face it shares with every other px of the font (0.3.0-12)
    hb_font_t *hb = nullptr;
    float k = 1.f;          // bitmap (colour emoji) faces: strike px -> wanted px
    bool color = false;
    int px = 0;
    uint32_t id = 0;
};

namespace {
FT_Library g_ft;
std::string g_family = "Inter";
uint32_t g_next_face = 1;
// one FT_Face per font file (+ index): a Noto CJK face costs ~0.95 MB of heap, so every px of it shares one
// and keeps only its own FT_Size (before 0.3.0-12 each px opened the file again)
std::unordered_map<std::string, FT_Face> g_files;
inline FT_Face use(const Face *f) { if (f->size) FT_Activate_Size(f->size); return f->ft; }

struct FontSet {           // fontconfig's sorted fallback list for one weight
    FcFontSet *set = nullptr;
    std::vector<FcCharSet *> cs;
    int last_idx = -1, last_px = 0, emoji_idx = -1;
    Face *last = nullptr;
    bool covers(int i, uint32_t cp) {
        if (!set || i < 0 || i >= set->nfont) return false;
        while (cs.size() <= size_t(i)) {
            FcCharSet *c = nullptr;
            FcPatternGetCharSet(set->fonts[cs.size()], FC_CHARSET, 0, &c);
            cs.push_back(c);
        }
        return cs[i] && FcCharSetHasChar(cs[i], cp);
    }
};
std::unordered_map<int, FontSet> g_sets;                   // weight -> list
std::unordered_map<std::string, std::unique_ptr<Face>> g_faces;  // file#index@px
std::unordered_map<uint64_t, int> g_cp_font;               // (weight<<32|cp) -> index in set

// FcInit() reads every fontconfig rule file: 4.1 ms of a 21 ms app start (7800X3D, 2026-12-25), and it used to
// run inside the first paint. text::init_async() starts it on a helper thread at program start, while the main
// thread connects to the compositor, builds the window and waits for its first configure; the first text call
// waits for it here. Nothing else touches fontconfig before that.
// 글꼴 설정 읽기를 시작하자마자 옆 스레드에서 미리 해 둬요. 첫 글자를 그릴 때는 끝났는지만 확인해요.
std::atomic<int> g_fc_state{0};   // 0 not started, 1 running on the helper thread, 2 done
void init_ft() {
    if (g_ft) return;
    FT_Init_FreeType(&g_ft);
    int s = g_fc_state.load(std::memory_order_acquire);
    if (s == 0) { FcInit(); g_fc_state.store(2, std::memory_order_release); return; }
    while (s != 2) { g_fc_state.wait(s, std::memory_order_acquire); s = g_fc_state.load(std::memory_order_acquire); }
}

FontSet &fontset(int weight) {
    auto it = g_sets.find(weight);
    if (it != g_sets.end()) return it->second;
    init_ft();
    FcPattern *p = FcPatternCreate();
    FcPatternAddString(p, FC_FAMILY, reinterpret_cast<const FcChar8 *>(g_family.c_str()));
    FcPatternAddString(p, FC_FAMILY, reinterpret_cast<const FcChar8 *>("sans-serif"));
    FcPatternAddString(p, FC_LANG, reinterpret_cast<const FcChar8 *>(i18n::lang()));
    FcPatternAddInteger(p, FC_WEIGHT, FcWeightFromOpenType(weight & 0xffff));
    FcPatternAddInteger(p, FC_SLANT, (weight & 0x10000) ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    FcConfigSubstitute(nullptr, p, FcMatchPattern);
    FcDefaultSubstitute(p);
    FcResult r;
    FontSet fs;
    // We select the first covering font for each character. Avoid computing
    // the union of every installed charset for every weight at application startup.
    fs.set = FcFontSort(nullptr, p, FcFalse, nullptr, &r);
    FcPatternDestroy(p);
    return g_sets.emplace(weight, std::move(fs)).first->second;
}

// index of the first font in the weight's list that has cp (0 when none has it)
int font_for(int weight, uint32_t cp) {
    uint64_t key = uint64_t(weight) << 32 | cp;
    auto it = g_cp_font.find(key);
    if (it != g_cp_font.end()) return it->second;
    FontSet &fs = fontset(weight);
    int found = 0;
    for (int i = 0; fs.set && i < fs.set->nfont; i++)
        if (fs.covers(i, cp)) { found = i; break; }
    if (g_cp_font.size() > 8192) g_cp_font.clear();
    g_cp_font.emplace(key, found);
    return found;
}

// DejaVu Sans also contains U+1F600 on the live image. It cannot shape a
// colour ZWJ sequence. Prefer a colour face and remember the choice per weight.
int emoji_font(int weight) {
    FontSet &fs = fontset(weight);
    if (fs.emoji_idx >= 0) return fs.emoji_idx;
    for (int i = 0; fs.set && i < fs.set->nfont; i++) {
        FcBool color = FcFalse;
        if (FcPatternGetBool(fs.set->fonts[i], FC_COLOR, 0, &color) == FcResultMatch &&
            color && fs.covers(i, 0x1F600))
            return fs.emoji_idx = i;
    }
    return fs.emoji_idx = font_for(weight, 0x1F600);
}

Face *face(int weight, int idx, int px) {
    FontSet &fs = fontset(weight);
    if (!fs.set || idx < 0 || idx >= fs.set->nfont) return nullptr;
    if (fs.last && idx == fs.last_idx && px == fs.last_px) return fs.last;
    auto remember = [&](Face *f) {
        fs.last_idx = idx; fs.last_px = px; fs.last = f;
        return f;
    };
    FcPattern *pat = fs.set->fonts[idx];
    FcChar8 *file = nullptr;
    int index = 0;
    if (FcPatternGetString(pat, FC_FILE, 0, &file) != FcResultMatch) return nullptr;
    FcPatternGetInteger(pat, FC_INDEX, 0, &index);
    std::string key = std::string(reinterpret_cast<char *>(file)) + "#" + std::to_string(index) + "@" + std::to_string(px);
    auto it = g_faces.find(key);
    if (it != g_faces.end()) return remember(it->second.get());
    auto f = std::make_unique<Face>();
    std::string fkey = std::string(reinterpret_cast<char *>(file)) + "#" + std::to_string(index);
    FT_Face &shared = g_files[fkey];
    if (!shared && FT_New_Face(g_ft, reinterpret_cast<char *>(file), index, &shared)) { shared = nullptr; g_files.erase(fkey); return nullptr; }
    f->ft = shared;
    if (FT_New_Size(f->ft, &f->size)) f->size = nullptr;
    use(f.get());
    f->px = px;
    f->id = g_next_face++;
    f->color = FT_HAS_COLOR(f->ft);
    if (!FT_IS_SCALABLE(f->ft) && f->ft->num_fixed_sizes > 0) {
        // colour emoji (CBDT): pick the strike closest to (and above) the wanted size, scale down
        int best = 0;
        for (int i = 0; i < f->ft->num_fixed_sizes; i++)
            if (std::abs(f->ft->available_sizes[i].y_ppem / 64 - px) < std::abs(f->ft->available_sizes[best].y_ppem / 64 - px)) best = i;
        FT_Select_Size(f->ft, best);
        f->k = float(px) / float(f->ft->available_sizes[best].y_ppem / 64);
    } else {
        FT_Set_Pixel_Sizes(f->ft, 0, FT_UInt(px));
    }
    f->hb = hb_ft_font_create_referenced(f->ft);
    hb_ft_font_set_load_flags(f->hb, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT | (f->color ? FT_LOAD_COLOR : 0));
    return remember(g_faces.emplace(key, std::move(f)).first->second.get());
}

// ---- glyph cache
struct GKey { uint32_t face, gid; bool operator==(const GKey &o) const { return face == o.face && gid == o.gid; } };
struct GHash { size_t operator()(const GKey &k) const { return size_t(k.face) * 0x9E3779B1u ^ k.gid; } };
struct Glyph { pixman_image_t *img = nullptr; int left = 0, top = 0; bool color = false; };
std::unordered_map<GKey, Glyph, GHash> g_glyphs;

const Glyph &glyph(Face *f, uint32_t gid) {
    GKey k{f->id, gid};
    auto it = g_glyphs.find(k);
    if (it != g_glyphs.end()) return it->second;
    if (g_glyphs.size() > 6000) text::trim();
    Glyph g;
    FT_Int32 flags = FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT | (f->color ? FT_LOAD_COLOR : 0);
    if (!FT_Load_Glyph(use(f), gid, flags) &&
        (f->ft->glyph->format == FT_GLYPH_FORMAT_BITMAP || !FT_Render_Glyph(f->ft->glyph, FT_RENDER_MODE_LIGHT))) {
        FT_GlyphSlot s = f->ft->glyph;
        FT_Bitmap &b = s->bitmap;
        if (b.width && b.rows) {
            if (b.pixel_mode == FT_PIXEL_MODE_BGRA) {
                // premultiplied BGRA == pixman a8r8g8b8 on little endian; scale to the wanted size
                // FreeType keeps the slot alive until the next glyph load. The composite is synchronous.
                pixman_image_t *src = nullptr;
                if (b.buffer && b.pitch > 0 && b.pitch % 4 == 0 &&
                    unsigned(b.pitch) / 4 >= b.width && uintptr_t(b.buffer) % alignof(uint32_t) == 0) {
                    src = pixman_image_create_bits(PIXMAN_a8r8g8b8, int(b.width), int(b.rows),
                                                   reinterpret_cast<uint32_t *>(b.buffer), b.pitch);
                }
                if (!src) {
                    src = pixman_image_create_bits(PIXMAN_a8r8g8b8, int(b.width), int(b.rows), nullptr, 0);
                    auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(src));
                    int st = pixman_image_get_stride(src);
                    for (unsigned y = 0; y < b.rows; y++)
                        memcpy(d + y * st, b.buffer + static_cast<long>(y) * b.pitch, b.width * 4);
                }
                int w = std::max(1, int(std::lround(b.width * f->k))), h = std::max(1, int(std::lround(b.rows * f->k)));
                g.img = pixman_image_create_bits(PIXMAN_a8r8g8b8, w, h, nullptr, 0);
                pixman_transform_t t;
                pixman_transform_init_scale(&t, pixman_double_to_fixed(1.0 / f->k), pixman_double_to_fixed(1.0 / f->k));
                pixman_image_set_transform(src, &t);
                pixman_image_set_filter(src, PIXMAN_FILTER_GOOD, nullptr, 0);
                pixman_image_composite32(PIXMAN_OP_SRC, src, nullptr, g.img, 0, 0, 0, 0, 0, 0, w, h);
                pixman_image_unref(src);
                g.left = int(std::lround(s->bitmap_left * f->k));
                g.top = int(std::lround(s->bitmap_top * f->k));
                g.color = true;
            } else if (b.pixel_mode == FT_PIXEL_MODE_GRAY) {
                g.img = pixman_image_create_bits(PIXMAN_a8, int(b.width), int(b.rows), nullptr, 0);
                auto *d = reinterpret_cast<uint8_t *>(pixman_image_get_data(g.img));
                int st = pixman_image_get_stride(g.img);
                for (unsigned y = 0; y < b.rows; y++) memcpy(d + y * st, b.buffer + y * b.pitch, b.width);
                g.left = s->bitmap_left;
                g.top = s->bitmap_top;
            }
        }
    }
    return g_glyphs.emplace(k, g).first->second;
}

hb_buffer_t *g_buf;
size_t utf8_decode(const char *s, size_t n, size_t i, uint32_t &cp) {
    auto u = reinterpret_cast<const uint8_t *>(s);
    uint8_t c = u[i];
    if (c < 0x80) { cp = c; return 1; }
    int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (len == 1 || i + size_t(len) > n) { cp = 0xFFFD; return 1; }
    cp = c & (0xFF >> (len + 1));
    for (int k = 1; k < len; k++) cp = cp << 6 | (u[i + size_t(k)] & 0x3F);
    return size_t(len);
}
} // namespace

void TextLayout::set(std::string_view text, float size, Weight w, float scale, float max_width) {
    init_ft();
    if (!g_buf) g_buf = hb_buffer_create();
    text_.assign(text);
    size_ = size; w_ = w; scale_ = scale; maxw_ = max_width;
    g_.clear();
    width_ = 0;
    elided_ = false;
    int px = std::max(1, int(std::lround(size * scale)));
    int weight = int(w);

    // UTF-32 + byte offsets (clusters are byte offsets into text_)
    static thread_local std::vector<FriBidiChar> u32;
    static thread_local std::vector<uint32_t> off;
    static thread_local std::vector<FriBidiLevel> lv;
    static thread_local std::vector<FriBidiCharType> ty;
    static thread_local std::vector<FriBidiBracketType> br;
    static thread_local std::vector<int> fi;
    u32.clear(); off.clear();
    bool plain_ltr = !i18n::rtl();
    for (size_t i = 0; i < text_.size();) {
        uint32_t cp;
        size_t n = utf8_decode(text_.data(), text_.size(), i, cp);
        plain_ltr &= (cp >= 0x20 && cp < 0x7F) || (cp >= 0xAC00 && cp <= 0xD7A3);
        u32.push_back(cp);
        off.push_back(uint32_t(i));
        i += n;
    }
    size_t n = u32.size();
    Face *primary = face(weight, 0, px);
    if (primary && use(primary)->size) {
        ascent_ = float(primary->ft->size->metrics.ascender) / 64.f;
        descent_ = -float(primary->ft->size->metrics.descender) / 64.f;
    }
    if (!n) return;
    lv.resize(n); fi.resize(n);
    if (plain_ltr) {
        // Simple Latin and precomposed Hangul labels have no bidi transitions.
        std::fill(lv.begin(), lv.end(), 0);
        rtl_ = false;
    } else {
        ty.resize(n); br.resize(n);
        fribidi_get_bidi_types(u32.data(), FriBidiStrIndex(n), ty.data());
        fribidi_get_bracket_types(u32.data(), FriBidiStrIndex(n), ty.data(), br.data());
        FriBidiParType dir = i18n::rtl() ? FRIBIDI_PAR_RTL : FRIBIDI_PAR_ON;
        fribidi_get_par_embedding_levels_ex(ty.data(), br.data(), FriBidiStrIndex(n), &dir, lv.data());
        rtl_ = FRIBIDI_IS_RTL(dir);
    }

    // font per character; spaces, marks, joiners, variation selectors, skin tones and tag characters stay with
    // the previous run's font. Emoji sequences (S2: ❤️‍🔥, 👩‍❤️‍👨, 🙂‍↔️) must be one run in the emoji font or
    // HarfBuzz cannot form the ligature: a base followed by VS16/ZWJ/skin tone takes the emoji font even when
    // a text font has it (❤ U+2764, 🙂 U+1F642 are in text fonts too), and the character after a ZWJ joins the font before it when
    // that font has it.
    int emoji = -1;   // index of the colour emoji font, looked up on the first VS16
    for (size_t i = 0; i < n; i++) {
        uint32_t cp = u32[i];
        bool neutral = cp == ' ' || cp == 0x200D || cp == 0xFE0F || cp == 0xFE0E || (cp >= 0x300 && cp < 0x370) ||
                       (cp >= 0x1F3FB && cp <= 0x1F3FF) || (cp >= 0xE0020 && cp <= 0xE007F) || cp == 0x20E3;
        if (neutral && i > 0) { fi[i] = fi[i - 1]; continue; }
        // a base that starts an emoji sequence (VS16, ZWJ, skin tone or keycap after it) prefers the emoji font
        uint32_t nx = i + 1 < n ? u32[i + 1] : 0;
        if (nx == 0xFE0F || nx == 0x200D || nx == 0x20E3 || (nx >= 0x1F3FB && nx <= 0x1F3FF)) {
            if (emoji < 0) emoji = emoji_font(weight);
            FontSet &fs = fontset(weight);
            if (fs.covers(emoji, cp)) { fi[i] = emoji; continue; }
        }
        if (i > 0 && u32[i - 1] == 0x200D) {
            FontSet &fs = fontset(weight);
            int p = fi[i - 1];
            if (fs.covers(p, cp)) { fi[i] = p; continue; }
        }
        fi[i] = font_for(weight, cp);
    }
    if (n > 1 && u32[0] == ' ') fi[0] = fi[1];

    // logical runs of the same (level, font)
    struct Run { size_t a, b; FriBidiLevel l; int f; std::vector<G> g; float w; };
    std::vector<Run> runs;
    for (size_t i = 0; i < n;) {
        size_t j = i + 1;
        while (j < n && lv[j] == lv[i] && fi[j] == fi[i]) j++;
        runs.push_back({i, j, lv[i], fi[i], {}, 0});
        i = j;
    }
    for (auto &r : runs) {
        Face *f = face(weight, r.f, px);
        if (!f) continue;
        hb_buffer_clear_contents(g_buf);
        uint32_t a = off[r.a], b = r.b < n ? off[r.b] : uint32_t(text_.size());
        hb_buffer_add_utf8(g_buf, text_.data(), int(text_.size()), a, int(b - a));
        hb_buffer_set_direction(g_buf, (r.l & 1) ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_guess_segment_properties(g_buf);
        use(f);
        hb_shape(f->hb, g_buf, nullptr, 0);
        unsigned gn;
        hb_glyph_info_t *gi = hb_buffer_get_glyph_infos(g_buf, &gn);
        hb_glyph_position_t *gp = hb_buffer_get_glyph_positions(g_buf, &gn);
        // Most labels have one run. Shape directly into reusable layout storage.
        auto &glyphs = runs.size() == 1 ? g_ : r.g;
        glyphs.reserve(gn);
        float x = 0;
        for (unsigned k = 0; k < gn; k++) {
            glyphs.push_back({f, gi[k].codepoint, x + gp[k].x_offset * f->k / 64.f, -gp[k].y_offset * f->k / 64.f, gi[k].cluster});
            x += gp[k].x_advance * f->k / 64.f;
        }
        r.w = x;
    }
    // L2: from the highest level down to the lowest odd level, reverse every sequence of runs at
    // that level or higher
    FriBidiLevel maxl = 0, minodd = 255;
    for (auto &r : runs) { maxl = std::max(maxl, r.l); if (r.l & 1) minodd = std::min(minodd, r.l); }
    for (int L = maxl; L >= int(minodd) && L > 0; L--)
        for (size_t i = 0; i < runs.size();) {
            if (runs[i].l < L) { i++; continue; }
            size_t j = i;
            while (j < runs.size() && runs[j].l >= L) j++;
            std::reverse(runs.begin() + long(i), runs.begin() + long(j));
            i = j;
        }
    if (runs.size() > 1) {
        size_t count = 0;
        for (auto &r : runs) count += r.g.size();
        g_.reserve(count);
    }
    float x = 0;
    for (auto &r : runs) {
        for (auto &g : r.g) { g.x += x; g_.push_back(g); }
        x += r.w;
    }
    width_ = x;

    // elide with "…" when wider than max_width
    float lim = max_width * scale;
    if (lim > 0 && width_ > lim) {
        TextLayout ell;
        ell.set("\xE2\x80\xA6", size, w, scale);
        float ew = ell.width_;
        std::vector<G> keep;
        if (!rtl_) {
            float end = 0;
            for (size_t i = 0; i < g_.size(); i++) {
                float adv_end = i + 1 < g_.size() ? g_[i + 1].x : width_;
                if (adv_end > lim - ew) break;
                keep.push_back(g_[i]);
                end = adv_end;
            }
            for (auto g : ell.g_) { g.x += end; keep.push_back(g); }
            width_ = end + ew;
        } else {
            float cut = width_ - (lim - ew);
            size_t first = 0;
            while (first < g_.size() && g_[first].x < cut) first++;
            float start = first < g_.size() ? g_[first].x : width_;
            for (auto g : ell.g_) keep.push_back(g);
            for (size_t i = first; i < g_.size(); i++) { G g = g_[i]; g.x = g.x - start + ew; keep.push_back(g); }
            width_ = (width_ - start) + ew;
        }
        g_.swap(keep);
        elided_ = true;
    }
}

float TextLayout::caret_x(size_t byte_index) const {
    // the glyph whose cluster starts at byte_index (visual x); end of text = width
    for (auto &g : g_) if (g.cluster == byte_index) return g.x / scale_;
    return rtl_ ? 0 : width();
}

size_t TextLayout::hit(float x) const {
    // candidates: the start of every cluster (visual x) and the end of the text; the nearest wins
    float px = x * scale_;
    size_t best = rtl_ ? 0 : text_.size();
    float bd = std::fabs(px - (rtl_ ? 0.f : width_));
    for (auto &g : g_) {
        float d = std::fabs(px - g.x);
        if (d < bd) { bd = d; best = g.cluster; }
    }
    return best;
}

void TextLayout::draw(Canvas &c, float x, float baseline, const Color &col) const {
    int ox = c.px(x), oy = c.px(baseline);
    for (auto &g : g_) {
        const Glyph &gl = glyph(g.face, g.gid);
        if (!gl.img) continue;
        int dx = ox + int(std::lround(g.x)) + gl.left, dy = oy + int(std::lround(g.y)) - gl.top;
        if (gl.color)
            pixman_image_composite32(PIXMAN_OP_OVER, gl.img, nullptr, c.image(), 0, 0, 0, 0, dx, dy,
                                     pixman_image_get_width(gl.img), pixman_image_get_height(gl.img));
        else
            c.mask(gl.img, dx, dy, col);
    }
}

void TextLayout::warm() const {
    for (auto &g : g_) glyph(g.face, g.gid);
}

// ---------------------------------------------------------------- TextBlock (multi-line)

static bool cjk(uint32_t cp) {
    return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFFEF) ||
           (cp >= 0x20000 && cp <= 0x3FFFF);   // Han, kana, fullwidth (Hangul wraps at spaces like Latin)
}

void TextBlock::set(std::string_view text, float size, Weight w, float scale, float max_width, int max_lines) {
    lines_.clear();
    maxw_ = max_width;
    TextLayout probe;
    probe.set("Ag", size, w, scale);
    lh_ = std::ceil(probe.height() * 1.25f);
    std::string_view rest = text;
    while (!rest.empty()) {
        // a hard line break ends the line
        size_t nl = rest.find('\n');
        std::string_view para = nl == std::string_view::npos ? rest : rest.substr(0, nl);
        bool last = max_lines > 0 && int(lines_.size()) + 1 >= max_lines;
        TextLayout t;
        t.set(para, size, w, scale);
        if (last || max_width <= 0 || t.width() <= max_width) {
            if (last) {   // the last allowed line: cut with "…", and mark that more lines follow
                if (nl == std::string_view::npos) t.set(para, size, w, scale, max_width);
                else t.set(std::string(para) + "…", size, w, scale, max_width);
            }
            lines_.push_back(std::move(t));
            if (last || nl == std::string_view::npos) break;
            rest = rest.substr(nl + 1);
            continue;
        }
        // break opportunities: after a space, before/after a CJK character; fallback: any character
        std::vector<size_t> brk, chars;
        uint32_t prev = 0;
        for (size_t i = 0; i < para.size();) {
            uint32_t cp;
            size_t n = utf8_decode(para.data(), para.size(), i, cp);
            if (i > 0) {
                chars.push_back(i);
                if (prev == ' ' || cjk(cp) || cjk(prev)) brk.push_back(i);
            }
            prev = cp;
            i += n;
        }
        auto fits = [&](size_t end) {
            std::string_view s = para.substr(0, end);
            while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
            t.set(s, size, w, scale);
            return t.width() <= max_width;
        };
        auto best = [&](const std::vector<size_t> &cand) -> size_t {
            size_t lo = 0, hi = cand.size();          // largest index i with fits(cand[i])
            while (lo < hi) { size_t mid = (lo + hi) / 2; if (fits(cand[mid])) lo = mid + 1; else hi = mid; }
            return lo == 0 ? 0 : cand[lo - 1];
        };
        size_t end = best(brk);
        if (!end) end = best(chars);
        if (!end) end = chars.empty() ? para.size() : chars[0];   // one character per line at least
        std::string_view line = para.substr(0, end);
        while (!line.empty() && line.back() == ' ') line.remove_suffix(1);
        t.set(line, size, w, scale);
        lines_.push_back(std::move(t));
        rest = rest.substr(end);
        while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
    }
}

float TextBlock::width() const {
    float m = 0;
    for (auto &l : lines_) m = std::max(m, l.width());
    return m;
}

void TextBlock::draw(Canvas &c, float x, float top, const Color &col) const {
    float y = top;
    for (auto &l : lines_) {
        float lx = l.rtl() && maxw_ > 0 ? x + maxw_ - l.width() : x;
        l.draw(c, lx, y + (lh_ - l.height()) / 2 + l.ascent(), col);
        y += lh_;
    }
}

namespace text {
void init_async() {
    int expect = 0;
    if (g_ft || !g_fc_state.compare_exchange_strong(expect, 1)) return;
    try {
        std::thread([] {
            FcInit();
            g_fc_state.store(2, std::memory_order_release);
            g_fc_state.notify_all();
        }).detach();
    } catch (...) {   // no thread: the first text call does it, as before
        g_fc_state.store(0, std::memory_order_release);
    }
}
void set_family(const char *family) {
    g_family = family;
    for (auto &s : g_sets) if (s.second.set) FcFontSetDestroy(s.second.set);
    g_sets.clear();
    g_cp_font.clear();
    trim();
}
void trim() {
    for (auto &g : g_glyphs) if (g.second.img) pixman_image_unref(g.second.img);
    g_glyphs.clear();
}
void prewarm(std::string_view s, float size, Weight w, float scale) {
    TextLayout t;
    t.set(s, size, w, scale);
    t.warm();
}
} // namespace text

} // namespace ds
