# DelayOS development

## 2026-12-24 · Linux 7.4 and offline recovery

[Download the signed 2026.12.17 beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.17-beta) for Linux 7.3.9. The following work is in the source tree. There is no 7.4 release ISO yet.

| Area | Checked locally | Still to verify |
|---|---|---|
| Kernel | Built the general and EAC kernels with 7.4 patches, including BORE and BBRv3. Built NVIDIA 580 and open modules, xpadneo and v4l2loopback. | Signed boots on physical machines, GPU drivers and anti-cheat support |
| Desktop | Tested shell configuration, event handling, low-memory policy and native builds. | Input latency, display scaling and task switching on physical hardware |
| Windows apps | Tested the launcher with disposable KVM guests, including forced exits and managed saves. | Windows RemoteApp, Photoshop, pen input and GPU acceleration |
| Recovery | Tested the recovery environment in virtual disks with BIOS and UEFI layouts. | End-to-end install and restore from the final signed image |
| Media | Checked VM runtime files, offline package contents, recovery kernel reference and the size boundary in tests. | One signed ISO at or below 2,000,000,000 bytes with all components present |

### Local checks

Run from the repository root on Arch Linux. These tests use fixtures. They do not sign media or launch a Windows guest.

```sh
bash tools/content-pkgs.sh check
bash tools/test-delay-hwtier.sh
python3 -IB tools/test-winapp.py
python3 -IB tools/test-media.py
dotnet run -c Release --project windows-setup/DelayOS.Setup.Tests
```

See the [Windows app guide](docs/en/winapp-vm.md) or [한국어 안내](docs/ko/winapp-vm.md).

## 2026-12-03 (later): languages, credits, recovery session
- README.md (English) / README.ko.md with Credits and a Recovery section.
- New SDDM session "Plasma (stock, recovery)" (`delay-stock-session`, DELAY_STOCK=1 skips the DelayOS env scripts, own XDG_CONFIG_HOME ~/.config/delay-stock). Not yet tested in a real login.
- i18n: app texts use qsTr + compiled .qm (tools/i18n.py ts + lrelease). A Python QTranslator DEADLOCKS (GIL vs QML loader thread): never use one. DelayStrap verified in English in a VM. Other apps + shared widgets (toggle "켬/끔") are next.
- Boot menu Korean/English + delay-livelang; delay-postinstall switches the installed system to English/US keyboard (unverified in a real install).
- docs split into docs/ko and docs/en (en: secure-boot, eac-linux-v2, release, i18n); `docs/NAME.md` references across the repo were rewritten to docs/ko/NAME.md.
- delay-eac and delay-bench messages: English default, Korean when the locale is ko.
