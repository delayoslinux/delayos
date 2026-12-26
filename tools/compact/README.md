# Compact 7.4 installation media

This is a second pass for a prepared offline image. The normal build stays available. The prototype assumes the layout of the December 2026 DelayOS media, a linux-delayos 7.4 kernel (7.4.0-1 in the December 24 media, 7.4.0-2 in the December 25 media), x86-64, a matching signed kernel and an XZ live initramfs. Use a trusted, local build directory with at least 50 GiB free. The reader runs on the live medium. The installed root and the recovery partition are ordinary filesystems.

## How the medium works

- The physical ISO carries the signed kernel, the extended initramfs, the boot catalogs and a read-only SquashFS volume. Windows Setup can read the offline index and the requested package list directly.
- The volume holds an index and independently compressed XZ blocks. The builder shares duplicate data across the live image, recovery and package archives. It refers to matching spans in the kernel and early initramfs. Recompressing a Zstandard object is allowed only when the build reproduced every byte.
- The Archiso hook opens the volume read-only. A FUSE process exposes the two inner SquashFS files and pacman repository under their usual installation paths. The default cache limit is one tenth of physical memory, bounded between 48 and 640 MiB. Codec scratch space and kernel cache are additional. A cold boot from slow storage can take longer.
- The mounted live image has its own SHA-512. The physical volume has a different SHA-512. The verifier reads the complete virtual content, verifies the media manifest and both SHA-512 values, checks the offline database, and compares its exposed index with the Windows staging files. A matching digest only proves consistency. Always verify the origin of the ISO separately.

## Build inputs

Use Arch Linux with Python 3.14, GCC, libfuse3, liblzma, libzstd, libarchive, squashfs-tools, libisoburn, mtools, util-linux and binutils. Keep libzstd identical on the builder and inside the live initramfs. Use a kernel with FUSE, loop, SquashFS and XZ support. Keep this directory structure under the first argument.

```text
tree/                                   prepared live root with its pacman database
boot/vmlinuz-linux-delayos               signed live kernel
boot/initramfs-linux-delayos.img         base live initramfs with hooks/archiso and hooks/plymouth
live-raw.sfs  live.pf                    live SquashFS and the matching unsquashfs pseudo file
re-raw.sfs    re.pf                      recovery SquashFS and the matching pseudo file
recovery/                               contents of delayos/recovery/delayos-re including boot/x86_64
pkgs/                                   local repository with regular files, install.list and delayos-medium.db
```

Create both raw images from their corresponding root directories with owner and permissions preserved. Use an isolated build environment that preserves ownership. For the live image the equivalent commands are

```sh
mksquashfs tree live-raw.sfs -noappend -noD -noF -no-fragments -no-sparse -b 1M -root-uid 0 -root-gid 0 -root-mode 0755
unsquashfs -pf live.pf -no-progress live-raw.sfs
```

Use the same options for the recovery tree with root mode 0555. The recovery kernel reference must identify the kernel installed under `tree/usr/lib/modules/<release named in general/kernel-release>/vmlinuz`. Keep the normal recovery link from `tree/usr/share/delayos/recovery/image` to `/run/archiso/bootmnt/delayos/recovery`. For archive deduplication, decompress the original package streams into plain `.pkg.tar` files, keeping their contents intact, then generate a fresh database with repo-add. Materialize the database as a regular file. Keep any required package signatures and their original signed archives together. Repacking changes the outer file digest and invalidates a detached signature over it.

Use the matching ISO and FAT image produced by the Secure Boot pass. Do not mix languages, signing chains or bootloader versions. Use a new date on the same monthly volume and a fresh work directory. The builder checks the date marker and replays the original BIOS and EFI boot layout.

```sh
bash tools/compact/build.sh /build/stage /build/seed.iso /build/esp.img /build/compact 2026-12-24 ko
```

The number of compression workers defaults to four. Set `JOBS` to lower the peak memory footprint. An optional `BOOT_FILES` JSON array of relative paths groups files read during the live boot. It only influences ordering. Size depends on the inputs. A build above 2,000,000,000 bytes fails the size gate.

## Verify an image independently

Run from the repository root. Use the reader built from the reviewed source here. The verifier does not mount anything or run executables supplied by an ISO. Allow at least 13 GiB of free temporary space.

```sh
bash tools/compact/build-reader.sh /build/check-reader
python3 -IB tools/compact/test-reader.py /build/check-reader
python3 -IB tools/verify-iso.py /build/compact/image/*.iso --compact-reader /build/check-reader \
    --live-root /build/stage/tree --offline-list profile/packages-medium.x86_64 \
    --kernel-sha256 "$(cut -d' ' -f1 /build/stage/recovery/boot/x86_64/kernel.sha256)" --release
```

Before release, boot the actual ISO through BIOS and UEFI. Test offline installation on a disposable disk. Remove the medium, boot the installed system, check for deferred packages in `/var/lib/delay/medium-pending` and start the installed recovery environment. Secure Boot, input latency, GPU support and individual games require separate tests.

## Check the Korean and global images together

After checking each image independently, run the pair check with the Korean file first.

```sh
python3 -IB tools/compact/check-pair.py out/ko/*.iso out/global/*.iso
```

It reads the boot configurations, checks the default and alternate languages, and requires matching build dates, package lists and payload manifests. It also checks the size and safe graphics settings of each file. The full verifier must still read and validate the actual payload of both files. Test safe graphics from the boot menu as well as the default entry.

Set `COMPACT_CACHE` to the `cache` directory of an earlier work directory (and `COMPACT_LEVELS` to its `levels.json`) to reuse compressed blocks. `block.py` keys every block by the SHA-256 of its content, so only changed data is compressed again. The December 25 media were built this way from the December 24 cache in about nine minutes per image.
