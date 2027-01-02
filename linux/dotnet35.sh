#!/bin/sh
# Adds .NET Framework 3.5 (with 2.0 and 3.0, which it is made of) to a Windows that setup.sh installed, so that programs made
# for them start. docs/linux.md describes it.
#
# On a computer, Windows Features turns this on: the servicing service gets the files from Windows Update and lays them down.
# There is no servicing here (the Windows of setup.sh has no component store), and the image it is made from has only a part
# of the files. So they come from Microsoft's own package for the computers that had no such feature yet, "Microsoft .NET
# Framework 3.5 Service Pack 1 (Full Package)", the same way Windows itself comes: downloaded from Microsoft to this computer,
# checked, and never a part of PocketNT. The package refuses to install on a Windows that has the feature. Windows Installer
# unpacks what is in it all the same, as an administrative installation (msiexec /a with the package's patches), and the
# files go to where the package says they belong:
#
#   Windows\Microsoft.NET\Framework\v2.0.50727, v3.0, v3.5     the runtime, its libraries and compilers, for x86 programs
#   Windows\Microsoft.NET\Framework64\...                      the same for x64 programs, on a computer with an x64 processor
#   Windows\assembly                                           the libraries again, where programs look for them (the GAC)
#   Windows\WinSxS                                             the C runtime of Visual C++ 2005 the runtime is made with
#   HKLM\SOFTWARE\Microsoft\NET Framework Setup\NDP            by which installers see what is there
#
# There is no .NET Framework 2.0 to 3.5 for ARM64: on such a computer these are the files for x86 programs only, as on Windows.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
usual=$here/rootfs
url=https://download.microsoft.com/download/2/0/E/20E90413-712F-438C-988E-FDAA79A8AC3D/dotnetfx35.exe
size=242743296
want=0582515bde321e072f8673e829e175ed2e7a53e803127c50253af76528e66bc1

usage() {
    cat <<EOF
usage: ./dotnet35.sh [options]
  --accept-license   you accept Microsoft's license terms for .NET Framework 3.5 Service Pack 1; asked for if not given
  --file FILE        use this file, Microsoft's dotnetfx35.exe (the full package, 231 MB), and download nothing
  --root DIR         where Windows is (default: $usual)
EOF
    exit "$1"
}
fail() {
    echo "dotnet35: $*" >&2
    exit 1
}

accepted=0 file= root=$usual
while [ $# -gt 0 ]; do
    case $1 in
        --accept-license) accepted=1 ;;
        --file | --root)
            [ $# -gt 1 ] || usage 2
            case $1 in
                --file) file=$2 ;;
                --root) root=$2 ;;
            esac
            shift ;;
        -h | --help) usage 0 ;;
        *) usage 2 >&2 ;;
    esac
    shift
done

[ "$(uname -s)" = Linux ] || fail "this is for Linux: on a Mac, Windows is a disk that this cannot write to yet."
case $(uname -m) in
    aarch64 | arm64) cpu=arm64 ;;
    x86_64) cpu=x64 ;;
    *) fail "this computer is $(uname -m). PocketNT needs an ARM64 or an x64 one." ;;
esac
[ -d "$root/Windows/SysWOW64" ] || fail "there is no Windows in $root. ./setup.sh installs it."
[ -x "$here/pocketnt" ] || fail "pocketnt is not beside this script: unpack the whole archive."
root=$(cd "$root" && pwd)
[ ! -f "$root/Windows/Microsoft.NET/Framework/v2.0.50727/mscorwks.dll" ] || [ ! -f "$root/Windows/assembly/GAC_MSIL/System.Core/3.5.0.0__b77a5c561934e089/System.Core.dll" ] ||
    fail "the Windows in $root has .NET Framework 3.5 already."
command -v sha256sum >/dev/null || fail "sha256sum is not installed."

if [ $accepted = 0 ]; then
    [ -t 0 ] || fail ".NET Framework 3.5 is Microsoft's. If you accept Microsoft's license terms for it, add --accept-license."
    echo "PocketNT contains no .NET Framework. This gets .NET Framework 3.5 Service Pack 1 from Microsoft, whose license terms"
    echo "for it apply. They are in the package: $url"
    printf "I accept Microsoft's license terms for .NET Framework 3.5 Service Pack 1 (yes/no): "
    read -r answer
    [ "$answer" = yes ] || fail "nothing was installed."
fi

