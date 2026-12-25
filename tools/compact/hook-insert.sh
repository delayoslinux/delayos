    # The checksum above covers the physical SquashFS. Its single file holds
    # independent XZ blocks for the live image, recovery and offline repository.
    if [ -e /run/archiso/bootmnt/delayos/compact-v1 ]; then
        local view=/run/archiso/media-view
        local boot=/run/archiso/bootmnt
        local iso_dir="$boot/$archisobasedir"
        local actual=/run/archiso/media-source
        local reader cycles
        mkdir -p "$view" "$actual"
        _mnt_fs "$fs_img" "$actual"
        if [ "$copytoram" = y ]; then
            mkdir -p /run/archiso/local-boot
            cp -a "$iso_dir/boot" /run/archiso/local-boot/ || return 1
            cp -a "$iso_dir/version" "$iso_dir/pkglist.x86_64.txt" /run/archiso/local-boot/ || return 1
            [ ! -f "$boot/delayos-autoinstall.conf" ] || cp "$boot/delayos-autoinstall.conf" /run/archiso/
            umount -d "$boot" || return 1
            mkdir -p "$iso_dir/$arch" "$boot/delayos"
            mv /run/archiso/local-boot/* "$iso_dir/" || return 1
            [ ! -f /run/archiso/delayos-autoinstall.conf ] || mv /run/archiso/delayos-autoinstall.conf "$boot/"
            copytoram=n
        fi
        msg "DelayOS: opening offline packages and recovery"
        /usr/bin/delay-media "$actual/delayos.media" "$iso_dir/boot/$arch/vmlinuz-linux-delayos" \
          "$iso_dir/boot/$arch/initramfs-linux-delayos.img" "$view" </dev/null >/run/archiso/media.log 2>&1 &
        reader=$!
        cycles=0
        until [ -s "$view/$archisobasedir/$arch/airootfs.sfs" ]; do
            if ! kill -0 "$reader" 2>/dev/null || [ "$cycles" -gt 300 ]; then
                cat /run/archiso/media.log >&2
                echo "DelayOS: cannot open the compressed media. Verify the ISO checksum." >&2
                return 1
            fi
            cycles=$((cycles + 1))
            sleep 0.1
        done
        mount --bind "$view/$archisobasedir/$arch" "$iso_dir/$arch" || return 1
        mount --bind "$view/delayos" "$boot/delayos" || return 1
        msg "DelayOS: offline media available"
    fi
