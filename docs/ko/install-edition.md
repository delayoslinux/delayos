# 설치 구성(에디션): 없어졌습니다

예전 설치 프로그램에는 "소프트웨어" 페이지("DelayOS를 얼마나 설치할까요?")가 있어서 추천 구성(전체)과 최소 중 하나를 골랐습니다. **이 페이지와 구성 선택은 없어졌습니다.** 모든 설치가 똑같습니다.

## 이유

ISO를 줄이려고(약 3.5 GB: 2026.12.04 기준 3,482,845,184바이트) 큰 앱을 이미지와 설치 미디어에서 뺐습니다. LibreOffice, GIMP, Lutris, Bottles, Docker 같은 앱은 Store에서 한 번에 설치합니다. 웹 브라우저도 이미지에 없습니다: 환영 마법사에서 Chrome, Firefox, Edge, Brave, Opera, Vivaldi 중 하나를 고르거나 Store에서 설치합니다. 미디어가 라이브 이미지 옆에 아직 싣는 것(`profile/packages-medium.x86_64`)은 Wine과 딜레이엔진의 Proton(`proton-delayos`), 그리고 작은 하드웨어·파일 도우미(프린터와 스캐너, 지문 인식기, 화면 회전, Windows 파일 공유, AppImage, 호환 글꼴)뿐입니다. 전체와 최소의 차이가 페이지 하나를 둘 만큼 크지 않게 되었습니다.

## 모든 설치에 들어가는 것

- 라이브 이미지 전체와, `ondemand` 패키지(다른 언어의 입력기: 그 언어를 고르면 `delay-setlang`이 설치)를 뺀 미디어의 모든 패키지: `delay-postinstall`이 `delay-medium install`을 실행합니다. 미디어에서 설치하지 못한 것은 `delay-medium-apps.service`가 인터넷에 처음 연결된 시작 때 설치합니다.
- 인터넷이 있으면 인터넷에서(`/usr/lib/delayos/delay-online-setup`):
  - 커널 헤더와 컴파일러(`linux-delayos-headers`, gcc, clang 등). 이미지에는 DKMS 모듈이 이미 빌드되어 있고 이것들은 빠져 있습니다. 다음 커널 업데이트 때 다시 필요합니다. 오프라인이면 `delay-online-setup.service`가 인터넷에 처음 연결된 시작 때 설치하고, 설정의 업데이트(`delay-sys-helper upgrade`)도 빠져 있으면 같은 트랜잭션에 넣습니다.
  - 대체 커널 `linux-lts`(DKMS 패키지가 있으면 `linux-lts-headers`도): 설치할 때만. 오프라인이면 로그에 "LTS fallback kernel skipped (offline)"이 남습니다.
  - NVIDIA GPU(Turing 세대, GTX 16xx / RTX 20xx 이상)가 있는 PC의 NVIDIA 드라이버(`nvidia-open-dkms`, `nvidia-utils`, `lib32-nvidia-utils`, `delay-gpu-setup`). 오프라인이면 같은 서비스가 인터넷에 처음 연결된 시작 때 설치하고, 시작과 끝에 알림을 띄웁니다("NVIDIA 드라이버를 설치하는 중… 끝나면 다시 시작하세요"). 그 전 세대 NVIDIA GPU는 nouveau를 씁니다. `nvidia-settings`와 `nvidia-prime`은 Store에서 설치합니다.
- 설치 프로그램은 전원 모드를 바꾸지 않습니다(예전 최소 구성은 '절전'으로 시작했습니다. 전원 모드는 설정에 있습니다).

## 예전에 최소로 설치한 PC

`delay-edition`은 이 PC들 때문에만 남아 있습니다. `delay-edition status`는 `minimal`을 출력하고, Store의 "추천 구성 다시 설치"(`delay-sys-helper edition-full` -> `delay-edition restore`)는 최소 구성이 지운 패키지(`/var/lib/delay/edition-removed`, `usr/share/delayos/minimal-remove.list`)와 미디어 패키지를 설치하고 `/etc/delay/mode.conf`의 `MODE=saver`를 지웁니다. `delay-edition apply`는 이제 아무것도 하지 않습니다.

아직 `DELAYOS_SOFTWARE=minimal`을 넘기는 호출(`delay-autoinstall`, `delay-deploy`)은 `delay-postinstall`이 무시합니다.
