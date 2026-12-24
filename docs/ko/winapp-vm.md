# DelayOS에서 전용 Windows VM의 Photoshop 창 사용하기

앱 메뉴에서 **Photoshop (Windows)** 을 열면 전용 VM을 기동하거나 저장된 상태에서 다시 시작한다. FreeRDP가 Windows의 RemoteApp 창을 KWin에 전달한다. Linux 작업 표시줄과 Alt+Tab에서 전환할 수 있도록 앱에 전용 창 클래스를 지정했다. 지금은 VM 한 대에서 Photoshop 한 세션과 그 세션의 여러 창을 관리한다.

## 준비 조건

- DelayOS에서 KVM을 사용할 수 있어야 한다. 호스트에 맞는 CPU와 펌웨어 가상화 설정, `/dev/kvm` 접근 권한, KWin과 XWayland, 사용자 libvirt 세션과 systemd 사용자 관리자가 필요하다. 실행기는 `systemd-run`과 `setpriv`를 사용한다. 가상화가 불가능한 기기에서는 실행을 거절한다.
- 정상적인 RemoteApp 게시 권한과 사용권이 있는 전용 Windows 환경에 Photoshop과 관련 드라이버를 준비한다. 별칭 기본값은 `Photoshop`이다. 일반 원격 데스크톱만 켜면 앱 게시 단계가 빠진다. 설치 이미지와 Windows·Adobe 라이선스, 실제 VM 디스크는 제공물에 포함하지 않았다.
- 전용 VM은 `qemu:///session`에 영구 등록하고 자동 시작을 끈 뒤 완전히 종료한다. 사용할 계정에 앱 접근 권한이 있어야 한다. VM 콘솔 뷰어의 자동 실행도 끈다. 기존 세션과 함께 쓰는 VM에는 연결하지 않는다.
- 이 호스트의 `127.0.0.1:33891`에서 전용 게스트의 RDP 포트로만 전달한다. 게스트에서 NLA를 사용하고 신뢰할 수 있는 관리 경로로 RDP 서버 인증서의 SHA-256 지문을 확인한다. DelayOS 부팅 서명 키와는 별개다.
- 저장 상태에는 작업 중인 문서와 메모리 내용이 담길 수 있다. 전용 계정의 보호된 저장소에 게스트 RAM 크기 이상의 여유 공간을 확보한다. 저장 상태가 백업을 대신하지는 않는다.

## libvirt 장치 설정 예시

아래는 기존 도메인의 `devices` 안에서 검토할 두 장치의 예시다. 기존 NIC의 MAC과 주소를 보존하고, 같은 역할의 장치를 중복으로 만들지 않는다. Windows에서 VirtIO 네트워크와 balloon 드라이버를 준비한 경우에 사용한다. 실행기는 이 XML을 자동 변경하지 않는다.

```xml
<interface type='user'>
  <backend type='passt'/>
  <model type='virtio'/>
  <portForward proto='tcp' address='127.0.0.1'>
    <range start='33891' to='3389'/>
  </portForward>
</interface>
<memballoon model='virtio' autodeflate='on' freePageReporting='on'>
  <stats period='3'/>
</memballoon>
```

