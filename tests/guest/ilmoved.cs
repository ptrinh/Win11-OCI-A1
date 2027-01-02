// Maps a library that is .NET code alone, for 64-bit processes, twice as an image. Such a file has no relocations, and the
// older compilers did not say that it may be anywhere either: this takes that away from a copy of the library made of this file.
// The compiler makes such a library for x64 and not for ARM64, so the copy is also told to be for the processor of this Windows.
using System;
using System.IO;
using System.Runtime.InteropServices;

class IlMoved {
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateFileW(string name, uint access, uint share, IntPtr security, uint how, uint flags, IntPtr template);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateFileMappingW(IntPtr file, IntPtr security, uint protect, uint high, uint low, string name);
    [DllImport("kernel32", SetLastError = true)]
    static extern IntPtr MapViewOfFile(IntPtr mapping, uint access, uint high, uint low, UIntPtr bytes);

    static void Main() {
        byte[] b = File.ReadAllBytes("ilmoved_lib.dll");
        int optional = BitConverter.ToInt32(b, 0x3C) + 24;
        byte[] native = File.ReadAllBytes(Environment.SystemDirectory + "\\ntdll.dll");
        Array.Copy(native, BitConverter.ToInt32(native, 0x3C) + 4, b, optional - 20, 2);  // IMAGE_FILE_HEADER.Machine
        bool wide = BitConverter.ToUInt16(b, optional) == 0x20B;
        ushort characteristics = BitConverter.ToUInt16(b, optional + 0x46);
        characteristics &= 0xFF9F;  // not IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE, nor HIGH_ENTROPY_VA
        b[optional + 0x46] = (byte)characteristics;
        b[optional + 0x47] = (byte)(characteristics >> 8);
        Console.WriteLine("PE32+: " + wide + ", relocations: " + (BitConverter.ToUInt32(b, optional + 0x70 + 5 * 8) != 0));
        File.WriteAllBytes("ilmoved_fixed.dll", b);

        IntPtr file = CreateFileW("ilmoved_fixed.dll", 0x80000000, 1, IntPtr.Zero, 3, 0, IntPtr.Zero);
        IntPtr mapping = CreateFileMappingW(file, IntPtr.Zero, 0x1000002 /* SEC_IMAGE | PAGE_READONLY */, 0, 0, null);
        if (mapping == IntPtr.Zero) {
            Console.WriteLine("no mapping, error " + Marshal.GetLastWin32Error());
            return;
        }
        IntPtr first = MapViewOfFile(mapping, 4, 0, 0, UIntPtr.Zero);
        Console.WriteLine("first view: " + (first != IntPtr.Zero));
        IntPtr second = MapViewOfFile(mapping, 4, 0, 0, UIntPtr.Zero);
        if (second == IntPtr.Zero) Console.WriteLine("second view: False, error " + Marshal.GetLastWin32Error());
        else Console.WriteLine("second view: True, elsewhere: " + (second != first));
    }
}
