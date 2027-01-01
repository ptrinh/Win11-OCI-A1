// Files that are programs for MS-DOS, 16-bit Windows or OS/2 and not for Windows NT: what the section and CreateProcess say to each.
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

static class OldImages {
    [DllImport("ntdll.dll")]
    static extern uint NtCreateSection(out IntPtr section, uint access, IntPtr attributes, IntPtr size, uint protect, uint kind, SafeFileHandle file);
    [DllImport("ntdll.dll")]
    static extern uint NtClose(IntPtr handle);
    [DllImport("kernel32.dll")]
    static extern uint SetErrorMode(uint mode);

    static byte[] Mz(int relocations, int next, int size) {
        var b = new byte[size];
        b[0] = (byte)'M'; b[1] = (byte)'Z';
        b[2] = (byte)(size % 512); b[4] = (byte)((size + 511) / 512);  // e_cblp, e_cp
        b[8] = 4;                                                       // e_cparhdr: a header of 64 bytes
        b[0x18] = (byte)relocations;                                    // e_lfarlc
        BitConverter.GetBytes(next).CopyTo(b, 0x3C);                    // e_lfanew
        // push cs; pop ds; mov ah, 9; mov dx, 0x0E; int 0x21; mov ax, 0x4C00; int 0x21; "old$"
        new byte[] { 0x0E, 0x1F, 0xB4, 0x09, 0xBA, 0x0E, 0x00, 0xCD, 0x21, 0xB8, 0x00, 0x4C, 0xCD, 0x21, 0x6F, 0x6C, 0x64, 0x24 }.CopyTo(b, 0x40);
        return b;
    }

    static byte[] New(string signature, int system) {
        var b = Mz(0x40, 0x80, 0x200);
        b[0x80] = (byte)signature[0]; b[0x81] = (byte)signature[1];
        if (signature == "NE") b[0x80 + 0x36] = (byte)system;          // ne_exetyp: 1 OS/2, 2 Windows
        return b;
    }

    static void Try(string name, byte[] content) {
        File.WriteAllBytes(name, content);
        uint status;
        using (var f = new FileStream(name, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete)) {
            IntPtr section;
            status = NtCreateSection(out section, 0xF001F, IntPtr.Zero, IntPtr.Zero, 2 /*PAGE_READONLY*/, 0x1000000 /*SEC_IMAGE*/, f.SafeFileHandle);
            if (status == 0) NtClose(section);
        }
        int error = 0;
        try {
            using (var p = Process.Start(new ProcessStartInfo(Path.GetFullPath(name)) { UseShellExecute = false })) p.Kill();
        } catch (Win32Exception e) {
            error = e.NativeErrorCode;
        }
        Console.WriteLine("{0,-12} section {1:X8}  CreateProcess {2}", name, status, error);
        File.Delete(name);
    }

    static void Main() {
        SetErrorMode(1);  // SEM_FAILCRITICALERRORS: on x64, Windows says in a window that it runs no 16-bit programs
        Try("dos.exe", Mz(0x1C, 0, 0x60));
        Try("dosnew.exe", Mz(0x40, 0, 0x60));
        Try("dosfar.exe", Mz(0x40, 0x4000, 0x60));
        Try("win16.exe", New("NE", 2));
        Try("ne0.exe", New("NE", 0));
        Try("os2.exe", New("NE", 1));
        Try("le.exe", New("LE", 0));
        Try("lx.exe", New("LX", 0));
        Try("other.exe", New("ZZ", 0));
        Try("short.exe", new byte[] { (byte)'M', (byte)'Z', 0x90, 0 });
        Try("text.exe", new byte[] { (byte)'h', (byte)'i', 13, 10 });
        Try("empty.exe", new byte[0]);
        // mov ah, 9; mov dx, 0x10C; int 0x21; mov ax, 0x4C00; int 0x21; "old$"
        Try("dos.com", new byte[] { 0xB4, 0x09, 0xBA, 0x0C, 0x01, 0xCD, 0x21, 0xB8, 0x00, 0x4C, 0xCD, 0x21, 0x6F, 0x6C, 0x64, 0x24 });
    }
}
