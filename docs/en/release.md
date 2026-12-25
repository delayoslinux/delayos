# Release (ISO and Repository)

This document describes how to publish DelayOS so people can get it without building it. Publishing is done by hand by someone who has the accounts and the signing key.

## 1. Uploading the ISO

1. Build the Korean and global images using the [compact media guide](../../tools/compact/README.md). Check the [boot signatures](secure-boot.md) and prepare one matching `.iso.sha256` file per ISO.
2. Run `tools/compact/check-pair.py` to compare package lists, default languages and boot options. Run `tools/verify-iso.py` on each image to check its contents.
3. Install each image offline in a disposable VM. Disconnect the ISO, then test login and boot the recovery partition.
4. Attach both ISOs and both checksums directly to GitHub Releases. The [December 24 beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.24-beta) uses 1,995,243,520 bytes per image. Check the public downloads and hashes before updating the website, READMEs and Windows setup assistant.

## 2. Package repository `[delayos]`

For installed systems to receive updates with `pacman -Syu`, the repository must be online 24 hours a day.

- Static file hosting is enough (GitHub Pages, Cloudflare R2/Pages). Upload the directory created by `tools/repo-update.sh` (`*.pkg.tar.zst`, `delayos.db`, `.sig`) as it is.
- Sign the packages with the signing key (`tools/repo-common.sh`). Back up the signing key outside your personal PC and do not upload it to the repository.
- After uploading, check that `pacman -Syu` works in a fresh VM.

## 3. Checklist before announcing

- Put the actual link and the `sha256` value in the README's "Download" section (받기).
- Do not write about features that have not been verified (for example, running Fortnite) as if they work. Keep it consistent with the status description in `docs/en/eac-linux-v2.md`.
- Record demo videos/screenshots from the real screen (booting, switching to gaming mode, the settings app).
