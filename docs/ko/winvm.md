# Delay Engine — Windows VM 모드

Wine·Proton으로 안 되는 Windows 앱(Office, Adobe, AutoCAD, Visual Studio 등)을 Windows 가상 머신에서 돌리고,
**앱 창만** DelayOS 바탕화면에 띄웁니다. 바탕화면·독·상단바는 그대로 DelayOS이고, Windows 앱 창은 다른 앱처럼
독·Alt+Tab·최소화로 다룹니다.

## 쓰는 법

1. **Delay Engine 설정**(`delay-winengine --settings`) → **Windows VM** 카드.
2. 처음이면 **구성 요소 설치**(qemu-base, edk2-ovmf, swtpm, freerdp — 약 200 MB).
3. **Windows ISO 선택…** → Microsoft에서 받은 Windows 10/11 ISO. 메모리(기본 4 GB)·디스크(기본 40 GB)를 고르고,
   Microsoft 소프트웨어 사용 조건 동의에 체크 → **Windows VM 만들기**. 설치는 사람 손 없이 20~40분 걸립니다.
4. 끝나면 VM 안 시작 메뉴의 앱이 DelayOS 시작 메뉴에 "Windows (VM)" 항목으로 생깁니다.
5. `.exe` 별 실행 방식에서 **Windows VM**을 고르거나, Wine으로도 안 열린 프로그램의
   "열 수 없습니다" 창에서 **Windows VM에서 열기**를 누릅니다.

## 동작

| 항목 | 방식 |
|---|---|
| VM | QEMU/KVM, 화면 없음(headless), q35 + UEFI(Secure Boot) + TPM 2.0(swtpm) — Windows 11 요건 충족 |
| 디스크·네트워크 | AHCI, e1000e: Windows 기본 드라이버로 동작(따로 받는 드라이버 없음) |
| 창 | FreeRDP RemoteApp(`xfreerdp3 /app:`), 127.0.0.1의 RDP 포트로만 연결 |
| 공유 | 홈 폴더 = Windows의 `\\tsclient\home`, 클립보드 양방향, 소리 |
| 앱 목록 | VM 안 작업(15분마다)이 시작 메뉴 `.lnk` 목록과 아이콘을 COM1으로 보냄 → `delay-winvm sync` |
| 메모리 | 마지막 Windows 앱을 닫고 10분 뒤 VM 상태를 디스크에 저장하고 끔 → 메모리 전부 반환. 다음 실행 때 이어서 시작 |
| 파일 | `~/.local/share/delay/winvm/` (디스크 이미지, UEFI 변수, TPM, 설정, 저장된 상태) |

계정 비밀번호는 무작위로 만들어 `conf`(권한 600)에만 두고, FreeRDP에는 표준 입력으로 넘깁니다(명령줄에 안 보임).

## 하지 않는 것

- Windows ISO·라이선스를 배포하지 않습니다. ISO는 사용자가 고릅니다. 일반 다중 에디션 ISO에는 Pro를 고르는
  Microsoft 공개 설치 키만 넣고(정품 인증 아님), 정품 인증은 사용자가 합니다.
- 안티치트로 막힌 게임에는 VM으로 열기를 제안하지 않습니다(우회 금지).
- 메모리 8 GB 미만 PC에는 경고를 보여 줍니다(만들기는 사용자가 정할 때만).

## 명령

```
/usr/lib/delayos/delay-winvm status|check|create ISO [RAM_MB] [DISK_GB]|start|save|stop|app WINPATH [NAME]|open FILE|sync|remove
```