# Where it is unpacked: inside Windows, which does that itself. 1 GB meanwhile, 180 MB (x64: 300 MB) stay.
work=$root/Windows/Temp/pntnetfx
free=$(df -Pk "$root" | awk 'NR == 2 { print int($4 / 1024) }')
[ "$free" -ge 1500 ] || fail "only $free MB are free; 1500 are needed while it is installed."
rm -rf "$work"
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT
trap 'exit 130' INT TERM
if [ -n "$file" ]; then
    [ -f "$file" ] || fail "$file is not there."
    cp "$file" "$work/dotnetfx35.exe"
else
    command -v curl >/dev/null || fail "curl is not installed."
    echo "Downloading .NET Framework 3.5 Service Pack 1 from Microsoft: $((size / 1000000)) MB"
    if [ -t 2 ]; then show=--progress-bar; else show=-sS; fi
    curl -fL $show --retry 5 --retry-delay 2 -o "$work/dotnetfx35.exe" "$url" || fail "the download failed."
fi
echo "Checking it"
[ "$(sha256sum <"$work/dotnetfx35.exe" | cut -d' ' -f1)" = "$want" ] ||
    fail "the file is damaged, or not Microsoft's dotnetfx35.exe of $size bytes."

# What Windows does with it. %1 is x86 or x64: the package for x64 has the files for x86 programs too.
cat >"$work/lay.cmd" <<'EOF'
@echo off
setlocal
set W=%~dp0
set X=%W%x\wcu\dotNetFramework
set A=%1
set KEEP=/XC /XN /XO /NFL /NDL /NJH /NJS /NP
rem The packages: the outer one and that of 3.5 unpack themselves, and Windows Installer unpacks the rest with their patches.
"%W%dotnetfx35.exe" /q /x:%W%x || exit /b 11
set D=%X%\dotNetFX20
if %A%==x86 set P=%D%\ASPNET.msp;%D%\clr.msp;%D%\crt.msp;%D%\dw.msp;%D%\NetFX_CA.msp;%D%\NetFX_Core.msp;%D%\NetFX_Other.msp;%D%\prexp.msp;%D%\winforms.msp
if %A%==x64 set P=%D%\ASPNET.msp;%D%\ASPNET_64.msp;%D%\clr.msp;%D%\clr_64.msp;%D%\crt.msp;%D%\crt_64.msp;%D%\dw.msp;%D%\dw_64.msp;%D%\NetFX_CA.msp;%D%\NetFX_Core.msp;%D%\NetFX_Core_64.msp;%D%\NetFX_Other.msp;%D%\NetFX_Other_64.msp;%D%\prexp.msp;%D%\winforms.msp;%D%\winforms_64.msp
msiexec /a %D%\Netfx20a_%A%.msi /qn TARGETDIR=%W%a20 PATCH=%P% /l* %W%a20.log || exit /b 12
set D=%X%\dotNetFX30
if %A%==x86 set P=%D%\WCF.msp;%D%\WCS.msp;%D%\WF.msp;%D%\WPF1.msp;%D%\WPF2.msp;%D%\WPF_Other.msp;%D%\XPS.msp
if %A%==x64 set P=%D%\WCF.msp;%D%\WCF_64.msp;%D%\WCS.msp;%D%\WCS_64.msp;%D%\WF.msp;%D%\WF_32.msp;%D%\WF_64.msp;%D%\WPF1.msp;%D%\WPF1_64.msp;%D%\WPF2.msp;%D%\WPF2_32.msp;%D%\WPF2_64.msp;%D%\WPF_Other.msp;%D%\WPF_Other_32.msp;%D%\WPF_Other_64.msp;%D%\XPS.msp
msiexec /a %D%\Netfx30a_%A%.msi /qn TARGETDIR=%W%a30 PATCH=%P% /l* %W%a30.log || exit /b 13
"%X%\dotNetFX35\%A%\netfx35_%A%.exe" /q /x:%W%x35 || exit /b 14
msiexec /a %W%x35\vs_setup.msi /qn TARGETDIR=%W%a35 /l* %W%a35.log || exit /b 15
if not exist %W%a20\Win\Microsoft.NET\Framework\URTInstallPath\mscorwks.dll exit /b 16
if not exist %W%a35\Win\Microsoft.NET\Framework\v3.5\csc.exe exit /b 17

