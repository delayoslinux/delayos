# S1 (gfx): canvas (pixman), text (HarfBuzz/FreeType/fontconfig/FriBidi), icons, line glyphs, pictures (libdelayui).
lib_src += files('canvas.cpp', 'text.cpp', 'image.cpp', 'glyphs.cpp', 'nanosvg.cpp', 'picture.cpp')
# pictures: JPEG (libjpeg-turbo), WebP + animated WebP, GIF; decoded in 2 background threads
deps += [dependency('libjpeg'), dependency('libwebp'), dependency('libwebpdemux'), cxx.find_library('gif'), dependency('threads')]
