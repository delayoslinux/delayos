using System;
using System.Runtime.InteropServices;
using System.Security.Principal;
using Microsoft.Win32;

namespace DelayOS.Setup.Platform;

public static class Native
{
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool GetFirmwareType(out int type);

    [StructLayout(LayoutKind.Sequential)]
    struct MemStatus
    {
        public uint Length; public uint Load; public ulong TotalPhys; public ulong AvailPhys; public ulong TotalPage;
        public ulong AvailPage; public ulong TotalVirtual; public ulong AvailVirtual; public ulong AvailExtVirtual;
    }
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool GlobalMemoryStatusEx(ref MemStatus m);

    public static bool IsAdmin()
    {
        using var id = WindowsIdentity.GetCurrent();
        return new WindowsPrincipal(id).IsInRole(WindowsBuiltInRole.Administrator);
    }

    /// <summary>1 = BIOS, 2 = UEFI.</summary>
    public static bool IsUefi() => GetFirmwareType(out int t) && t == 2;

    public static long RamBytes()
    {
        var m = new MemStatus { Length = (uint)Marshal.SizeOf<MemStatus>() };
        return GlobalMemoryStatusEx(ref m) ? (long)m.TotalPhys : 0;
    }

    public static bool SecureBootOn() =>
        Registry.GetValue(@"HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\SecureBoot\State", "UEFISecureBootEnabled", 0) is int v && v == 1;

    const string PowerKey = @"HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\Session Manager\Power";

    /// <summary>Fast Startup (hybrid shutdown) is on when HiberbootEnabled = 1 and hibernation is available.</summary>
    public static bool FastStartupOn()
    {
        bool hiberboot = Registry.GetValue(PowerKey, "HiberbootEnabled", 0) is int v && v == 1;
        bool hibernate = Registry.GetValue(@"HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\Power", "HibernateEnabled", 1) is not int h || h != 0;
        return hiberboot && hibernate;
    }

    public static int? HiberbootValue() => Registry.GetValue(PowerKey, "HiberbootEnabled", null) as int?;
    public static void SetHiberboot(int? value)
    {
        using var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Session Manager\Power", writable: true)
                      ?? throw new ToolException("전원 설정 레지스트리 키를 열지 못했습니다.");
        if (value == null) k.DeleteValue("HiberbootEnabled", false);
        else k.SetValue("HiberbootEnabled", value.Value, RegistryValueKind.DWord);
        Log.Write($"빠른 시작(HiberbootEnabled) = {(value?.ToString() ?? "(삭제)")}");
    }

    public static string WindowsVersion()
    {
        var k = @"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion";
        return $"{Registry.GetValue(k, "ProductName", "Windows")} {Registry.GetValue(k, "DisplayVersion", "")} (빌드 {Registry.GetValue(k, "CurrentBuild", "?")})";
    }
}
