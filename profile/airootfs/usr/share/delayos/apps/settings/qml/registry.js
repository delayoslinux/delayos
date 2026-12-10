// 하는 일: 설정 앱의 목차예요. 왼쪽 메뉴, 페이지 목록, 줄임 이름(alias), 검색에 나오는 줄이 여기 적혀 있어요.
// 부르는 곳: settings/qml/main.qml 이 `Reg` 라는 이름으로 불러 써요.
.pragma library
// Settings information architecture: navigation, pages, search index (§8).

var nav = [
    { id: "system", label: qsTr("시스템") },
    { id: "bluetooth", label: qsTr("Bluetooth 및 장치") },
    { id: "network", label: qsTr("네트워크 및 인터넷") },
    { id: "personalisation", label: qsTr("개인 설정") },
    { id: "apps", label: qsTr("앱") },
    { id: "accounts", label: qsTr("계정") },
    { id: "time", label: qsTr("시간 및 언어") },
    { id: "appsupport", label: qsTr("앱 호환성") },
    { id: "update", label: qsTr("업데이트 및 드라이버") }
]

// id -> { file, title, parent, icon (row glyph shown in search results; default: the category icon), tint }
// file은 pages/ 폴더의 파일 이름(.qml 빼고)이에요. 새 페이지를 만들면 여기에 적어야 열려요.
var pages = {
    system:          { file: "System", title: qsTr("시스템") },
    display:         { file: "Display", title: qsTr("디스플레이"), parent: "system", icon: "g:monitor" },
    sound:           { file: "Sound", title: qsTr("소리"), parent: "system", icon: "audio-volume-high" },
    notifications:   { file: "Notifications", title: qsTr("알림"), parent: "system", icon: "notifications" },
    power:           { file: "Power", title: qsTr("전원 및 배터리"), parent: "system", icon: "g:power" },
    storage:         { file: "Storage", title: qsTr("저장소"), parent: "system", icon: "drive-harddisk" },
    recovery:        { file: "Recovery", title: qsTr("복구"), parent: "system", icon: "view-refresh" },
    tools:           { file: "Tools", title: qsTr("도구"), parent: "system", icon: "configure" },
    about:           { file: "About", title: qsTr("정보"), parent: "system", icon: "help-about" },
    bluetooth:       { file: "Bluetooth", title: qsTr("Bluetooth 및 장치") },
    mouse:           { file: "Mouse", title: qsTr("마우스 및 터치패드"), parent: "bluetooth", icon: "input-mouse" },
    network:         { file: "Network", title: qsTr("네트워크 및 인터넷") },
    poweradv:        { file: "PowerAdvanced", title: qsTr("고급 전원 설정"), parent: "power", icon: "configure" },
    netprops:        { file: "NetworkProps", title: qsTr("네트워크 속성"), parent: "network", icon: "g:web" },
    personalisation: { file: "Personalisation", title: qsTr("개인 설정") },
    background:      { file: "Background", title: qsTr("배경"), parent: "personalisation", icon: "insert-image", tint: "accent" },
    colours:         { file: "Colours", title: qsTr("색"), parent: "personalisation" },
    apps:            { file: "Apps", title: qsTr("앱") },
    installed:       { file: "Installed", title: qsTr("설치된 앱"), parent: "apps" },
    defaultapps:     { file: "DefaultApps", title: qsTr("기본 앱"), parent: "apps" },
    startup:         { file: "Startup", title: qsTr("시작 프로그램"), parent: "apps" },
    keymapping:      { file: "KeyMapping", title: qsTr("키 매핑"), parent: "apps", icon: "g:gamepad", tint: "accent" },
    accounts:        { file: "Accounts", title: qsTr("계정") },
    time:            { file: "Time", title: qsTr("시간 및 언어") },
    shortcuts:       { file: "Shortcuts", title: qsTr("키보드 단축키"), parent: "time", icon: "input-keyboard" },
    appsupport:      { file: "AppSupport", title: qsTr("앱 호환성") },
    update:          { file: "Update", title: qsTr("업데이트 및 드라이버") }
}

