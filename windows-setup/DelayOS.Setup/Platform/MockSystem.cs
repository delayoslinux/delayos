// A made-up PC for --demo / --screenshots and the unit tests: Windows 11 on a 1 TB NVMe drive
// (ESP, MSR, C:, WinRE), a second empty 500 GB SATA SSD, a data HDD without free space and a USB stick.
using DelayOS.Setup.Core;

namespace DelayOS.Setup.Platform;

public static class MockSystem
{
    const long MiB = Units.MiB, GiB = Units.GiB;

    public static SystemFacts Facts(bool bitlocker = true, bool fastStartup = true, bool secureBoot = true)
    {
        var sys = new DiskInfo
        {
            Number = 0, FriendlyName = "Samsung SSD 980 PRO 1TB", Size = 1_000_204_886_016, PartitionStyle = "GPT", BusType = "NVMe",
            IsSystem = true, IsBoot = true, Guid = "{9a1c2f4e-0000-4000-8000-00000000d150}", UniqueId = "eui.0025385b71b0a1c2",
        };
        sys.Partitions.Add(new PartInfo { Number = 1, Offset = 1 * MiB, Size = 100 * MiB, GptType = GptTypes.Esp, IsSystem = true, Type = "System" });
        sys.Partitions.Add(new PartInfo { Number = 2, Offset = 101 * MiB, Size = 16 * MiB, GptType = GptTypes.Msr, Type = "Reserved" });
        long cOff = 117 * MiB, cSize = 953_000 * MiB; // fills the disk up to WinRE (953 869 MiB)
        sys.Partitions.Add(new PartInfo { Number = 3, Offset = cOff, Size = cSize, GptType = GptTypes.BasicData, IsBoot = true, DriveLetter = "C", Type = "Basic" });
        sys.Partitions.Add(new PartInfo { Number = 4, Offset = cOff + cSize, Size = 750 * MiB, GptType = GptTypes.WinRecovery, Type = "Recovery" });

        var empty = new DiskInfo
        {
            Number = 1, FriendlyName = "Crucial MX500 500GB", Size = 500_107_862_016, PartitionStyle = "RAW", BusType = "SATA", UniqueId = "naa.500a0751e1b2c3d4",
        };
        var data = new DiskInfo
        {
            Number = 2, FriendlyName = "WDC WD20EZBX 2TB", Size = 2_000_398_934_016, PartitionStyle = "GPT", BusType = "SATA", UniqueId = "naa.50014ee2b1c2d3e4",
        };
        data.Partitions.Add(new PartInfo { Number = 1, Offset = 1 * MiB, Size = 16 * MiB, GptType = GptTypes.Msr, Type = "Reserved" });
        data.Partitions.Add(new PartInfo { Number = 2, Offset = 17 * MiB, Size = 1_907_700 * MiB, GptType = GptTypes.BasicData, DriveLetter = "D", Type = "Basic" });
        var usb = new DiskInfo
        {
            Number = 3, FriendlyName = "SanDisk Ultra USB 3.0", Size = 30_752_636_928, PartitionStyle = "MBR", BusType = "USB", UniqueId = "USBSTOR\\DISK&VEN_SANDISK",
        };
        usb.Partitions.Add(new PartInfo { Number = 1, Offset = 1 * MiB, Size = 29_327 * MiB, DriveLetter = "E", Type = "IFS" });

        return new SystemFacts
        {
            IsAdmin = true, IsUefi = true, SecureBoot = secureBoot, BitLockerOn = bitlocker, FastStartup = fastStartup,
            BitLockerText = bitlocker ? "Conversion Status: Fully Encrypted\nProtection Status: Protection On" : "Protection Status: Protection Off",
            RamBytes = 32 * GiB, EspFree = 68 * MiB, EspSize = 100 * MiB, WindowsVersion = "Windows 11 Pro 25H2 (빌드 26200)",
            C = new WindowsVolume
            {
                DiskNumber = 0, PartitionNumber = 3, Offset = cOff, PartSize = cSize,
                SupportedMin = 212 * GiB, SupportedMax = cSize, FsFree = 540 * GiB, FileSystem = "NTFS",
            },
            Disks = { sys, empty, data, usb },
        };
    }
}
