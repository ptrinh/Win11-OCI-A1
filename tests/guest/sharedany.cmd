@echo off
rem A .NET program for any processor is a 32-bit file that runs as a 64-bit process: it gets the shared assemblies of the
rem processor, and a 32-bit one those for x86 (sharedany.cs). The assembly is in the store as an installer leaves it.
cd /d c:\t
if /i %PROCESSOR_ARCHITECTURE%==AMD64 (set P=amd64) else set P=arm64
set S=C:\Windows\WinSxS
set N=pocketnt.any_0123456789abcdef_1.0.0.0_none
if not exist %S%\Manifests mkdir %S%\Manifests
for %%p in (x86 %P%) do (
    mkdir %S%\%%p_%N% 2>nul
    > %S%\Manifests\%%p_%N%.manifest echo ^<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"^>^<assemblyIdentity type="win32" name="PocketNT.Any" version="1.0.0.0" processorArchitecture="%%p" publicKeyToken="0123456789abcdef"/^>^<file name="pntany.dll"/^>^</assembly^>
)
copy /y C:\Windows\SysWOW64\version.dll %S%\x86_%N%\pntany.dll >nul
copy /y C:\Windows\System32\version.dll %S%\%P%_%N%\pntany.dll >nul
for %%p in (anycpu x86) do c:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /platform:%%p /out:sharedany_%%p.exe sharedany.cs
sharedany_anycpu.exe
sharedany_x86.exe
for %%p in (x86 %P%) do (
    del %S%\Manifests\%%p_%N%.manifest
    rmdir /s /q %S%\%%p_%N% >nul 2>&1
)
