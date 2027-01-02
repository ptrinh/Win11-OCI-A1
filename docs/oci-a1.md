# Measurements on an Oracle Cloud Ampere A1

What the defaults of the `a1` profile rest on. Everything here was measured on one VM on 2027-01-01:

- Oracle Cloud "Always Free" VM.Standard.A1.Flex, 4 Neoverse-N1 cores, 24 GB, no KVM, no GPU;
  Ubuntu, kernel 7.0.0-1020-oracle, 4 KB pages, `kernel.yama.ptrace_scope` 1, Docker 29.10.
- The container: `--cpus 2 --cpu-shares 16 --memory 4g` (6g for the first runs), Docker's default
  seccomp profile, no privileges, no devices, a named volume.
- Upstream release 0.5.7 unless it says otherwise; Windows 11 Pro 26H2, build 26300.10251, English.
- **The VM was busy with other work all the time** (load average 4 to 26 on 4 cores; other containers
  were started and stopped by other tests). Figures are each container's own, from its cgroup
  (`memory.stat`, `cpu.stat`), one run of each unless a range is given. Treat differences under about
  10 % as noise.

The tool is `docker/measure.py` (in the image as `/opt/a1/measure.py`): `snapshot` lists processes,
anonymous memory and disk; `idle`, `quiet`, `drag` and `wheel` connect a VNC viewer of their own that
counts the updates and bytes it is sent while the container's processor time is read. "Frames" are
updates that reached that viewer. Processor time is in per cent of one core.

## Installation

