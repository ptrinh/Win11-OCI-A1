#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Starts Windows programs on PocketNT in a container without a GPU and without a screen, and
# serves the desktop to a browser (noVNC, port 8080) and to VNC viewers (port 5900).
#
# Settings are environment variables, A1_* for what this fork adds and POCKETNT_* for what
# PocketNT reads itself. A1_PROFILE=a1 (the default) chooses values that were measured on an
# Oracle Cloud Ampere A1 (docs/oci-a1.md); A1_PROFILE=upstream leaves PocketNT as it comes,
# in upstream's own window. A value that is set always wins over the profile's.
set -u

HERE=/opt/pocketnt
DATA=${A1_DATA:-/data}
ROOT=${POCKETNT_ROOT:-$DATA/rootfs}
export POCKETNT_ROOT=$ROOT
export XDG_STATE_HOME=$DATA/state      # kernel.log
say() { echo "[a1] $*"; }

# ---- the profile ----
profile=${A1_PROFILE:-a1}

# A1_KSM=1: every process of this container (PocketNT's kernel, each Windows process, the VNC host) lets the host's
# kernel merge its identical anonymous pages with any other process's, in this container or another one
# (prctl PR_SET_MEMORY_MERGE, Linux 6.4 or later; it is inherited by fork and kept by exec, so it is set once, here).
# It only allows it: pages are merged while the host runs KSM (scripts/a1-host-memory.sh on ksm) and not otherwise,
# and on an older kernel the call fails and nothing changes. The a1 profile's default is 1. docs/oci-a1.md has what
# it saved between containers and what ksmd cost.
[ "$profile" = upstream ] || : "${A1_KSM:=1}"
if [ "${A1_KSM:-0}" = 1 ] && [ -z "${A1_KSM_DONE:-}" ]; then
    export A1_KSM_DONE=1
    exec python3 -c '
import ctypes, os, sys
try:
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(67, 1, 0, 0, 0) != 0:  # PR_SET_MEMORY_MERGE
        raise OSError(os.strerror(ctypes.get_errno()))
except Exception as e:  # an older kernel, or no prctl: start as without it
    print("[a1] A1_KSM=1: this kernel does not take PR_SET_MEMORY_MERGE (%s); pages will not be merged" % e, file=sys.stderr, flush=True)
os.execv(sys.argv[1], sys.argv[1:])
' "$0" "$@"
fi
default() { # NAME VALUE-for-a1 VALUE-for-upstream
    local name=$1 value
    if [ "$profile" = upstream ]; then value=$3; else value=$2; fi
    [ -n "${!name+x}" ] || export "$name=$value"
}
default A1_VIEWER direct x11              # direct: docker/vnc_host.py is the screen; x11: upstream's pocketnt-desktop in Xvnc
default A1_RESOLUTION 1280x800 1280x800   # the screen of Windows; a viewer may change it (A1_RESIZE)
default A1_SCALE auto 100                 # direct: text and icons in per cent (100 to 300), or auto: 100, and half the size a HiDPI viewer asks for
default A1_VIEWER_RESIZE 1 1              # direct: 0 keeps A1_RESOLUTION whatever a viewer asks for
default A1_MAX_PIXELS 2304000 2304000     # direct: the most pixels a viewer's request may make the screen (1920x1200)
default A1_FPS 30 60                      # frames a second that Windows composes and viewers are sent
default A1_RENDERER warp lavapipe         # Direct3D: warp (Microsoft's, in Windows) or lavapipe (Mesa's Vulkan on the processor)
default A1_RENDER_THREADS 2 0             # lavapipe's threads (0: one for each processor it sees)
default A1_IDLE_HIDE 1 0                  # direct: Windows composes nothing while no viewer is connected
default A1_WALLPAPER none keep            # none: black in place of the picture
default A1_SERVICES_OFF "" ""             # services that never start: names with spaces or commas between
default A1_VNC_ZLIB 1 1                   # direct: the level of compression, 1 (by zlib-ng) to 9, or rle
default A1_VNC_COMPRESSION 2 2            # x11: noVNC's compression level, 0 to 9
default A1_VNC_QUALITY 6 6                # x11: noVNC's JPEG quality, 0 to 9
default A1_RESIZE scale scale             # noVNC: scale (the picture is scaled) or remote (Windows takes the size of the browser's window)
default A1_EDGE 1 1                       # Microsoft Edge is installed with Windows: 750 MB
default A1_LANGUAGE en en
default A1_UPDATES 0 0                    # x11: 1 has pocketnt-desktop ask GitHub once a day for a new PocketNT
default A1_LEGACY 0 0                     # 1: programs for MS-DOS and 16-bit Windows start in emulators that are downloaded for it (README, "Old programs")

