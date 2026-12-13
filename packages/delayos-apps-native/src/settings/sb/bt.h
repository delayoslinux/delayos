// 하는 일: 설정 앱 "Bluetooth 및 장치" 페이지의 뒷단이에요 (파이썬 sb/bt.py 를 옮겼어요). BlueZ 와 D-Bus 로 바로 말해요.
// 부르는 곳: pages/bluetooth.cpp, sbcli (bt.*). 모든 함수는 기다리는 일을 하니 작업 스레드에서 불러요.
#pragma once
#include "sbkit.h"

namespace ds::settings::sb::bt {
// {available, powered, devices:[{mac,name,paired,connected,icon,battery}]} sorted connected, paired, name
Json state();
Json power(bool on);                       // -> state()
Json scan(int seconds = 8);                // discovery for `seconds`, -> state()
Json connect(const std::string &mac);      // {ok} or {ok:false, pin:true} when the device wants a code
Json disconnect(const std::string &mac);   // {ok}: really disconnected afterwards
Json remove(const std::string &mac);       // {ok}: no longer paired afterwards
}