rem Where they belong. Nothing that Windows has already is replaced: it is newer. The libraries for the GAC are not laid down
rem here, they go there below.
set N=%SystemRoot%\Microsoft.NET
for %%f in (Framework Framework64) do if exist %W%a20\Win\Microsoft.NET\%%f\URTInstallPath (
    robocopy %W%a20\Win\Microsoft.NET\%%f\URTInstallPath %N%\%%f\v2.0.50727 /E %KEEP% >nul
    if errorlevel 8 exit /b 21
    robocopy %W%a30\Win\Microsoft.NET\%%f %N%\%%f /E /XD *_GAC %KEEP% >nul
    if errorlevel 8 exit /b 22
    robocopy %W%a35\Win\Microsoft.NET\%%f %N%\%%f /E /XD *_GAC %KEEP% >nul
    if errorlevel 8 exit /b 23
)
rem What Windows Presentation Foundation 3.0 has in the system directory.
set WPF=PresentationNative_v0300.dll PresentationCFFRasterizerNative_v0300.dll PresentationHost.exe PresentationHostProxy.dll
if %A%==x86 robocopy %W%a30\Win\System %SystemRoot%\SysWOW64 %WPF% %KEEP% >nul
if %A%==x64 robocopy %W%a30\Win\System64 %SystemRoot%\System32 %WPF% %KEEP% >nul
if %A%==x64 robocopy %W%a30\Win\System %SystemRoot%\SysWOW64 %WPF% %KEEP% >nul
set PF=%ProgramFiles(x86)%
robocopy "%W%a30\Program Files" "%PF%" /E %KEEP% >nul
robocopy "%W%a35\Program Files" "%PF%" /E %KEEP% >nul
if %A%==x64 robocopy "%W%a30\Program Files(64)" "%ProgramFiles%" /E %KEEP% >nul
if %A%==x64 robocopy "%W%a35\Program Files(64)" "%ProgramFiles%" /E %KEEP% >nul

rem The C runtimes they are linked with (Visual C++ 2005 for 2.0, 2008 for the compilers of 3.5), as shared assemblies in the
rem form PocketNT keeps them (driver/sxs/cache.cpp). The directories are the short names this very package gives them.
set S=%SystemRoot%\WinSxS
call :crt x86 VC80 8.0.50727.3053 %W%a20\WINDOWS\winsxs 92rg91xw.1p4 || exit /b 24
call :crt x86 VC90 9.0.21022.8 %W%a35\Windows\winsxs ulCRTx86 || exit /b 25
if %A%==x64 call :crt amd64 VC80 8.0.50727.3053 %W%a20\WINDOWS\winsxs tlv6b2rp.6fi || exit /b 26
if %A%==x64 call :crt amd64 VC90 9.0.21022.8 %W%a35\Windows\winsxs ulCRTx64 || exit /b 27

rem The GAC, by the .NET Framework that is there: it puts libraries made for 2.0 to 3.5 into Windows\assembly.
set PS=WindowsPowerShell\v1.0\powershell.exe -NoProfile -ExecutionPolicy Bypass -File %W%gac.ps1
%SystemRoot%\SysWOW64\%PS% %W%a20\Win\Microsoft.NET\Framework\URTInstallPath %W%a30\Win\Microsoft.NET\Framework\v3.0\NetFX3.0InstallPath_GAC %W%a35\Win\Microsoft.NET\Framework\v3.5\NetFX3.5InstallPath_GAC || exit /b 31
if %A%==x64 %SystemRoot%\System32\%PS% %W%a20\Win\Microsoft.NET\Framework64\URTInstallPath %W%a30\Win\Microsoft.NET\Framework64\v3.0\NetFX3.0InstallPath_GAC %W%a35\Win\Microsoft.NET\Framework64\v3.5\NetFX3.5InstallPath_GAC || exit /b 32

rem What says that they are installed, and to the runtime's loader which 2.0 there is.
call :registry 32 Framework || exit /b 41
if %A%==x64 call :registry 64 Framework64 || exit /b 42
exit /b 0

:crt
rem processor, name, version, the package's store, and the directory in it that has the files
set C=%1_microsoft.%2.crt_1fc8b3b9a1e18e3b_%3_none
set V=%2
set V=%V:~2%
if not exist %4\%5\msvcr%V%.dll exit /b 1
if not exist %S%\Manifests mkdir %S%\Manifests
if not exist %S%\%C% mkdir %S%\%C%
for %%m in (%4\Manifests\%1_Microsoft.%2.CRT_*_%3_*.manifest) do copy /y %%m %S%\Manifests\%C%.manifest >nul
copy /y %4\%5\msvc?%V%.dll %S%\%C%\ >nul
if not exist %S%\Manifests\%C%.manifest exit /b 1
exit /b 0