case $A1_RESOLUTION in *x*) ;; *) say "A1_RESOLUTION must be WIDTHxHEIGHT"; exit 2 ;; esac
case $A1_VIEWER in direct | x11) ;; *) say "A1_VIEWER must be direct or x11"; exit 2 ;; esac

# What only the image "full" has: said at once, and not after Windows was downloaded.
lacks() {
    say "$1 is not in this image. Use the one that has it, with the same volume and settings: the same name with -full after the tag"
    say "(ghcr.io/ptrinh/win11-oci-a1:latest-full), or docker build --target full. ${2:-}"
    exit 2
}
[ "$A1_VIEWER" = direct ] || command -v Xvnc >/dev/null || lacks "The X server of A1_VIEWER=x11" "A1_VIEWER=direct needs nothing of it."
[ "$A1_RENDERER" != lavapipe ] || ls /usr/share/vulkan/icd.d/lvp_icd* >/dev/null 2>&1 || lacks "Mesa's lavapipe (A1_RENDERER=lavapipe)" "A1_RENDERER=warp draws Direct3D with Windows' own renderer and needs nothing of it."

# ---- what the computer has to allow ----
[ "$(getconf PAGESIZE)" = 4096 ] || { say "this kernel has memory pages of $(getconf PAGESIZE) bytes; Windows needs 4096."; exit 1; }
scope=$(cat /proc/sys/kernel/yama/ptrace_scope 2>/dev/null || echo 0)
[ "$scope" -lt 2 ] || { say "kernel.yama.ptrace_scope is $scope on the host; PocketNT needs 0 or 1 (sudo sysctl kernel.yama.ptrace_scope=1)."; exit 1; }
mkdir -p "$DATA" "$XDG_STATE_HOME" 2>/dev/null
[ -w "$DATA" ] || { say "$DATA is not writable for $(id -un) ($(id -u)). Use a named volume, or chown the folder to $(id -u)."; exit 1; }

# ---- Windows: Microsoft's, fetched by PocketNT's own setup.sh, never part of the image ----
if [ ! -d "$ROOT" ]; then
    if [ "${ACCEPT_MICROSOFT_LICENSE:-}" != yes ]; then
        cat <<EOF
No Windows is installed in $ROOT.
PocketNT contains no Windows. Its setup gets Windows 11 for ARM64 from Microsoft's servers
(6.4 GB), and Microsoft's license terms apply to it. If you have a license for Windows 11
and accept Microsoft's license terms, start the container again with
    -e ACCEPT_MICROSOFT_LICENSE=yes
EOF
        exit 1
    fi
    free=$(df -Pk "$DATA" | awk 'NR == 2 { print int($4 / 1048576) }')
    say "installing Windows ($A1_LANGUAGE): $free GB free, about 14 GB are needed meanwhile"
    args=(--accept-license --language "$A1_LANGUAGE" --root "$ROOT")
    [ "$A1_EDGE" = 1 ] && args+=(--edge)
    [ -n "${A1_IMAGE:-}" ] && args+=(--image "$A1_IMAGE")
    ( # setup.sh says nothing while it downloads and unpacks; the sizes do.
        while sleep 20; do
            [ -f "$DATA/windows-$A1_LANGUAGE.esd" ] && [ ! -d "$ROOT.part" ] && echo "  downloaded: $(($(stat -c %s "$DATA/windows-$A1_LANGUAGE.esd") / 1048576)) MB"
            [ -d "$ROOT.part" ] && echo "  unpacked: $(du -sm "$ROOT.part" 2>/dev/null | cut -f1) MB"
        done
    ) &
    ticker=$!
    $HERE/setup.sh "${args[@]}" </dev/null
    status=$?
    kill $ticker 2>/dev/null
    [ "$status" = 0 ] || { say "Windows was not installed (setup.sh: $status). Start the container again to go on."; exit 1; }