[libvirt 네트워크와 포트 전달](https://libvirt.org/formatdomain.html#userspace-slirp-or-passt-connection)과 [메모리 풍선 장치](https://libvirt.org/formatdomain.html#memory-balloon-device)에 정의된 옵션이다. 지원 여부는 설치된 QEMU·libvirt와 게스트 드라이버에 따라 달라진다. Windows에서 통계 수집 서비스가 필요할 수 있다.

## 등록과 실행

1. `virsh -c qemu:///session list --all --uuid`로 전용 VM의 UUID를 확인한다.
2. `delay-winapp --setup` 또는 앱 메뉴의 **Windows VM 설정**에서 UUID, 로컬 포트, 게시 별칭, Windows 계정과 RDP 인증서 지문을 등록한다. 지문은 16진수 64자리이며 콜론과 공백을 허용한다.
3. `delay-winapp --check`로 사전 조건을 확인한다. 이 명령은 VM을 켜지 않으며 실제 로그인, 인증서 일치 여부, 앱 게시 상태까지 검사할 수는 없다.
4. 앱 메뉴에서 Photoshop을 열고 암호를 입력한다. 취소하면 VM이 시작되지 않는다. 처음 실행할 때 설정이 없으면 설정 창부터 열린다. 암호는 실행할 때마다 받으며 설정 파일과 명령행에 기록하지 않는다. 기본 드라이브와 클립보드 공유를 끄고 키보드 독점을 해제한다.
5. 모든 앱 창을 닫으면 실행기가 게스트 상태를 디스크에 저장하고 VM을 정지한다. 최소화한 창도 열린 것으로 센다. 앱이 안정적으로 열린 뒤에는 마지막 창이 사라지고 250ms, 초기 화면 전환에는 2초를 기다린다. 상태를 실제로 저장하는 시간은 별도다.

## RAM 관리

- RAM이 고정된 VM, 명시적 대형 페이지 또는 호스트 장치 패스스루를 사용하는 VM, balloon을 제공하지 않는 VM은 건너뛴다. [Adobe 요구 사양](https://helpx.adobe.com/photoshop/system-requirements.html)은 버전과 작업에 따라 확인한다. 대형 문서는 여유 RAM이 더 필요하다.
- 앱 창이 열린 뒤 6초부터 3초마다 확인한다. 유효한 여유 메모리가 연속 3번 충분할 때에만 512MiB를 반환하도록 요청한다. 감축 후에도 원래 할당량의 75%와 9GiB 중 큰 값 이상을 남긴다. 예를 들어 8GiB는 그대로 두고 16GiB는 최대 4GiB까지만 줄인다.
- 여유 RAM이 2GiB 미만이거나 스왑 출력이 증가하면 원래 할당량으로 복원을 요청하고 60초간 감축을 멈춘다. 통계가 누락되거나 오래되면 감축을 중지하고 연속 3회 실패 시 복원을 요청한다. 종료 전에도 복원을 요청한다. 실제 회수량과 복원 소요 시간은 게스트에 따라 달라진다. 통계 필드는 [libvirt 도메인 API](https://libvirt.org/html/libvirt-libvirt-domain.html#virDomainMemoryStats)를 따른다.
- 빈 페이지 반환은 위의 할당량 조절과 독립적인 기능이다. 게스트가 지원할 때 호스트의 실제 메모리 점유를 줄일 수 있다. 게스트 안의 여유 메모리 수치만으로 효과를 판단하지 않는다.

## 장애 대응과 검증 범위

앱을 실행할 때에만 `systemd-run --user`로 임시 서비스를 만든다. VM이 꺼져 있을 때 실행기가 대기하거나 주기적으로 상태를 확인하지 않는다. 실행 중이거나 자동 시작이 설정된 VM은 거부한다. 다른 관리자가 재시작한 VM은 실행 ID를 다시 확인해 건드리지 않도록 했다. RDP 준비 대기는 최대 약 150초, 첫 앱 창 대기는 약 90초다. 인증서가 바뀌면 새 지문을 따로 확인한 뒤 다시 등록한다.

실행기가 강제로 종료되면 제어 파이프가 닫힌다. 이때 임시 서비스의 [종료 처리](https://man7.org/linux/man-pages/man5/systemd.service.5.html)가 해당 VM의 UUID와 실행 ID를 확인한 다음 메모리 설정을 복원하고 [저장 후 정지](https://libvirt.org/html/libvirt-libvirt-domain.html#virDomainManagedSave)를 요청한다. 이 과정은 즉시 끝나지 않는다. 실제 게스트의 메모리 사용량과 저장장치 속도에 따라 시간이 달라진다. 저장된 게스트는 다음 실행 때 이어서 사용할 수 있다.

상태 저장이 실패하면 정상 종료를 요청하고 최대 45초간 확인한다. 실패가 계속되면 일시정지를 시도하고 경고한다. 문서 손실을 막기 위해 강제로 전원을 끄지 않는다. systemd 사용자 관리자와 libvirt의 장애, 저장 공간 부족 또는 동시에 여러 프로세스가 중단되는 상황에서는 정지를 보장할 수 없다. 일시정지된 VM은 RAM을 계속 점유할 수 있다. 이 경우 `virsh -c qemu:///session list --all`로 상태를 확인하고 전용 VM에서 문서를 먼저 저장한다.

격리된 Linux KVM 시험에서 실행 중과 시작 중의 실행기 강제 종료, 서비스 프로세스 종료, 메모리 통계 수집 도중 종료, 메모리 회수 뒤 종료를 포함한 9건 모두 저장 후 정지했다. 10GiB 게스트를 9.5GiB로 낮춘 뒤 실행기를 종료한 경우 저장된 메모리 할당량은 10GiB로 복원됐다. FreeRDP 명령행, KWin의 시험 창 두 개와 작업 표시줄·Alt+Tab 동작도 확인했다. 실제 Windows·Adobe 연결, 펜 입력, 색 관리, GPU 가속, 파일 대화상자와 여러 모니터는 추가 확인이 필요하다. [FreeRDP 3 옵션 설명](https://man.archlinux.org/man/xfreerdp3.1.en)과 [X11 창 클래스 처리](https://github.com/FreeRDP/FreeRDP/blob/master/client/X11/xf_window.c)를 참조한다.
