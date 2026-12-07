# Release (ISO and Repository)

This document describes how to publish DelayOS so people can get it without building it. Publishing is done by hand by someone who has the accounts and the signing key.

## 1. Uploading the ISO

1. Build the ISO with `tools/vm/build-vm.ps1` (Windows) or `sudo ./build.sh` (Arch). The output is `out/delayos-YYYY.MM.DD-<flavor>-x86_64.iso` (`global` or `ko`) and its `.sha256`.
2. Check booting and installation in a virtual machine (`tools/vm/testvm.ps1`, `tools/vm/autotest.ps1`).
3. Publish only ISOs signed with the signing key (`tools/iso-secureboot.sh`, [docs/en/secure-boot.md](secure-boot.md)). Do not publish unsigned ISOs made for testing.
4. The ISOs are larger than the GitHub Releases limit (2 GiB per file): upload them and the `.sha256` files to SourceForge (folder = version) and dl.delayos.org, and put only the links and the hashes into the GitHub Release `v<version>`.

## 2. Package repository `[delayos]`

For installed systems to receive updates with `pacman -Syu`, the repository must be online 24 hours a day.

- Static file hosting is enough (GitHub Pages, Cloudflare R2/Pages). Upload the directory created by `tools/repo-update.sh` (`*.pkg.tar.zst`, `delayos.db`, `.sig`) as it is.
- Sign the packages with the signing key (`tools/repo-common.sh`). Back up the signing key outside your personal PC and do not upload it to the repository.
- After uploading, check that `pacman -Syu` works in a fresh VM.

## 3. Checklist before announcing

- Put the actual link and the `sha256` value in the README's "Download" section (받기).
- Do not write about features that have not been verified (for example, running Fortnite) as if they work. Keep it consistent with the status description in `docs/en/eac-linux-v2.md`.
- Record demo videos/screenshots from the real screen (booting, switching to gaming mode, the settings app).
