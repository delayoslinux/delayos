# Run a Windows application in a DelayOS window

The 7.4 source tree includes a launcher for one Photoshop session in a dedicated Windows VM. Windows and Photoshop are separate installations. The [2026.12.17 beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.17-beta) predates this feature.

## Set up the guest

Use a machine with KVM enabled, access to `/dev/kvm`, a libvirt user session (`qemu:///session`), a systemd user manager and KWin with XWayland. Prepare a Windows system that is licensed and configured to publish Photoshop through RemoteApp. The launcher does not install Windows, configure a server or change the domain XML.

1. Publish the app under a RemoteApp alias and grant access to the Windows account. Enable NLA. Confirm the RDP server certificate's SHA-256 fingerprint through a trusted management channel.
2. Forward a loopback-only port, for example `127.0.0.1:33891`, to port 3389 on the guest. The [device example](../ko/winapp-vm.md#libvirt-장치-설정-예시) shows a passt interface and an optional VirtIO balloon. Configure the corresponding guest drivers first.
3. Disable domain autostart and automatic console viewers, shut down the guest and find its UUID with `virsh -c qemu:///session list --all --uuid`. Keep enough protected storage for a saved copy of the guest's RAM. This file may contain private documents.
4. Run `delay-winapp --setup` and enter the UUID, port, alias, account and certificate fingerprint. Run `delay-winapp --check` to check the local prerequisites. This leaves the VM off. Authentication and window behavior require a real connection.

## Open and close the app

Select **Photoshop (Windows)** and enter the password. Canceling before launch leaves the VM off. FreeRDP presents the application windows to the Linux desktop with a dedicated window class for the taskbar and Alt+Tab. Clipboard and drive sharing are disabled by default.

Minimized windows count as open. After the last window closes, the launcher restores the memory target and requests a managed save. The saved session resumes on the next launch. No launcher polls the VM while it is off. On supported guests the launcher can return unused RAM in 512 MiB steps, retaining at least 75% of the original allocation and at least 9 GiB. Smaller guests keep their allocation.

If the launcher exits unexpectedly, its temporary systemd service attempts the same cleanup. If saving fails, it requests a graceful shutdown and waits up to 45 seconds. A final pause can still consume host memory. Check `virsh -c qemu:///session list --all` and save guest documents before intervening. Keep backups.

## Test status

Disposable Linux KVM guests passed nine interruption tests. Real Windows RemoteApp, Photoshop dialogs, pen input, color management, GPU acceleration and multiple displays still need end-to-end testing.