// command-line / desktop-action aliases (delay-settings <alias>); a target may name a row: "page#key"
var alias = {
    "personalization": "personalisation", "wallpaper": "background", "colors": "colours", "theme": "colours",
    "dock": "personalisation", "taskbar": "personalisation", "touchpad": "mouse", "wifi": "network",
    "drivers": "update", "updates": "update", "autoupdate": "update#autoupdate", "language": "time", "hotkeys": "shortcuts", "keys": "shortcuts", "keymap": "keymapping", "gamecontrols": "keymapping",
    "battery": "power", "hotspot": "netprops#np-hotspot", "proxy": "netprops#np-proxy", "firewall": "network#firewall", "security": "network#firewall", "reset": "recovery", "snapshots": "recovery", "snapshot": "recovery", "restore": "recovery", "tweaks": "tools", "fix": "tools", "repair": "tools", "dns": "tools", "users": "accounts", "windows": "appsupport", "android": "appsupport", "anticheat": "appsupport",
    // KDE module names: delay-winx and others call "delay-settings kcm_x" directly (delay-kcm-route has the same map)
    "kcm_kscreen": "display", "kcm_nightlight": "display#d-night", "kcm_nightcolor": "display#d-night", "kcm_wallpaper": "background",
    "kcm_colors": "colours", "kcm_lookandfeel": "personalisation", "kcm_desktoptheme": "personalisation", "kcm_style": "personalisation",
    "kcm_pulseaudio": "sound", "kcm_networkmanagement": "network", "kcm_mobile_wifi": "network", "kcm_mobile_wired": "network",
    "kcm_bluetooth": "bluetooth", "kcm_powerdevilprofilesconfig": "power", "kcm_mobile_power": "power", "kcm_mouse": "mouse",
    "kcm_touchpad": "mouse#t-tap", "kcm_keyboard": "time#kbd", "kcm_clock": "time#t-manual", "kcm_regionandlang": "time#t-formats", "kcm_users": "accounts",
    "kcm_componentchooser": "defaultapps", "kcm_notifications": "notifications", "kcm_about-distro": "about",
    "kcm_autostart": "startup", "kcm_updates": "update"
}

function crumbOf(id) {
    var p = pages[id]
    if (!p) return ""
    return p.parent ? pages[p.parent].title + " › " + p.title : p.title
}
function iconOf(id) { var p = pages[id]; return p && p.parent ? p.parent : id }