fi
# A newer image over an older Windows: its drivers (setup.sh --update).
if [ -f $HERE/version ] && ! cmp -s $HERE/version "$ROOT.version"; then
    $HERE/setup.sh --update --root "$ROOT" && say "Windows got the drivers of this PocketNT"
fi

# ---- what PocketNT reads ----
export POCKETNT_HZ=$A1_FPS
case $A1_RENDERER in
    warp) export POCKETNT_GPU=0 ;;
    lavapipe)
        unset POCKETNT_GPU
        [ "$A1_RENDER_THREADS" = 0 ] || export LP_NUM_THREADS=$A1_RENDER_THREADS ;;
    *) say "A1_RENDERER must be warp or lavapipe"; exit 2 ;;
esac
if [ -n "$A1_SERVICES_OFF" ] && [ -z "${POCKETNT_SERVICES:-}" ]; then
    POCKETNT_SERVICES=$(echo "$A1_SERVICES_OFF" | tr -s ' ,' '\n\n' | sed '/^$/d; s/$/=4/' | paste -sd,)
    export POCKETNT_SERVICES
fi

# ---- a machine that scripts/a1-machines.sh made from another one: an identity of its own, once ----
# The serial number of drive C: is PocketNT's file beside the root and is drawn again when it is gone; MachineGuid is
# Windows' value in the registry. The computer's name stays POCKETNT: PocketNT sets it at every start.
if [ -f "$DATA/state/a1-new-identity" ]; then
    rm -f "$ROOT.serial"
    guid=$(cat /proc/sys/kernel/random/uuid)
    if POCKETNT_GPU=0 $HERE/pocketnt --root "$ROOT" reg.exe add 'HKLM\SOFTWARE\Microsoft\Cryptography' /v MachineGuid /t REG_SZ /d "$guid" /f </dev/null >/dev/null 2>>"$DATA/state/a1-reg.log"; then
        rm -f "$DATA/state/a1-new-identity"
        say "this machine is a clone: new MachineGuid and a new serial number for drive C:"
    else
        say "the clone's MachineGuid was not written (see $DATA/state/a1-reg.log); it has its source's until the next start"
    fi
    for _ in $(seq 50); do pgrep -x 'pocketnt|zygote|exe' >/dev/null || break; sleep 0.2; done
    sleep 2
fi

# ---- settings inside Windows, with its own reg.exe; once for each change of the setting ----
applied=$DATA/state/a1-applied
want="wallpaper=$A1_WALLPAPER"
if [ "$(cat "$applied" 2>/dev/null)" != "$want" ]; then
    reg() { POCKETNT_GPU=0 $HERE/pocketnt --root "$ROOT" reg.exe "$@" </dev/null >/dev/null 2>>"$DATA/state/a1-reg.log"; }
    ok=0
    if [ "$A1_WALLPAPER" = none ]; then
        # PocketNT's shell paints the background colour where the picture cannot be read; without a name it takes Windows' own picture.
        reg add 'HKCU\Control Panel\Desktop' /v WallPaper /t REG_SZ /d 'C:\Windows\Web\none' /f || ok=1
    elif [ -f "$applied" ]; then
        reg add 'HKCU\Control Panel\Desktop' /v WallPaper /t REG_SZ /d '' /f || ok=1
    fi
    [ $ok = 0 ] && echo "$want" >"$applied" || say "a setting of Windows was not written (see $DATA/state/a1-reg.log)"
    # Windows that starts right after such a command was seen not to come up (docs/oci-a1.md): its processes are let go first.
    for _ in $(seq 50); do pgrep -x 'pocketnt|zygote|exe' >/dev/null || break; sleep 0.2; done
    sleep 2
fi

