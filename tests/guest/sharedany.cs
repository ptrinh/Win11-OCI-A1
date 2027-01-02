// Says which of two shared assemblies' DLLs a program gets: the one for x86 or the one for the processor it runs on.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

class SharedAny {
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr LoadLibraryW(string name);
    [DllImport("kernel32", CharSet = CharSet.Unicode)]
    static extern uint GetModuleFileNameW(IntPtr module, StringBuilder name, uint size);

    static void Main() {
        IntPtr module = LoadLibraryW("pntany.dll");
        if (module == IntPtr.Zero) {
            Console.WriteLine(IntPtr.Size * 8 + " bits: not loaded, error " + Marshal.GetLastWin32Error());
            return;
        }
        StringBuilder name = new StringBuilder(520);
        GetModuleFileNameW(module, name, 520);
        string assembly = Path.GetFileName(Path.GetDirectoryName(name.ToString()));
        Console.WriteLine(IntPtr.Size * 8 + " bits: the one for " + (assembly.StartsWith("x86_") ? "x86" : "this processor"));
    }
}
