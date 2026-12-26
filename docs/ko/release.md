# 배포 (ISO와 저장소)

이 문서는 DelayOS를 빌드 없이 받을 수 있게 올리는 절차입니다. 올리기(공개)는 계정과 서명 키가 있는 사람이 직접 합니다.

## 1. ISO 올리기

1. [압축 ISO 제작 방법](../../tools/compact/README.md)에 따라 한국어판과 글로벌판을 만듭니다. [배포용 부팅 파일의 서명](secure-boot.md)을 확인하고 각 ISO와 이름이 일치하는 `.iso.sha256` 파일을 준비합니다.
2. `tools/compact/check-pair.py`로 두 이미지의 패키지 목록, 기본 언어와 부팅 옵션을 대조합니다. `tools/verify-iso.py`로 각 ISO의 전체 내용을 따로 검사합니다.
3. 가상 머신에서 오프라인 설치를 마치고 ISO를 분리합니다. 설치 디스크에서 로그인과 복구 환경 진입을 각각 시험합니다.
4. [2026.12.24 베타](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.24-beta)부터 두 ISO와 체크섬 두 개를 GitHub Releases에 직접 첨부합니다. 이번 ISO는 각각 1,995,243,520바이트입니다. 공개 후 다운로드 주소와 체크섬을 확인하고 홈페이지, README와 Windows 설치 도우미의 주소를 맞춥니다.

## 2. 패키지 저장소 `[delayos]`

설치된 시스템이 `pacman -Syu`로 업데이트를 받으려면 저장소가 24시간 켜져 있어야 합니다.

- 정적 파일 호스팅이면 충분합니다(GitHub Pages, Cloudflare R2/Pages). `tools/repo-update.sh`가 만든 디렉터리(`*.pkg.tar.zst`, `delayos.db`, `.sig`)를 그대로 올립니다.
- 패키지에 서명 키로 서명합니다(`tools/repo-common.sh`). 서명 키는 개인 PC 밖에 백업하고 저장소에 올리지 않습니다.
- 올린 뒤 새 VM에서 `pacman -Syu`가 되는지 확인합니다.

## 3. 알리기 전에 확인할 것

- README의 "받기"에 실제 링크와 `sha256` 값을 적습니다.
- 확인하지 못한 기능(예: 포트나이트 실행)을 되는 것처럼 쓰지 않습니다. `docs/ko/eac-linux-v2.md`의 상태 설명과 맞춥니다.
- 시연 영상/스크린샷은 실제 화면을 녹화합니다(부팅, 게이밍 모드 전환, 설정 앱).