// 여기 key는 그 페이지 파일 안의 key: 와 똑같아야 해요. 다르면 검색 결과를 눌러도 그 줄로 못 가요.
// [title, page, key, keywords]; order = result order (pages first, like the reference)
var rows = [
    [qsTr("마우스 및 터치패드"), "mouse", "", "mouse touchpad 마우스 터치패드 포인터"],
    [qsTr("키 매핑"), "keymapping", "", "key mapping mouse keyboard game 게임 키보드 마우스 조작"],
    ["Bluetooth", "bluetooth", "bt-power", "bluetooth 블루투스 mouse headset 이어폰 장치"],
    [qsTr("마우스 포인터 속도"), "mouse", "m-speed", "mouse pointer speed 커서"],
    [qsTr("기본 마우스 버튼"), "mouse", "m-primary", "primary mouse button left right 왼손 오른손"],
    [qsTr("스크롤 속도"), "mouse", "m-scroll", "scrolling speed wheel mouse 휠"],
    [qsTr("스크롤 방향 반대로"), "mouse", "m-natural", "reverse scrolling direction natural mouse"],
    [qsTr("탭하여 클릭"), "mouse", "t-tap", "tap to click touchpad mouse"],
    [qsTr("가운데 클릭 에뮬레이션"), "mouse", "m-middle", "middle click emulation mouse button 휠 클릭"],
    [qsTr("입력하는 동안 터치패드 끄기"), "mouse", "t-dwt", "disable touchpad while typing palm 손바닥"],
    [qsTr("터치패드 스크롤 방향"), "mouse", "t-natural", "touchpad scrolling direction mouse"],
    [qsTr("터치패드 커서 속도"), "mouse", "t-speed", "touchpad cursor speed mouse"],
    [qsTr("게임 컨트롤"), "keymapping", "gc-enabled", "game controls android mouse keyboard 안드로이드"],
    [qsTr("조준용 마우스 속도"), "keymapping", "gc-aim", "mouse speed for aiming 에임"],
    [qsTr("디스플레이"), "display", "", "display screen monitor resolution 화면 모니터 해상도"],
    [qsTr("해상도"), "display", "d-res", "resolution display 화면"],
    [qsTr("배율"), "display", "d-scale", "scale zoom hidpi 크기 확대"],
    [qsTr("새로 고침 빈도"), "display", "d-rate", "refresh rate hz 주사율"],
    [qsTr("야간 모드"), "display", "d-night", "night light 야간 블루라이트 따뜻"],
    [qsTr("밝기"), "display", "d-bright", "brightness 밝기"],
    [qsTr("주 디스플레이"), "display", "d-primary", "main primary display monitor multiple 여러 모니터 듀얼"],
    [qsTr("여러 디스플레이 배치"), "display", "d-side", "arrange multiple displays monitors position left right dual 위치 듀얼 모니터"],
    [qsTr("소리"), "sound", "", "sound audio volume speaker 오디오 볼륨 스피커"],
    [qsTr("출력 장치"), "sound", "s-out", "output speaker headphones 스피커 헤드폰"],
    [qsTr("입력 장치"), "sound", "s-in", "input microphone mic 마이크"],
    [qsTr("앱 볼륨"), "sound", "s-apps", "app volume per-app mixer 앱별 볼륨 믹서"],
    [qsTr("장치 프로필"), "sound", "s-profile", "sound card profile surround hdmi stereo headset 서라운드 프로필 헤드셋 스테레오"],
    [qsTr("알림"), "notifications", "", "notifications 알림"],
    [qsTr("방해 금지"), "notifications", "n-dnd", "do not disturb dnd 방해"],
    [qsTr("앱 및 다른 보낸 사람의 알림"), "notifications", "n-apps", "app notifications per app turn off 앱별 알림 끄기"],
    [qsTr("전원 및 배터리"), "power", "", "power battery sleep 전원 배터리 절전"],
    [qsTr("전원 모드"), "power", "p-perfmode", "power mode performance balanced saver 최고 성능 균형 절전 배터리 가볍게 효과 애니메이션 성능 모드"],
    [qsTr("게임 모드"), "power", "p-gamemode", "game mode gaming 게이밍 게임 Win+G Meta+G"],
    [qsTr("화면 끄기 및 절전"), "power", "p-sleep", "screen sleep timeout 절전 화면 끄기"],
    [qsTr("전원 단추를 누르면"), "power", "p-button", "power button action shutdown 전원 단추 버튼 종료"],
    [qsTr("노트북 덮개를 닫으면"), "power", "p-lid", "lid close laptop 덮개 노트북"],
    [qsTr("충전 한도"), "power", "p-charge", "battery charge limit threshold 80 배터리 충전 한도 수명"],
    [qsTr("저장소"), "storage", "", "storage disk space 디스크 용량"],
    [qsTr("복구"), "recovery", "", "recovery restore repair 복구 복원 시동 부팅"],
    [qsTr("이 PC 초기화"), "recovery", "reset", "reset this pc factory reinstall 초기화 공장 재설치 포맷"],
    [qsTr("고급 시작 옵션"), "recovery", "advanced", "advanced startup recovery environment uefi firmware bios 고급 시작 복구 환경 펌웨어 바이오스"],
    [qsTr("시스템 스냅샷"), "recovery", "snapshots", "snapshot rollback restore point 스냅샷 되돌리기 복원 지점 이전 상태"],
    [qsTr("복구 파티션"), "recovery", "partition", "recovery partition 복구 파티션"],
    [qsTr("도구"), "tools", "", "tools tweaks fix repair 도구 문제 해결 수리 고치기 최적화 서비스"],
    [qsTr("브라우저 프로필 메모리 동기화 (psd)"), "tools", "t-psd", "psd profile sync daemon browser ram 브라우저 프로필 메모리"],
    ["systemd-oomd", "tools", "t-oomd", "oomd out of memory oom 메모리 부족 멈춤"],
    [qsTr("Bluetooth 서비스"), "tools", "t-bluetooth", "bluetooth service 블루투스 서비스"],
    ["ananicy-cpp", "tools", "t-ananicy", "ananicy nice priority process 우선순위 프로세스"],
    [qsTr("DNS 서버"), "tools", "t-dns", "dns cloudflare google quad9 adguard 1.1.1.1 8.8.8.8 resolved 네임 서버"],
    [qsTr("패키지 데이터베이스 잠금 해제"), "tools", "t-unlock", "pacman db.lck lock unlock database 잠금 해제 데이터베이스"],
    [qsTr("패키지 서명 키 다시 설정"), "tools", "t-keyring", "keyring gpg pgp signature key pacman-key 키링 서명 키"],
    [qsTr("다운로드 미러 순위 다시 매기기"), "tools", "t-mirrors", "mirror mirrorlist rate-mirrors reflector 미러 속도 느림"],
    [qsTr("패키지 캐시 정리"), "tools", "t-cache", "package cache paccache clean 캐시 정리"],
    [qsTr("필요 없는 패키지 제거"), "tools", "t-orphans", "orphans orphan unused packages 고아 패키지 불필요"],
    [qsTr("모든 패키지 다시 설치"), "tools", "t-reinstall", "reinstall all packages repair broken 재설치 손상 복구"],
    [qsTr("게임 모드"), "tools", "t-gaming", "gaming mode game performance 게임 게이밍 성능"],
    [qsTr("Steam 게임 자동 최적화"), "tools", "t-steamauto", "steam launch options delay-game 스팀 시작 옵션 게임 최적화 자동 reflex 지연"],
    [qsTr("정보"), "about", "", "about system info pc specs 사양 정보 cpu ram"],
    [qsTr("PC 이름 바꾸기"), "system", "rename", "rename pc hostname 이름"],
    ["Wi-Fi", "network", "wifi", "wifi wireless 무선 네트워크"],
    [qsTr("비행기 모드"), "network", "airplane", "airplane mode 비행기"],
    [qsTr("이더넷"), "network", "ethernet", "ethernet wired 유선"],
    ["VPN", "network", "vpn", "vpn"],
    [qsTr("방화벽"), "network", "firewall", "firewall security port nftables 방화벽 보안 포트 차단 해킹"],
    [qsTr("네트워크 속성"), "netprops", "", "network properties ip dns 네트워크 속성"],
    [qsTr("IP 할당"), "netprops", "np-ip", "ip address static manual dhcp gateway 고정 IP 주소 게이트웨이"],
    [qsTr("DNS 서버"), "netprops", "np-dns", "dns server 서버"],
    [qsTr("데이터 통신 연결"), "netprops", "np-metered", "metered connection data limit 데이터 요금"],
    [qsTr("프록시 서버"), "netprops", "np-proxy", "proxy pac 프록시"],
    [qsTr("모바일 핫스팟"), "netprops", "np-hotspot", "hotspot tethering share internet 핫스팟 테더링 공유"],
    [qsTr("배경"), "background", "", "background wallpaper 배경 화면 바탕"],
    [qsTr("색"), "colours", "", "colours colors accent dark light mode 색 강조색 다크 라이트 테마"],
    [qsTr("강조색"), "colours", "accent", "accent colour color 강조"],
    [qsTr("모드 선택"), "colours", "mode", "dark light mode 다크 라이트"],
    [qsTr("독 및 작업 표시줄"), "personalisation", "dock", "dock taskbar top bar 독 작업 표시줄 상단 바"],
    [qsTr("독 자동 숨기기"), "personalisation", "autohide", "auto-hide dock 자동 숨기기"],
    [qsTr("애니메이션 효과"), "personalisation", "motion", "animation effects motion visual window minimize maximize fast off 애니메이션 효과 시각 효과 움직임 빠르게 끔"],
    [qsTr("설치된 앱"), "installed", "", "installed apps uninstall remove 제거 삭제 앱"],
    [qsTr("기본 앱"), "defaultapps", "", "default apps browser 기본 브라우저"],
    [qsTr("시작 프로그램"), "startup", "", "startup autostart 시작"],
    [qsTr("계정"), "accounts", "", "accounts user password 사용자 암호 비밀번호"],
    [qsTr("날짜 및 시간"), "time", "tz", "date time timezone 날짜 시간 표준 시간대"],
    [qsTr("날짜 및 시간 직접 설정"), "time", "t-manual", "set date time manually clock 수동 날짜 시간 직접"],
    [qsTr("언어"), "time", "lang", "language korean 언어 한국어"],
    [qsTr("지역 형식"), "time", "t-formats", "region formats locale date number currency 지역 형식 통화 숫자 단위"],
    [qsTr("키보드"), "time", "kbd", "keyboard layout input 키보드 입력 한영"],
    [qsTr("키보드 단축키"), "shortcuts", "", "keyboard shortcuts hotkeys keys win windows 단축키 바로 가기 키"],
    [qsTr("Windows 앱"), "appsupport", "windows", "windows exe wine proton 윈도우"],
    [qsTr("Android 앱"), "appsupport", "android", "android apk waydroid 안드로이드"],
    [qsTr("안티치트"), "appsupport", "eac", "anti-cheat eac easy anti cheat 안티치트 fortnite 포트나이트"],
    [qsTr("업데이트 확인"), "update", "check", "update upgrade 업데이트"],
    [qsTr("업데이트 알림"), "update", "autoupdate", "update notification notify kernel 업데이트 알림 자동 업데이트 커널"],
    [qsTr("드라이버"), "update", "drivers", "drivers nvidia amd intel gpu 그래픽 드라이버"]
]

// 검색: 제목이나 키워드에 친 글자가 들어 있는 줄을 위에서부터 12개까지만 골라요.
function search(q) {
    q = (q || "").trim().toLowerCase()
    if (!q) return []
    var res = []
    for (var i = 0; i < rows.length; i++) {
        var r = rows[i]
        if (r[0].toLowerCase().indexOf(q) >= 0 || r[3].toLowerCase().indexOf(q) >= 0) {
            var crumb = r[2] === "" ? (pages[r[1]].parent ? crumbOf(r[1]) : pages[r[1]].title) : crumbOf(r[1])
            res.push({ title: r[0], page: r[1], key: r[2], crumb: crumb, icon: iconOf(r[1]), glyph: pages[r[1]].icon || "", tint: pages[r[1]].tint || "" })
        }
        if (res.length >= 12) break
    }
    return res
}

function esc(s) { return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }

// highlight matched characters in accent
function mark(title, q, color) {
    q = (q || "").trim()
    var i = title.toLowerCase().indexOf(q.toLowerCase())
    if (!q || i < 0) return esc(title)
    return esc(title.substr(0, i)) + "<font color='" + color + "'>" + esc(title.substr(i, q.length)) + "</font>" + esc(title.substr(i + q.length))
}
