// 하는 일: nanosvg(헤더 하나짜리 SVG 파서·래스터라이저)를 이 바이너리 안에 넣어요. libnanosvg.so 가 없는
//          라이브 이미지에서도 돌고, 공유 라이브러리 두 개를 덜 읽어요. 헤더는 빌드할 때만 필요해요 (makedepends).
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
#define NANOSVG_IMPLEMENTATION
#include <nanosvg/nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvg/nanosvgrast.h>