# ---- A1_LEGACY=1: programs for MS-DOS and 16-bit Windows ----
# 64-bit Windows runs neither, and has no setting that hands a program for MS-DOS to another program. PocketNT's kernel
# has one (POCKETNT_DOS, POCKETNT_WIN16: the program that is started in place of such a one, with its path and arguments).
# Here the emulators are fetched from their authors' own releases, each checked against the SHA-256 below, and unpacked
# into C:\legacy; nothing of them is in the image or in this repository. Both are free software under the GPL, version 2
# (their LICENSE and COPYING files are beside them). The 16-bit emulator is a 32-bit program and needs Microsoft's Visual
# C++ runtime for x86, which Windows 11 does not bring: it is fetched from Microsoft's server and installed by its own
# installer, under Microsoft's license terms for it, and only when ACCEPT_VCREDIST_LICENSE=yes says that the user accepts them.
OTVDM_URL=https://github.com/otya128/winevdm/releases/download/v0.9.0/otvdm-v0.9.0.zip
OTVDM_SHA=842b11aed5fa81f3e1d4272e0ee7d37f1a5a8f936de825309dda672835e16fd4
DOSBOX_BASE=https://github.com/joncampbell123/dosbox-x/releases/download/dosbox-x-v2026.12.01
case $(uname -m) in
    aarch64) DOSBOX_ZIP=dosbox-x-vsbuild-arm64-2026.12.01-portable.zip DOSBOX_DIR=bin/ARM64/Release
             DOSBOX_SHA=8ed5f7eb6be8eeb6a1d38e1d77263e5374cc07f0ba674d2ccd45e9ff8ab0658d ;;
    *)       DOSBOX_ZIP=dosbox-x-vsbuild-win64-2026.12.01-portable.zip DOSBOX_DIR=bin/x64/Release
             DOSBOX_SHA=631ec7d088e60695bedf567b02d586fc0d8217b6b144588a3992064200141ab6 ;;
esac
VCREDIST_URL=https://download.visualstudio.microsoft.com/download/pr/ced55bd0-7b56-4221-832d-ba87f2f40e8c/0C09F2611660441084CE0DF425C51C11E147E6447963C3690F97E0B25C55ED64/VC_redist.x86.exe
VCREDIST_SHA=0c09f2611660441084ce0df425c51c11e147e6447963c3690f97e0b25c55ed64
fetch() { # URL SHA-256 FILE
    curl -fsSL --retry 3 -o "$3.part" "$1" && echo "$2  $3.part" | sha256sum -c --status && mv "$3.part" "$3" && return 0
    rm -f "$3.part"
    say "A1_LEGACY: $1 was not fetched, or is not the file that was expected"
    return 1
}
unpack() { # ZIP FOLDER-IN-IT TARGET: the files of that folder, and the licence files at the top of the archive
    python3 -c '
import os, sys, zipfile
archive, inside, target = sys.argv[1:4]
with zipfile.ZipFile(archive) as z:
    for name in z.namelist():
        if name.endswith("/"):
            continue
        if name.startswith(inside + "/"):
            to = name[len(inside) + 1:]
        elif "/" not in name:
            to = name
        else:
            continue
        path = os.path.join(target, to)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(z.read(name))
' "$@"
}
if [ "$A1_LEGACY" = 1 ]; then
    legacy=$ROOT/legacy
    mkdir -p "$legacy"
    if [ ! -f "$legacy/otvdm/otvdmw.exe" ] && fetch $OTVDM_URL $OTVDM_SHA "$legacy/otvdm.zip"; then
        rm -rf "$legacy/otvdm.new"
        unpack "$legacy/otvdm.zip" otvdm-v0.9.0 "$legacy/otvdm.new" && mv "$legacy/otvdm.new" "$legacy/otvdm" && say "A1_LEGACY: otvdm 0.9.0 (16-bit Windows) is in C:\\legacy\\otvdm"
        rm -f "$legacy/otvdm.zip"
    fi
    if [ ! -f "$legacy/dosbox-x/dosbox-x.exe" ] && fetch $DOSBOX_BASE/$DOSBOX_ZIP $DOSBOX_SHA "$legacy/dosbox-x.zip"; then
        rm -rf "$legacy/dosbox-x.new"
        unpack "$legacy/dosbox-x.zip" $DOSBOX_DIR "$legacy/dosbox-x.new" && mv "$legacy/dosbox-x.new" "$legacy/dosbox-x" && say "A1_LEGACY: DOSBox-X 2026.12.01 (MS-DOS) is in C:\\legacy\\dosbox-x"
        rm -f "$legacy/dosbox-x.zip"
    fi
    if [ -f "$legacy/otvdm/otvdmw.exe" ] && [ ! -f "$ROOT/Windows/SysWOW64/vcruntime140.dll" ] && [ "${ACCEPT_VCREDIST_LICENSE:-}" != yes ]; then
        say "A1_LEGACY: programs for 16-bit Windows need Microsoft's Visual C++ runtime for x86, which is not installed."
        say "A1_LEGACY: set ACCEPT_VCREDIST_LICENSE=yes to have it downloaded from Microsoft and installed: that says you accept Microsoft's license terms for it"
        say "A1_LEGACY: (https://visualstudio.microsoft.com/license-terms/vs2022-cruntime/). Programs for MS-DOS do not need it."
    elif [ -f "$legacy/otvdm/otvdmw.exe" ] && [ ! -f "$ROOT/Windows/SysWOW64/vcruntime140.dll" ] && fetch $VCREDIST_URL $VCREDIST_SHA "$legacy/VC_redist.x86.exe"; then
        say "A1_LEGACY: installing Microsoft's Visual C++ runtime for x86 (Microsoft's license terms apply to it)"
        POCKETNT_GPU=0 timeout 600 $HERE/pocketnt --root "$ROOT" 'C:\legacy\VC_redist.x86.exe' /install /quiet /norestart </dev/null >/dev/null 2>>"$DATA/state/a1-reg.log"
        [ -f "$ROOT/Windows/SysWOW64/vcruntime140.dll" ] || say "A1_LEGACY: the runtime was not installed; start C:\\legacy\\VC_redist.x86.exe in Windows"
        for _ in $(seq 50); do pgrep -x 'pocketnt|zygote|exe' >/dev/null || break; sleep 0.2; done
        sleep 2
    fi
    # What the kernel starts in place of such a program; a value that is set already stays.
    [ -f "$legacy/otvdm/otvdmw.exe" ] && : "${POCKETNT_WIN16:=C:\\legacy\\otvdm\\otvdmw.exe}" && export POCKETNT_WIN16
    [ -f "$legacy/dosbox-x/dosbox-x.exe" ] && : "${POCKETNT_DOS:=C:\\legacy\\dosbox-x\\dosbox-x.exe -fastlaunch}" && export POCKETNT_DOS
    say "A1_LEGACY: 16-bit Windows: ${POCKETNT_WIN16:-nothing}; MS-DOS: ${POCKETNT_DOS:-nothing}"
