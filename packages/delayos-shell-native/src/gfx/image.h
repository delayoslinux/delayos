// 하는 일: 아이콘(테마 아이콘 이름, 파일 경로)을 필요한 크기로만 디코드해 캐시해요. SVG 는 nanosvg, PNG 는 libpng.
// 부르는 곳: bar (앱 아이콘), start/search (앱 목록), tray, notify.
#pragma once
#include <string_view>
#include <pixman.h>

namespace ds::icon {
// name: freedesktop icon name ("org.delayos.Files") or an absolute path. px: device pixels.
// Returns a premultiplied a8r8g8b8 image owned by the cache (do not unref), or nullptr.
pixman_image_t *get(std::string_view name, int px);
// theme changed (Settings): forget resolved paths and decoded images
void reset();
// free decoded images not drawn since the last trim (called after popups close)
void trim();
// decode an image file (SVG, PNG, JPEG, WebP, GIF) at exactly w x h (wallpaper, avatars); the caller owns the result
pixman_image_t *load_file(const char *path, int w, int h);
}