| | |
| --- | --- |
| Download of Windows from Microsoft (6.44 GB, checked against its SHA-256 by upstream's `setup.sh`) | about 1 minute |
| Whole installation with Edge | about 5 minutes |
| Disk while installing | about 14 GB |
| Disk afterwards | 7.6 GB: `Windows` 5.9 GB, `Program Files (x86)` (Edge) 1.1 GB |
| What the image itself is, with no file of Windows | 72 MB to download, 233 MB of files (317 MB in `docker images`, which counts the packed layers, too). With the X server, lavapipe and ImageMagick (`latest-full`) 252 MB, 791 MB and 1.09 GB. Until 2027-01-02 there was one image: 291 MB, 924 MB and 1.27 GB |

*Hard links* (2027-01-02, one installation of each kind, on ext4). `pntsetup` now gives a file that has
several names in Microsoft's image these names here, too, instead of a copy for each: mostly .NET's
libraries. And Edge's folder `ResiliencyLinks`, which holds most of Edge's data a second time, becomes
second names of the same files; in the image they are copies. Only a new installation gets this.

| `rootfs` right after the installation (`du -sm`) | |
| --- | --- |
| Each name a file of its own, as before | 6978 MB |
| The names that the image has (1266 names) | 6644 MB |
| With Edge's (2126 names) | 6454 MB: 524 MB less |

A write through one name changes the other, as on a real Windows. Whether something does that was looked
at with an overlay on such a root, which copies each file that is opened for writing: PowerShell, the C#
compilers for ARM64, x64 and x86, Notepad and Edge with a page, about ten minutes, opened none of the
linked files for writing. An update of Edge by itself was not waited for.

## The display: upstream's window in an X server, or the kernel's screen served directly

Upstream's Linux release shows Windows in `pocketnt-desktop`, an SDL window. On a server that means an
X server that is also a VNC server (Xvnc), a window manager, and that window, which draws the whole
screen again with SDL's software renderer for every change. `docker/vnc_host.py` speaks the protocol
between the kernel and its display itself (a shared picture, rectangles that changed, input lines) and
is a VNC server at once: what changed is compressed straight from the kernel's picture.

1280x800, a File Explorer window dragged for 10 s, then 4000 lines scrolled in Notepad with the wheel:

| | `upstream` profile: `pocketnt-desktop` in Xvnc, 60 Hz | `x11` viewer with the other `a1` settings | `a1` profile: `vnc_host.py`, 30 Hz | `vnc_host.py`, 60 Hz |
| --- | --- | --- | --- | --- |
| Desktop alone: processes | 21 | | 17 | 17 |
| Desktop alone: anonymous memory | 165 MB | | 120 MB | 120 MB |
| Desktop alone: processor | 0.6 % | 0.6 % | 0.3 % | 0.3 % |
| Dragging: frames a second | 43 | 49 | 30 (the limit) | 35 |
| Dragging: processor | 155 % | 177 % | 60 to 66 % | 91 % |
| of it the display | `pocketnt-desktop` 87 %, Xvnc 56 % | | `vnc_host.py` 48 to 55 % | |
| of it the kernel | 8 % | | 10 % | |
| Scrolling: frames a second | 25 | 22 | 14 to 30 | 33 |
| Scrolling: processor | 113 % | 108 % | 21 to 38 % | 41 % |
| Explorer and Notepad open: anonymous memory | 233 MB | 234 MB | 191 to 198 MB | 190 MB |

So the default is `A1_VIEWER=direct` at `A1_FPS=30`: the same work for about a third of the processor
time, 45 MB less memory and four processes fewer. 60 Hz gave five more frames a second while dragging
for half as much processor time again; it is a setting. The frame rates of the two viewers are not the
same thing (Xvnc sent more, smaller updates), and the scroll test's rate depends on how fast the test's
wheel events arrive, which the busy VM changed from run to run.

With the pointer moved over the desktop with the button held (a selection rectangle, a few hundred
pixels changing) the `x11` viewer took 161 % of a core, 145 % of it `pocketnt-desktop`: its cost does
not depend on how much changed.

`x11` only: `pocketnt-desktop` hung at its start three times in about twenty starts, with one thread,
its window made but not shown and no kernel process. Each time a console command (`reg.exe`) had ended
just before. It did not happen under `strace` or with three other window managers, and the cause was
not found. The entrypoint now lets such a command's processes end first and starts the window again
when no kernel appears within 45 s.

### What is sent, and by which process (2027-01-02)

The kernel says which part of the picture programs drew again, which is more than what looks different. Since then `vnc_host.py`
compares that part with what viewers have, sends only the difference, and finds what only moved (a dragged window, a scrolled page),
which the viewer copies within its own picture (CopyRect). It also serves noVNC's page and WebSocket itself, so no `websockify` runs.
The same machine and the same kernel (0.6.5), runs of 10 s each (range of three for the drag, four for the scroll), 1280x800, 2 cores,
load average 1 to 3:

| | Before | After |
| --- | --- | --- |
| Idle desktop, no viewer: anonymous memory | 125 MB | 105 to 106 MB |
| Explorer dragged: sent | 2470 to 2471 KB/s | under 1 KB/s: 99 % of the pixels were copies |
| Explorer dragged: processor, whole container | 34 % | 21 to 22 % |
| of it `vnc_host.py` | 21 % | 9 % |
| Explorer dragged: frames a second | 30 | 30 |
| Edge, a page of text scrolled 20 notches a second: sent | 1710 to 1712 KB/s | 491 KB/s: 68 to 71 % copies |
| Edge scrolled: processor, whole container | 39 to 41 %, one run 59 % | 33 to 35 %, one run 52 % |
| of it `vnc_host.py` | 14 % | 9 % |
| Edge scrolled: frames a second | 20 | 20 |

That is with the wallpaper off and a window of one's own over a black desktop, the best case for a copy. On a page whose lines are all
alike, a scroll cannot be told from another one and is sent as before.

The copies depend on a picture that holds still. The kernel waits with the next one until the display has said `g` for the last; the
VNC host used to say it once more whenever a viewer came back, after which the kernel took it for a display that had stopped and drew
into the picture while it was read: with that, only 40 to 48 % of the pixels of the same drag were found as copies.

Tried with noVNC in Chromium and Firefox (Playwright's, headless) and with Apache Guacamole's `guacd` 1.6.0 and its JavaScript client,
up to three viewers at once: after dragging, scrolling in Edge, typing, changes of the size and a cut connection, each canvas was
compared with the server's picture, pixel by pixel. `guacd` used to show parts of an old picture after the size changed (14 of 35
changes); a new size now goes out in an update of its own (0 of 35).

### By what it is compressed

`zlib-ng` (2.3.3 in its authors' wheel for Python, 120 KB to download, 350 KB unpacked) does level 1 of `A1_VNC_ZLIB` since 2027-01-02, with
its own level 2. What the VNC host compressed in three sessions was recorded and compressed again, each part ended with a sync flush
as it is sent. Processor time of one core, median of three, and what came out; zlib unpacked every one of them to what it had been:

| | 188 parts of a page being scrolled, 77 MB | 142 parts of windows that open, 72 MB | 194 parts of an animation with gradients, 371 MB |
| --- | --- | --- | --- |
| zlib, level 1 | 241 ms, 3.17 MB | 185 ms, 2.66 MB | 2384 ms, 66.5 MB |
| ISA-L 1.9.1 (`isal`), level 1 | 91 ms, 3.27 MB | 82 ms, 2.80 MB | 1170 ms, 75.6 MB |
| zlib-ng, level 1 | 79 ms, 3.99 MB | 66 ms, 3.42 MB | 1084 ms, 96.5 MB |
| **zlib-ng, level 2** | 102 ms, 2.50 MB | 87 ms, 2.24 MB | 1597 ms, 61.8 MB |

It is the only one that takes less than zlib in both. ISA-L would save some more processor time where much changes, for a seventh more
bytes: that animation in Edge, 30 frames a second, took the container 106 to 116 % of a core with zlib, 95 to 104 % with zlib-ng and
90 to 95 % with ISA-L, at 10.6, 9.8 and 12.0 MB a second. Scrolled text was within the noise of the whole container: little is left
to compress there once moved parts go as copies.

## Settings that were tried

| Setting | Measured | Default |
| --- | --- | --- |
| `A1_VNC_ZLIB` 1 / `rle` / 6, dragging (all by zlib, before copies) | 66 % / 70 % / 83 % of a core, 2.4 / 5.0 / 1.9 MB a second | 1. `rle` (run lengths and Huffman only) did **not** help: twice the bytes for the same processor time |
| `A1_WALLPAPER` `none` / `keep`, dragging | 2.4 / 5.1 MB a second, 59 / 66 % | `none` |
| `A1_RENDERER` `warp` / `lavapipe`, GDI programs (Explorer, Notepad) | 60 / 63 % dragging, 23 / 29 % scrolling | `warp`: **no difference** beyond noise |
| `A1_RENDERER` `warp` / `lavapipe`, Edge scrolling a long page | 18.8 / 15.9 frames a second, 66 / 65 % | `warp`: no difference here either. `A1_RENDER_THREADS` was therefore not explored |
| `A1_IDLE_HIDE` 1 / 0, idle desktop, no viewer | 0.3 / 0.4 % | 1, but **no gain was shown**: an idle desktop composes nothing anyway, and with a console printing without end the kernel took 89 % either way (that run may have had a viewer connected). It is kept because it costs nothing |
| `A1_SERVICES_OFF=netprofm,WinHttpAutoProxySvc,Dhcp,winmgmt,EventSystem` | 15 processes for 18, 120 MB for 137 MB (the comparison had `tasklist` running, which starts WMI), and `tasklist /svc` printed nothing any more | none. Upstream already starts only what is needed: see below |
| Screen 1710x892 at 100 % / 3420x1784 at 200 %, dragging | 28.5 / 19.6 frames a second, 80 / 96 % | `A1_SCALE=auto`: a viewer on a HiDPI display gets half of what it asks for and scales it up |

The 200 % run was also sent uncompressed (290 MB a second) because rectangles wider than 2048 pixels
fell out of the Tight encoding; they are split now, and that run was not repeated.

**Services.** On a desktop that has just started, with nothing opened, `tasklist /svc` shows: KeyIso
(in lsass), DcomLaunch, LSM, Power, RpcEptMapper, RpcSs, Dnscache, CoreMessagingRegistrar, Appinfo,
ProfSvc, StateRepository, Dhcp, EventSystem, netprofm, nsi, and winmgmt (started by `tasklist`
itself). Upstream's kernel sets most Windows services to start on demand and never starts
NetSetupSvc, WSearch, DoSvc, WaaSMedicSvc and DPS. There is no Defender, no Windows Update, no
indexing, no telemetry service and no scheduled task running, which is what trimming scripts for a
real Windows (such as [nano11-trim](https://github.com/ptrinh/nano11-trim)) spend their effort on;
nothing of that list applies here. The whole of Windows at an idle desktop is 12 to 14 processes and
0.12 GB.

**Memory limit.** Anonymous memory: bare desktop 0.12 GB; Explorer and Notepad 0.19 GB; Edge with one
page, Command Prompt, PowerShell, Task Manager and Registry Editor together 0.44 to 0.46 GB. The cgroup
was charged 1 to 3 GB at those moments, nearly all of it file cache, which the kernel gives back. 4 GB
as the limit in the examples is therefore generous; smaller limits were not tried.

**Windows sees the host**: 4 processors and 23.4 GB whatever the container's limits are.

## Speed of programs

7-Zip's benchmark (`7z b -mmt2 -md22`, total rating in MIPS), two runs back to back, in the container
limited to 2 cores while the VM's load average was 15 to 26:

| | run 1 | run 2 |
| --- | --- | --- |
| Linux, native (Ubuntu's 7-Zip 23.01) | 6483 | 7993 |
| ARM64 build for Windows (24.09) on the kernel layer | 8297 | 10481 |
| x64 build for Windows (24.09) through Prism | 4825 | 8142 |

ARM64 code runs directly on the processor, and these runs show no cost against Linux (the two are
different versions of 7-Zip, and the spread between runs is larger than the difference). x64 code
through Microsoft's translator ran at 58 to 88 % of the ARM64 build's rating over four pairs of runs.
For firmer numbers the VM would have to be idle.

Starting things, first time after the container's start: `cmd /c ver` 0.44 s (0.05 s the second time),
PowerShell 5.1 to its first output 18.6 s, its window 20 to 40 s, Edge with a page about a minute,
the 7-Zip MSI 28 s.

## Several machines

Each machine is a container; `scripts/a1-machines.sh` gives each a Docker volume that is an overlay on
the volume in which Windows was installed once. Three test machines beside the one in use, all idle at
their desktops:

| Each machine | |
| --- | --- |
| Anonymous memory, idle desktop | 117 to 120 MB |
| Kernel memory (page tables, stacks) | 18 to 25 MB |
| Anonymous memory with Explorer and Notepad open | 169 to 180 MB |
| The machine that a person was using at the time | 209 MB |
| Processor, idle | 0.17 to 0.35 % of a core |
| Disk it wrote at its first start | 293 MB (the catalog database `catroot2`, registry hives, the user's folder) |
| Disk after an hour of tests with Edge | 1.2 GB |
| Disk of the base, once for all machines | 7.6 GB |

Starting the second, third and fourth machine did not change the first one's anonymous memory, and
dragging a window in one machine while three others idled gave the figures of a machine alone (29.7
frames a second, 66 % of a core). File cache charged to a container was between 20 and 800 MB and says
little: a page of a shared file is charged to whichever container read it first. That the machines'
unchanged files are in the page cache once is how overlayfs works (they are the same files of the
lower layer); it was not separated by measurement.

Four idle machines are therefore about 0.6 GB that nothing else can use. What limits the number of
machines on an A1 is the four cores when people work at once, not memory.

*Identity.* Checked on three machines: each had a `MachineGuid` and a serial number of drive `C:` of
its own after its first start. `hostname` answered `PocketNT` in all of them.

*Why an overlay and not hard links*, which the script for macOS in iDroid-OCI-A1 uses: there the
kernel refuses writes outside the user's data, here a Windows program may open any file of drive `C:`
and write into it, which through a hard link would change it in every machine. (That is from how the
kernel layer works, as administrator over the whole drive; it was not put to a test.)

### KSM and compressed swap on the host

`A1_KSM=1` (the `a1` default) makes every process of the container allow the host to merge its
identical pages (`prctl(PR_SET_MEMORY_MERGE)` before anything else starts; the call succeeded in the
unprivileged container). It changes nothing until the host runs KSM. `scripts/a1-host-memory.sh`
switches KSM and zram on the host and puts an idle container away (`park`).

Measured with three test machines made for it (image 0.6.0 built from source, 2 cores and 4 GB
each, the machine in use and the other containers of the VM left alone), host load 1 to 7, one run.
Both switches were off before and are off again after.

*Before, both off.*

| Each of the three machines | Idle desktop | Notepad, Explorer and Edge (one page) open |
| --- | --- | --- |
| Processes | not counted in this run (15 in the runs above) | 27 |
| Anonymous memory | 116 MB | 353 to 361 MB |
| Kernel memory | 22 MB | 87 to 93 MB |
| Processor | 0.2 % of a core | 2.7 to 3.1 % of a core |

*KSM*, switched on with the three machines in the second state:

| | |
| --- | --- |
| Anonymous memory of each machine after one minute at 2000 pages every 20 ms | 268 to 300 MB: 57 to 88 MB less, about a fifth |
| After six minutes | the same (268 to 300 MB): all of it came in the first minute |
| Merged mappings in a machine's processes (`/proc/PID/ksm_stat`) | 93 to 103 MB |
| `ksmd` at 2000 pages every 20 ms | 12 to 33 % of a core, for the whole host |
| `ksmd` at the script's own pace, 500 pages every 50 ms (two minutes, after the above) | 0.8 % of a core; what was merged stayed merged |
| Notepad started in a machine: time until its process was there | 0.36 and 0.37 s before, 0.37 and 0.48 s with KSM on |

`ksmd` looks at every page that any container of the host has offered, and on this VM that included
a macOS container of several GB and the machine in use, so its cost is the host's and not these three
machines'; how long the slower pace takes to find the same pages was not measured, and neither was
what KSM takes from machines that only idle at their desktop (an earlier look, while another test had
KSM on, showed about 35 MB for a machine with Explorer open and nothing for one it had not reached yet).

*zram and `park`*, after that (KSM stopped, what it had merged still merged):

| | |
| --- | --- |
| `park` of one machine | 3.2 to 3.9 s; charged memory 1272 to 1462 MB (most of it file cache) down to 53 to 64 MB; 312 to 383 MB into swap |
| All three parked | 1007 MB in swap, held in 197 MB of memory (5 to 1); anonymous memory left in the machines 1 to 6 MB each |
| A parked machine 60 to 90 s later, nobody using it | 20 to 38 MB of anonymous memory back, 290 to 380 MB still in swap: Edge and the desktop keep touching a little |
| Notepad started in a parked machine: time until its process was there | 0.8 s (parked 90 s before) and 1.5 s (parked 60 s before, with Edge open in front); 0.36 to 0.38 s when not parked |
| The second and third start after that | 0.42 and 0.40 s |

So a parked machine gives back about 0.3 GB (its anonymous memory, kept in a fifth of that), and the
first thing done in it afterwards takes half a second to a second longer. How smooth a window moves
right after a park was not measured: the pointer's drag in these runs did not hit a window's title.

**Is it worth it.** On an A1, for a handful of machines: no. A machine in use is about 0.45 GB
(anonymous and kernel memory), so four are under 2 GB of the 24, and what runs out first is the four
cores. Reckoned from the figures above, not measured with that many machines:

- KSM gives about 75 MB for each machine with a browser open, so about 1 GB needs some thirteen such
  machines, against a `ksmd` that never stops and the side channel named in the README. Leave it off
  unless the host holds a dozen machines or more and memory, not the processor, is what is short.
  Two macOS machines in iDroid-OCI-A1 (where the script comes from) gave back 2 GB; these machines
  hold far less memory to begin with.
- zram with `park` gives about 0.3 GB for each machine put away, at no cost while nothing is
  swapped. It starts to matter where more machines are open than memory holds, which on an A1 with
  nothing else on it is some tens of machines, most of them idle; from there, parking the idle ones
  is the cheaper of the two switches.

`A1_KSM=1` stays the default: it costs nothing while the host's KSM is off.

## Compressing the installed Windows

Nothing here is set up by this repository, and no default changes. The sizes and speeds were measured on
2027-01-02 by making the files in a container. **No such file was mounted and no machine was run on one**:
that needs a mount on the host. What was not tried says so.

*Sizes*, for a base with Edge, 7-Zip and .NET's libraries compiled (21,106 files, 0.6.3):

| | `rootfs` alone | `rootfs` and `rootfs.images` | Processor time to make the second |
| --- | --- | --- | --- |
| ext4, as now | 7315 MB | 8601 MB | |
| erofs, lz4, 16 KB clusters | not made | 4870 MB | 23 s |
| erofs, lz4hc level 9, 64 KB clusters | 3487 MB | 4057 MB | 320 s |
| squashfs, zstd level 1, 128 KB blocks | 2973 MB | 3501 MB | 33 s |
| squashfs, zstd level 15, 128 KB blocks | not made | 2947 MB | 1100 s |

`mksquashfs` also stores files with the same contents once, which is part of its lead. erofs with zstd
was not made: Ubuntu 24.04's `mkfs.erofs` 1.7.1 lacks it.

*Unpacking*, one core, 300 MB of libraries from `System32` in memory, three runs: zstd level 1 595 MB a
second, zstd level 15 440 to 490, lz4hc about 2480 (128 KB blocks for zstd, 256 KB for lz4). So for each GB that is read
from the disk the first time, about 1.7 s of a core with zstd and 0.4 s with lz4, and less than half as
much to read. That is reckoned from the speed of the command line tools; the kernel's own, and the time
until a desktop is up, were not measured. What is in the file cache is unpacked there, so a second read
costs nothing more and the cache takes as much memory as now.

**Is it worth it.** It saves 4 to 5 GB once for each host, not for each machine: a machine's own layer
stays as it is. On an A1 with its 200 GB, no. On a small disk, erofs with lz4hc is what to try first: it
unpacks four times as fast as zstd and takes 0.5 GB more.

### The base as an erofs file (not tried)

What it needs: root on the host or the right to run docker; a kernel from 6.12 on with
`CONFIG_EROFS_FS_BACKED_BY_FILE` and `CONFIG_EROFS_FS_ZIP` (`grep EROFS /boot/config-$(uname -r)`; Ubuntu's
7.0.0-1020-oracle has both), else a loop device that somebody sets up as root; space for both copies
until the old one is removed. The file cannot be changed: a new base is a new file.

1. Make the file. This step was run, without the exclusion. Nothing may use the base meanwhile.

   ```sh
   docker volume create win11-z-file
   docker run --rm --user 0 --entrypoint sh -v win11-base:/b:ro -v win11-z-file:/out ubuntu:24.04 -c '
     apt-get update -q && apt-get install -yq erofs-utils &&
     mkfs.erofs -zlz4hc,9 -C65536 --exclude-path=rootfs.images /out/base.erofs /b'
   ```

   `rootfs.images` stays out because it would be of no use: PocketNT takes an image from there only if
   the inode number and the change time of the file it was made from are still the same
   (`same_origin` in `kernel/src/image.cpp`), and in the new file system they are not. So **each machine
   makes its images again in its own layer**, uncompressed, which took 279 MB for a desktop alone when it
   was measured for another change. The file is 5.1 GB smaller than the base with its images, so
   from about 18 machines on nothing is saved.

2. Have Docker mount it, and keep it mounted. A volume is only mounted while a container has it.

   ```sh
   docker volume create --driver local --opt type=erofs --opt o=ro \
     --opt device="$(docker volume inspect -f '{{.Mountpoint}}' win11-z-file)/base.erofs" win11-z
   docker run -d --name win11-z-keep --restart unless-stopped --entrypoint sleep \
     -v win11-z:/b:ro ubuntu:24.04 infinity
   ```

3. Make each machine's overlay with `lowerdir` = the mountpoint of `win11-z`. `scripts/a1-machines.sh`
   refuses a base that a running container uses, which is right for a base that can be written and in the
   way here, so its `docker volume create` lines have to be run by hand.

After the host starts, `win11-z-keep` has to run before any machine; Docker does not promise that order. A
machine that starts first would find an empty folder in place of Windows. So machines made this way
should not have a restart policy of their own.

### Compression by the file system under Docker's volumes (not tried)

btrfs (`compress=zstd:1`) packs at most 128 KB at a time, so the sizes for squashfs with zstd level 1 are a guide,
without its storing the same files once. It can be written, so machines' layers get smaller too, and the base is a
plain volume as now. It needs a disk or partition of its own for btrfs, made and mounted by the
host's administrator, and volumes there:

```sh
docker volume create --driver local --opt type=none --opt o=bind --opt device=/mnt/btrfs/win11-base win11-base
```

`scripts/a1-machines.sh` would need the same for the layers, and does not do that: Docker reports its own folder as such a volume's
mountpoint, not `/mnt/btrfs/...`. Programs are mapped from their files all the time; Linux allows that
on btrfs, erofs and squashfs, compressed or not, while ZFS keeps mapped pages in its own cache as well, which costs memory twice.

## Upstream 0.6.0, and the build from source

The same checks on one test machine (an overlay machine on the Windows that 0.5.7 had installed; each
image's first start ran upstream's `setup.sh --update`), one after the other:

| | 0.5.7, upstream's release | 0.6.0, upstream's release | 0.6.0, built from source here |
| --- | --- | --- | --- |
| Idle desktop: processes, anonymous memory, processor | 15, 124 MB, 0.4 % | 15, 122 MB, 0.4 % | 15, 123 MB, 0.3 % |
| Explorer dragged | 29.4 frames a second, 70 % | 29.9, 59 % | 29.9, 66 % |
| A viewer asks for 2600x1400, then 1500x900 | 1300x700, 1500x900 | the same | the same |
| Edge with a page: anonymous memory | 364 MB | 387 MB | 348 MB |
| 7-Zip MSI removed, installed again | 3.8 s, 2.7 s | 4.4 s, 2.6 s | 3.5 s, 2.2 s |
| 7-Zip benchmark, ARM64 / x64 through Prism (MIPS) | 9456 / 6585 | 9615 / not recorded | 10691 / 7570 |
| Start menu, typing in Notepad, Edge's page (looked at in screenshots) | | not looked at | yes |

No difference beyond the noise of this VM. The protocol between the kernel and its display did not
change between the two versions (`kernel/src/win32k/host.cpp` gained three lines, none of them in it).

## What was not measured

- A VM with nothing else running, and repeated runs.
- Sound, and anything that needs a GPU.
- More than one viewer on one machine at a time while measuring; Guacamole was used by hand, not timed.
- Memory limits under 4 GB, and more than four machines.
- Upstream's own test list (`scripts/test_app.sh`) was not run; it is written for a phone.
