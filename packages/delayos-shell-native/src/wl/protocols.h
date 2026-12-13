// 하는 일: 생성된 Wayland 프로토콜 헤더를 한곳에서 불러요. layer-shell 헤더는 C++ 예약어 namespace 를
//          인자 이름으로 써서, 불러오는 동안만 이름을 바꿔요.
// 부르는 곳: 프로토콜 요청을 직접 보내는 .cpp 파일들.
#pragma once
#define namespace namespace_
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "xdg-shell-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "cursor-shape-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "plasma-window-management-client-protocol.h"
#include "blur-client-protocol.h"
#include "xdg-output-unstable-v1-client-protocol.h"
#include "ext-data-control-v1-client-protocol.h"
#include "wlr-data-control-unstable-v1-client-protocol.h"
#include "shadow-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
