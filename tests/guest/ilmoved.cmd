@echo off
rem .NET code alone has nothing to relocate: a second view of such a library is elsewhere (ilmoved.cs). The runtime of
rem .NET 2.0 for x64 maps its mscorlib.dll twice so.
cd /d c:\t
set C=c:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo
%C% /platform:x64 /target:library /out:ilmoved_lib.dll ilmoved.cs
%C% /out:ilmoved.exe ilmoved.cs
ilmoved.exe
