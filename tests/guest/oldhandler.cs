// POCKETNT_DOS and POCKETNT_WIN16 name a program that is started in place of one for MS-DOS or for 16-bit Windows, with that one's
// path and arguments. Here it is cmd.exe, which says what it was given.
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

static class OldHandler {
    [DllImport("kernel32.dll")]
    static extern uint SetErrorMode(uint mode);

    static void Start(string name, byte[] content) {
        File.WriteAllBytes(name, content);
        try {
            using (var p = Process.Start(new ProcessStartInfo(Path.GetFullPath(name), "one \"two three\"") { UseShellExecute = false })) {
                p.WaitForExit();
                Console.WriteLine("{0}: exit code {1}", name, p.ExitCode);
            }
        } catch (Win32Exception e) {
            Console.WriteLine("{0}: error {1}", name, e.NativeErrorCode);
        }
        File.Delete(name);
    }

    static void Main() {
        SetErrorMode(1);  // SEM_FAILCRITICALERRORS: on x64, Windows says in a window that it runs no 16-bit programs
        var dos = new byte[0x40];
        dos[0] = (byte)'M'; dos[1] = (byte)'Z';
        var windows = new byte[0x200];
        dos.CopyTo(windows, 0);
        windows[0x3C] = 0x80;                                            // e_lfanew
        windows[0x80] = (byte)'N'; windows[0x81] = (byte)'E';
        windows[0x80 + 0x36] = 2;                                        // ne_exetyp: Windows
        Start("old dos.exe", dos);
        Start("oldwin.exe", windows);
        Start("old.com", new byte[] { 0xC3 });                           // ret
        Start("text.exe", new byte[] { (byte)'h', (byte)'i' });          // no program of any kind
    }
}
