// Render just the characters used by the recovery interface at build time.
// The rescue system needs neither a font engine nor a CJK font collection.
#include <ft2build.h>
#include FT_FREETYPE_H
#include <clocale>
#include <cwchar>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <cstdio>
#include <cstdint>
int main(int argc, char **argv) {
    FT_Library lib;
    FT_Face font;
    if (argc < 3 || !setlocale(LC_CTYPE, "C.UTF-8") || FT_Init_FreeType(&lib) ||
        FT_New_Face(lib, argv[1], 1, &font) || FT_Set_Pixel_Sizes(font,0,36)) return 1;
    std::set<uint32_t> chars;
    for (unsigned c = 32; c < 127; ++c) chars.insert(c);
    for (int i = 2; i < argc; ++i) {
        std::ifstream in(argv[i]);
        if (!in) return 1;
        std::string text{std::istreambuf_iterator<char>(in),{}};
        for (const char *p=text.c_str(); *p;) {
            wchar_t c=0;
            int n=std::mbtowc(&c,p,4);
            if(n<=0) return 1;
            if(c>=128) chars.insert(c);
            p+=n;
        }
    }
    for (uint32_t c: chars) {
        if (!FT_Get_Char_Index(font,c)) continue;
        if (FT_Load_Char(font,c,FT_LOAD_RENDER|FT_LOAD_NO_BITMAP)) return 1;
        auto g=font->glyph;
        auto b=g->bitmap;
        if(b.width>64 || b.rows>64 || b.pixel_mode!=FT_PIXEL_MODE_GRAY) return 1;
        int16_t dims[]={(int16_t)b.width,(int16_t)b.rows,(int16_t)g->bitmap_left,
                        (int16_t)g->bitmap_top,(int16_t)(g->advance.x>>6)};
        fwrite(&c,4,1,stdout);
        fwrite(dims,sizeof(dims),1,stdout);
        for(unsigned r=0;r<b.rows;r++) fwrite(b.buffer+b.pitch*r,1,b.width,stdout);
    }
    FT_Done_Face(font);
    FT_Done_FreeType(lib);
    return ferror(stdout) || fflush(stdout);
}
