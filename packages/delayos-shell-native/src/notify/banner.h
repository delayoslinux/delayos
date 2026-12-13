// 하는 일: 화면 위 가운데 알림 배너("island", NT-04..17). 알림 서버의 새 알림을 보여 주고 5 초(동작 단추가 있으면 30 초) 뒤
//          제어 센터 목록으로 치워요. 제어 센터가 열려 있거나 방해 금지 중이면 띄우지 않아요.
// 부르는 곳: notify/server.cpp 의 신호 (start 에서 연결), power/controlcenter.cpp (열릴 때 hold()).
#pragma once
namespace ds::s3::banner {
void start();     // connect to the server's signals (shell start); the surface is made on the first banner
void hold();      // Control Center opened: hide the banner, expire what is pending into the list (NT-15)
}
