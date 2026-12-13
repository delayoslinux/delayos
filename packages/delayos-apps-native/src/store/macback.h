// 하는 일: Store 의 "Mac 앱" 화면 자료예요 (macback.py 의 table / resolve / store_view 를 그대로 옮겼어요).
// 부르는 곳: store/pages2.cpp
#pragma once
#include "syskit.h"
namespace ds::store::macback {
sk::Json store_view();   // {count, cats:[{label, apps:[resolved entry]}]}
}