:registry
set K=HKLM\SOFTWARE\Microsoft\NET Framework Setup\NDP
set R=/f /reg:%1
for %%k in ("%K%\v2.0.50727" "%K%\v2.0.50727\1033") do (
    reg add %%k /v Install /t REG_DWORD /d 1 %R% >nul || exit /b 1
    reg add %%k /v SP /t REG_DWORD /d 2 %R% >nul
    reg add %%k /v Version /d 2.0.50727.3053 %R% >nul
)
reg add "%K%\v2.0.50727" /v Increment /d 3053 %R% >nul
for %%k in ("%K%\v3.0" "%K%\v3.0\1033") do (
    reg add %%k /v Install /t REG_DWORD /d 1 %R% >nul
    reg add %%k /v SP /t REG_DWORD /d 2 %R% >nul
    reg add %%k /v Version /d 3.0.30729.01 %R% >nul
)
reg add "%K%\v3.0\Setup" /v InstallSuccess /t REG_DWORD /d 1 %R% >nul
reg add "%K%\v3.0\Setup" /v Version /d 3.0.30729.01 %R% >nul
for %%k in ("%K%\v3.5" "%K%\v3.5\1033") do (
    reg add %%k /v Install /t REG_DWORD /d 1 %R% >nul
    reg add %%k /v SP /t REG_DWORD /d 1 %R% >nul
    reg add %%k /v Version /d 3.5.30729.01 %R% >nul
)
reg add "%K%\v3.5" /v InstallPath /d %SystemRoot%\Microsoft.NET\%2\v3.5\ %R% >nul
rem Where the compilers of 3.5 look for the libraries of 3.0 and 3.5 to refer to: the values they were seen to read.
set F=HKLM\SOFTWARE\Microsoft\.NETFramework\AssemblyFolders
if %1==32 (set "RA=%ProgramFiles(x86)%\Reference Assemblies\Microsoft\Framework") else set "RA=%ProgramFiles%\Reference Assemblies\Microsoft\Framework"
reg add "%K%\v3.0\Setup\Windows Communication Foundation" /v ReferenceInstallPath /d "%RA%\v3.0\\" %R% >nul
reg add "%K%\v3.0\Setup\Windows Presentation Foundation" /v WPFReferenceAssembliesPathx86 /d "%RA%\v3.0\\" %R% >nul
if %1==64 reg add "%K%\v3.0\Setup\Windows Presentation Foundation" /v WPFReferenceAssembliesPathx64 /d "%RA%\v3.0\\" %R% >nul
reg add "%K%\v3.0\Setup\Windows Workflow Foundation" /v InstallDir /d "%RA%\v3.0\\" %R% >nul
reg add "%F%\v3.5" /v "All Assemblies In" /d "%RA%\v3.5\\" %R% >nul
reg add "%F%\v3.5" /v "<IncludeDotNet2Assemblies>" /t REG_DWORD /d 1 %R% >nul
reg add "HKLM\SOFTWARE\Microsoft\.NETFramework\policy\v2.0" /v 50727 /d 50727-50727 %R% >nul || exit /b 1
exit /b 0
EOF
cat >"$work/gac.ps1" <<'EOF'
# Every library with a strong name in the directories given goes into the GAC, by the documented class for that.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.EnterpriseServices
$publish = New-Object System.EnterpriseServices.Internal.Publish
$count = 0
foreach ($directory in $args) {
    foreach ($file in Get-ChildItem -LiteralPath $directory | Where-Object { !$_.PSIsContainer -and $_.Extension -eq '.dll' }) {
        try { $name = [Reflection.AssemblyName]::GetAssemblyName($file.FullName) } catch { continue }
        $token = $name.GetPublicKeyToken()
        if ($token -eq $null -or $token.Length -eq 0) { continue }
        $publish.GacInstall($file.FullName)
        $count++
    }
}
Write-Output "gac $count"
if ($count -lt 100) { exit 1 }
EOF
sed -i 's/$/\r/' "$work/lay.cmd" "$work/gac.ps1"

echo "Installing .NET Framework 3.5"
log=$root.dotnet35.log
status=0
"$here/pocketnt" --root "$root" cmd.exe /c 'C:\Windows\Temp\pntnetfx\lay.cmd' "$([ $cpu = x64 ] && echo x64 || echo x86)" </dev/null >"$log" 2>&1 || status=$?
gac=$root/Windows/assembly
if [ $status != 0 ] || [ ! -f "$root/Windows/Microsoft.NET/Framework/v2.0.50727/mscorwks.dll" ] ||
    [ ! -f "$gac/GAC_MSIL/System.Core/3.5.0.0__b77a5c561934e089/System.Core.dll" ] || [ ! -f "$gac/GAC_MSIL/System/2.0.0.0__b77a5c561934e089/System.dll" ]; then
    for l in a20 a30 a35; do [ ! -f "$work/$l.log" ] || { echo "== $l.log" && cat "$work/$l.log"; } >>"$log" 2>/dev/null; done
    fail ".NET Framework 3.5 was not installed (step $status). More is in $log."
fi
rm -f "$log"
echo "The Windows in $root has .NET Framework 3.5 (with 2.0 and 3.0)."
