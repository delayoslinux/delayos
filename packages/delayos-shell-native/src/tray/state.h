// 하는 일: 상태 영역과 제어 센터가 보여 주는 시스템 상태예요. 모두 D-Bus 신호(또는 PulseAudio 구독)로만
//          바뀌어요: 주기적으로 묻지 않아요 (유휴 깨어남 0).
//          네트워크(NetworkManager), 블루투스(BlueZ), 배터리/AC(UPower), 밝기(PowerDevil ScreenBrightness),
//          소리(PulseAudio/PipeWire-pulse), 가상 데스크톱(KWin), 전원 모드(delay-perfmode), 게임 모드.
// 부르는 곳: tray/status.cpp (바 상태 칸), power/controlcenter.cpp. 구현: tray/net.cpp, power/battery.cpp,
//          media/audio.cpp, session/desktops.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/signal.h"

namespace ds::s3::st {

struct Net {
    bool nm = false;            // NetworkManager answers
    bool wifi_on = false;       // WirelessEnabled && WirelessHardwareEnabled
    bool wifi_hw = false;       // a Wi-Fi device exists (nmcli WIFI-HW not "missing")
    bool wired = false;         // the shown active connection is ethernet
    bool connected = false;     // any active connection
    std::string name;           // active connection name (first wireless wins, else first ethernet)
    uint32_t mbps = 0;          // link speed of that connection's device (wired Speed, Wi-Fi Bitrate), 0 = unknown
    std::string ip4, ip6;       // first address of each (shown masked until clicked)
};
struct Bt { bool available = false, on = false; };
struct Bat {
    bool present = false, ac = true;
    int pct = 0;
    uint32_t state = 0;         // UPower: 1 charging, 2 discharging, 3 empty, 4 fully charged, 5 pending charge, 6 pending discharge
};
struct Sink { std::string name, desc; };
struct Audio {
    bool ready = false, sink = false, muted = false;
    float vol = 0;              // 0..1.5 (PA_VOLUME_NORM = 1)
    std::string def;            // default sink name
    std::vector<Sink> sinks;
};
struct Bright { bool avail = false; int val = 0, max = 1; std::string path; };
struct Desk { std::string id, name; uint32_t pos; };
struct Desktops { std::vector<Desk> list; std::string current; };

void start();                   // connect everything once (bar status items call it)
const Net &net();
const Bt &bt();
const Bat &bat();
const Audio &audio();
const Bright &bright();
const Desktops &desktops();
extern Signal<> net_changed, bt_changed, bat_changed, audio_changed, bright_changed, desk_changed;

// network / bluetooth
void refresh_net();             // CC-06: re-read once on Control Center open
void wifi_set(bool on);
void bt_set(bool on);
// battery / power
void bright_set(int v);         // clamped to [1, max]
// audio
void vol_set(float v);          // 0..1 (CC slider caps at 1)
void mute_set(bool m);
void sink_set_default(const std::string &name);
// virtual desktops (KWin)
void desk_switch(const std::string &id);
void desk_remove(const std::string &id);
void desk_add();                // "Desktop N+1" at the end (CC-31)

void start_audio();             // media/audio.cpp
void start_power();             // power/battery.cpp
void start_desktops();          // session/desktops.cpp
void start_net();               // tray/net.cpp
}
