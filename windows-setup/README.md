# DelayOS 설치 도우미 (DelayOS-Setup.exe)

Windows에서 DelayOS를 Windows 옆(또는 다른 드라이브)에 설치하고, USB 설치 디스크를 만들고, ISO를 내려받는 앱입니다.
C# .NET 8 WPF, 자체 포함 단일 exe.

- 사용법, 동작 방식, 안전 규칙, 제거, ISO 주소 설정, 서명: [docs/ko/windows-setup.md](../docs/ko/windows-setup.md)
- 빌드: `powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1` (테스트 → `windows-setup\out\DelayOS-Setup.exe`)
- 데모(아무것도 바꾸지 않음): `DelayOS-Setup.exe --demo`, 화면 PNG: `--screenshots <폴더>`
- 설치 USB 쪽 자동 설치: `profile/airootfs/usr/local/bin/delay-autoinstall`
