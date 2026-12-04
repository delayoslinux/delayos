# Install editions: gone

The installer used to have a "Software" page ("How much of DelayOS should be installed?", Korean: "DelayOS를 얼마나 설치할까요?") with two choices, Recommended (Full) and Minimal. **That page and the editions are gone.** Every installation is the same.

## Why

To make the ISO smaller (about 3.5 GB: 3,482,845,184 bytes for 2026.12.04), the big apps left the image and the install medium: LibreOffice, GIMP, Lutris, Bottles, Docker and the rest install from the Store in one click. There is no web browser in the image either: the welcome wizard offers Chrome, Firefox, Edge, Brave, Opera or Vivaldi, and the Store has them. What the medium still carries next to the live image (`profile/packages-medium.x86_64`) is Wine and Delay Engine's Proton (`proton-delayos`) plus small hardware and file helpers (printers and scanners, fingerprint readers, screen rotation, Windows file sharing, AppImage, metric-compatible fonts). Full and Minimal no longer differed in a way worth a page.

## What every installation gets

- The whole live image, and every package of the medium except the `ondemand` ones (input methods of other languages, installed by `delay-setlang` when that language is chosen): `delay-postinstall` runs `delay-medium install`. What cannot be installed from the medium is queued for `delay-medium-apps.service` (first start with a network).
- From the network, when there is one (`/usr/lib/delayos/delay-online-setup`):
  - the kernel headers and compilers (`linux-delayos-headers`, gcc, clang, ...). The image carries its DKMS modules already built and leaves these out; they are needed again for the next kernel update. Offline, `delay-online-setup.service` installs them at the first start with a network, and the update of Settings (`delay-sys-helper upgrade`) adds them to the transaction when they are missing.
  - the fallback kernel `linux-lts` (+ `linux-lts-headers` when a DKMS package is installed), at install time only ("LTS fallback kernel skipped (offline)" in the log otherwise).
  - the NVIDIA driver (`nvidia-open-dkms`, `nvidia-utils`, `lib32-nvidia-utils`) on a PC with an NVIDIA GPU of the Turing generation (GTX 16xx / RTX 20xx) or newer (`delay-gpu-setup`). Offline, the same service installs it at the first start with a network and shows a notification before and after. Older NVIDIA GPUs stay on nouveau. `nvidia-settings` and `nvidia-prime` come from the Store.
- The power mode is not changed by the installer (the old Minimal choice set "saver"; Settings has the power modes).

## PCs installed as Minimal before

`delay-edition` is kept only for them: `delay-edition status` prints `minimal`, and the Store's "추천 구성 다시 설치" (`delay-sys-helper edition-full` -> `delay-edition restore`) installs what Minimal removed (`/var/lib/delay/edition-removed`, `usr/share/delayos/minimal-remove.list`) and the medium packages, and drops `MODE=saver` from `/etc/delay/mode.conf`. `delay-edition apply` does nothing any more.

Callers that still pass `DELAYOS_SOFTWARE=minimal` (`delay-autoinstall`, `delay-deploy`) are ignored by `delay-postinstall`.