fi

# ---- the viewer for browsers: noVNC. docker/vnc_host.py serves it itself; with A1_VIEWER=x11 websockify stands between it and Xvnc ----
web=/tmp/web
mkdir -p $web && ln -sf /usr/share/novnc/* $web/
cat >$web/index.html <<EOF
<!doctype html><meta charset="utf-8"><title>Win11-OCI-A1</title>
<meta http-equiv="refresh" content="0; url=vnc.html?autoconnect=1&reconnect=1&resize=$A1_RESIZE&compression=$A1_VNC_COMPRESSION&quality=$A1_VNC_QUALITY">
EOF
if [ "$A1_VIEWER" = direct ]; then export A1_WEB=$web   # docker/vnc_host.py serves it
else websockify --web $web 8080 127.0.0.1:5900 >/tmp/websockify.log 2>&1 & fi
version=$($HERE/pocketnt-desktop --version 2>/dev/null | cut -d' ' -f2)
say "PocketNT $version, A1_VIEWER=$A1_VIEWER, ${A1_RESOLUTION} at ${A1_FPS} frames a second, renderer $A1_RENDERER, services off: ${POCKETNT_SERVICES:-none}"
say "browser: http://127.0.0.1:8080/  VNC: port 5900  (publish both on the host's loopback only)"
stop_all() { kill $(jobs -p) 2>/dev/null; }

# ---- the screen ----
if [ "$A1_VIEWER" = direct ]; then
    # docker/vnc_host.py is the display of PocketNT's kernel and the VNC server in one: no X server, no window.
    stopping=0
    trap 'stopping=1; say "stopping: Windows shuts down"; kill -TERM $host 2>/dev/null' TERM INT
    for try in 1 2 3; do
        began=$(date +%s)
        python3 /opt/a1/vnc_host.py serve "$@" &
        host=$!
        wait $host
        status=$?
        # A signal ends "wait" at once; Windows is given its time to shut down.
        while kill -0 $host 2>/dev/null; do
            wait $host
            status=$?
        done
        # Windows that ends within seconds did not start: once more.
        [ $stopping = 0 ] && [ $status != 0 ] && [ $(($(date +%s) - began)) -lt 30 ] && [ $try -lt 3 ] || break
        say "Windows did not start ($status); try $((try + 1))"
        sleep 3
    done
    say "Windows has ended ($status)"
    stop_all
    exit $status
fi

# A1_VIEWER=x11: upstream's pocketnt-desktop in a window that fills the screen of an X server that is a VNC server.
export DISPLAY=:1
rm -f /tmp/.X1-lock /tmp/.X11-unix/X1
security=(-SecurityTypes None)
if [ -n "${A1_VNC_PASSWORD:-}" ]; then
    printf '%s\n' "$A1_VNC_PASSWORD" | vncpasswd -f >/tmp/vncpasswd && chmod 600 /tmp/vncpasswd
    security=(-SecurityTypes VncAuth -PasswordFile /tmp/vncpasswd)
fi
unset A1_VNC_PASSWORD
Xvnc :1 -geometry "$A1_RESOLUTION" -depth 24 -rfbport 5900 "${security[@]}" -AlwaysShared -AcceptSetDesktopSize=1 \
    -FrameRate "$A1_FPS" -desktop "Win11-OCI-A1" -nolisten tcp >/tmp/xvnc.log 2>&1 &
for _ in $(seq 50); do [ -e /tmp/.X11-unix/X1 ] && break; sleep 0.1; done
[ -e /tmp/.X11-unix/X1 ] || { say "Xvnc did not start:"; cat /tmp/xvnc.log; exit 1; }
xsetroot -solid '#1b2a3a' 2>/dev/null
openbox --config-file /opt/a1/openbox.xml >/tmp/openbox.log 2>&1 &
export SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy
export SDL_RENDER_DRIVER=${SDL_RENDER_DRIVER:-software}   # the window's picture is copied by the processor: no OpenGL of Mesa for that

[ "$A1_UPDATES" = 1 ] && $HERE/pocketnt-desktop --updates || $HERE/pocketnt-desktop --no-updates
desktop=
stop() {
    say "stopping: Windows shuts down"
    trap - TERM INT
    if [ -n "$desktop" ]; then
        kill -TERM "$desktop" 2>/dev/null
        for _ in $(seq 200); do kill -0 "$desktop" 2>/dev/null || break; sleep 0.1; done
        kill -KILL "$desktop" 2>/dev/null
    fi
    stop_all
    exit 0
}
trap stop TERM INT
# pocketnt-desktop was seen to wait for ever before it had started Windows, twice in some twenty starts on the A1
# (docs/oci-a1.md, "What was seen to fail"). So it is looked at after a while, and started again if Windows is not there.
tries=0
while :; do
    tries=$((tries + 1))
    ${A1_WRAP:-} $HERE/pocketnt-desktop --root "$ROOT" "$@" >"$DATA/state/desktop.out" 2>&1 &   # A1_WRAP: a debugger or tracer in front
    desktop=$!
    ( sleep "${A1_START_TIMEOUT:-45}"
      if kill -0 $desktop 2>/dev/null && ! pgrep -x pocketnt >/dev/null; then
          echo "[a1] pocketnt-desktop has not started Windows after ${A1_START_TIMEOUT:-45} s: $(ls /proc/$desktop/task | wc -l) thread(s); windows:"
          xwininfo -root -tree 2>&1 | grep -v 'has no name' | head -12
          touch /tmp/a1-stuck
          kill -KILL $desktop
      fi ) &
    watch=$!
    wait $desktop
    status=$?
    kill $watch 2>/dev/null
    [ -e /tmp/a1-stuck ] && [ $tries -lt 3 ] || break
    rm -f /tmp/a1-stuck
    say "starting pocketnt-desktop again (try $((tries + 1)))"
done
say "pocketnt-desktop ended ($status); the last lines of $DATA/state/desktop.out:"
tail -5 "$DATA/state/desktop.out"
stop_all
exit $status
