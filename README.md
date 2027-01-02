# Win11-OCI-A1

**English** · [Tiếng Việt](README.vi.md) · [简体中文](README.zh-CN.md)

![A browser tab with Apache Guacamole showing the Windows desktop on the A1: ArtCraft Launcher with its list of apps, PdfCraft open behind it](docs/images/guacamole-artcraft.png)

*Controlled from a web browser through [Apache Guacamole](https://guacamole.apache.org/), which connects to the
container's VNC port. On the A1, without a GPU: ArtCraft Launcher and PdfCraft, programs for x64.*

**Windows 11 ARM64 programs in Docker on an Oracle Cloud "Always Free" Ampere A1 VM (arm64, 4 cores,
24 GB, no KVM, no GPU, no screen), used from a browser or a VNC viewer.**

There is no virtual machine: unmodified Windows programs and Microsoft's own DLLs run in ordinary
Linux processes on a user-mode NT kernel, so no KVM is needed and ARM64 code runs directly on the A1's
cores. That kernel is not ours: see [Based on](#based-on). This repository adds what a rented server
needs around it:

- a **Docker image** (`ghcr.io/ptrinh/win11-oci-a1`, linux/arm64 and linux/amd64) that holds the kernel
  layer, built from the unchanged source kept here, and **no file of Windows**;
- a **display for a machine without one**: `docker/vnc_host.py` is the kernel's screen and a VNC server
  in one process, with noVNC for browsers. It replaces an X server plus upstream's window and costs a
  third of the processor time when a window is dragged;
- **settings chosen from measurements** on an A1 ([docs/oci-a1.md](docs/oci-a1.md)), each one an
  environment variable;
- **several machines from one installed Windows** (one container for each person), with the memory and
  disk they can share.

## Based on

**[PocketNT](https://github.com/everettjf/PocketNT)** by [everettjf](https://github.com/everettjf) and
its contributors, [GPL-3.0](LICENSE) with [additional terms](ADDITIONAL-TERMS.md) for its name and icon.
Win11-OCI-A1 is a fork of it for one kind of computer and a changed version in the GPL's sense: what is
changed is listed under [License](#license). It is not PocketNT and not an edition of it, and its authors
neither made nor checked nor support this repository. For phones, PCs with a GPU and Macs, and for
everything about the kernel itself, go to upstream and its
[documentation](https://github.com/everettjf/PocketNT/tree/main/docs); upstream's documents are kept in
[docs/](docs/) unchanged, and problems with this image or these scripts belong in this repository's
issues, not upstream's.

> **Windows is Microsoft's.** Neither this repository nor the image contains Windows. At the first
> start upstream's own `setup.sh` downloads Windows 11 for ARM64 from Microsoft's servers, and it does so
> only after you have set `ACCEPT_MICROSOFT_LICENSE=yes`, which says that **you have a license for
> Windows 11 and accept Microsoft's license terms**. Whether those terms cover your use (a rented
> server, several machines from one copy) is for you to check; upstream says the same in
> [docs/windows-image.md](docs/windows-image.md). Nobody is signed in to a Microsoft account and no
> product key is entered anywhere.

> **Not a sandbox.** The kernel does not enforce Windows' security boundaries: every program runs as
> administrator of its machine, with the rights of the container's user. Run programs you trust, keep
> the ports on the loopback, and give each person a container of their own.

## What was seen working

On an A1 (4 Neoverse-N1 cores, 24 GB, Ubuntu, kernel 7.0, Docker 29) on 2027-01-01, upstream release 0.5.7
(the last rows again with 0.6.0), Windows 11 Pro 26H2 (build 26300.10251), in a container limited to 2 cores, while the VM did other work:

| | |
| --- | --- |
| Docker's default seccomp profile, no privileges, no devices, no host setting changed | works |
| Download and installation of Windows by upstream's `setup.sh` | 6.4 GB in about a minute, the whole installation about 5 minutes, 7.6 GB afterwards |
| Desktop, taskbar, Start menu | works |
| File Explorer, Notepad (typing, symbols with Shift) | works |
| Command Prompt and PowerShell 5.1 in windows | works (PowerShell takes 20 to 40 s to its first prompt) |
| Task Manager, Registry Editor | works |
| Microsoft Edge 158, a page over HTTPS | works, software rendering |
| Network: `curl.exe` over HTTPS, `ping` | works |
| Installing an MSI (7-Zip 24.09 x64, `msiexec /qn`) | works, 28 s |
| An x64 program through Prism (7-Zip's benchmark) | works, 60 to 80 % of the ARM64 build's speed |
| An ARM64 program (7-Zip's benchmark) against the same on Linux | the same speed, within the noise of a busy VM |
| Browser (noVNC page and WebSocket), VNC viewer, Apache Guacamole (VNC) | works |
| `docker stop` | Windows shuts down, 15 to 21 s (give it `--stop-timeout 30`) |
| The same with 0.6.0, from upstream's release and built from source here: desktop, Explorer, typing, Edge, MSI, 7-Zip, a viewer's resize | works, same memory and speed within noise |
| Windows' own Remote Desktop server (`sc start TermService`) | does not start; nothing listens on 3389 |
| Sound, a GPU, USB, printing | not there: see [Limits](#limits) |

That is one run of each on one VM, not a test suite. What upstream tests is in
[docs/programs.md](docs/programs.md).

## Start

The VM needs Docker and 15 GB of free disk (7.6 GB stay in use). Nothing is installed on the host.

```sh
docker run -d --name win11-1 --init --cpus 2 --cpu-shares 16 --memory 4g --stop-timeout 30 \
  -e ACCEPT_MICROSOFT_LICENSE=yes \
  -e A1_VNC_PASSWORD='choose one' \
  -v win11-base:/data \
  -p 127.0.0.1:8098:8080 -p 127.0.0.1:5908:5900 \
  ghcr.io/ptrinh/win11-oci-a1:latest
docker logs -f win11-1      # the download and the installation, then "browser: ..."
```

or `ACCEPT_MICROSOFT_LICENSE=yes docker compose -f docker-compose.oci-a1.yml up -d`.
Read the note about Microsoft's license above before you set that variable.

Then, from your own computer:

```sh
ssh -L 8098:127.0.0.1:8098 -L 5908:127.0.0.1:5908 your-vm
```

and open <http://127.0.0.1:8098/> in a browser, or point a VNC viewer at `127.0.0.1:5908`. In Apache
Guacamole it is a connection with protocol VNC, that port and the password. The ports are published on
the VM's loopback only; do not open them to the Internet (VNC's password is eight characters and the
traffic is not encrypted).

From the VM's shell:

```sh
docker exec win11-1 python3 /opt/a1/vnc_host.py run notepad.exe      # start a program
docker exec win11-1 python3 /opt/a1/vnc_host.py open /data/file.txt  # open a file of the volume
docker exec win11-1 pocketnt cmd.exe /c ver                          # a console program, output here
docker exec win11-1 python3 /opt/a1/measure.py snapshot              # processes, memory, disk
docker stop win11-1                                                  # Windows shuts down first
```

The volume's folder is drive `Z:\data` in Windows; `C:` is `/data/rootfs`.

## Settings

`A1_PROFILE=a1` (the default) sets the values in the middle column; `A1_PROFILE=upstream` leaves
the kernel as it comes, in upstream's own window inside an X server. A variable that you set always wins.
The figures behind each choice are in [docs/oci-a1.md](docs/oci-a1.md).

| Variable | `a1` | `upstream` | What it does |
| --- | --- | --- | --- |
| `A1_VIEWER` | `direct` | `x11` | `direct`: `vnc_host.py` is the screen and the VNC server. `x11`: upstream's `pocketnt-desktop` in Xvnc with openbox. Dragging a window: 60 % of a core against 155 %. `x11` needs the image [`-full`](#two-images). |
| `A1_FPS` | `30` | `60` | Frames a second that Windows composes and viewers get (`POCKETNT_HZ`). 60 costs half as much processor time again for 35 frames a second. |
| `A1_RENDERER` | `warp` | `lavapipe` | Direct3D without a GPU: Microsoft's WARP, or Mesa's lavapipe through upstream's Vulkan path. `lavapipe` needs the image [`-full`](#two-images). |
| `A1_RENDER_THREADS` | `2` | `0` | lavapipe's threads (`0`: one for each processor). |
| `A1_WALLPAPER` | `none` | `keep` | `none`: a black desktop. A window dragged over the picture sends twice the bytes. |
| `A1_IDLE_HIDE` | `1` | `0` | `direct`: Windows is told that its screen is hidden while no viewer is connected, and composes nothing. |
| `A1_KSM` | `1` | unset | Lets the host merge this container's identical memory pages (only while the host runs KSM, see below). |
| `A1_RESOLUTION` | `1280x800` | `1280x800` | The screen until a viewer asks for another size (Guacamole and noVNC with `resize=remote` do). |
| `A1_SCALE` | `auto` | `100` | `direct`: the size of text and icons in per cent, 100 to 300. `auto` is 100, and a viewer that asks for more than 2000 pixels of width (a HiDPI display asking for every device pixel) gets half each way and scales it up: 28 frames a second against 20 for the full size at 200 %. |
| `A1_VIEWER_RESIZE` | `1` | `1` | `direct`: `0` keeps `A1_RESOLUTION` whatever a viewer asks for. |
| `A1_MAX_PIXELS` | `2304000` | | `direct`: the most pixels a viewer's request may make the screen (1920x1200). Raise it together with `A1_SCALE=200` for a sharp HiDPI picture. |
| `A1_VNC_ZLIB` | `1` | | `direct`: compression level 1 to 9, or `rle`. 1 is done by zlib-ng (its level 2), for 45 to 70 % of zlib's processor time and fewer bytes. |
| `A1_VNC_PASSWORD` | none | none | VNC asks for it. Without one, anybody who reaches the port is in. |
| `A1_VNC_COPY` | `1` | | `direct`: a piece of the picture that only moved (a dragged window, a scrolled page) is copied by the viewer. `0`: it is sent again. |
| `A1_WEB_ORIGINS` | none | | `direct`, without a password: a page of another site does not get the screen. Behind a proxy that changes the `Host` header, the name under which you open the page; `*` lets every page in. |
| `A1_SERVICES_OFF` | none | none | Windows services that never start, by name (`POCKETNT_SERVICES`). |
| `A1_LEGACY` | `0` | `0` | `1`: programs for MS-DOS and 16-bit Windows start in emulators that are downloaded for it. See [Old programs](#old-programs). |
| `ACCEPT_VCREDIST_LICENSE` | | | `yes`, with `A1_LEGACY=1`: Microsoft's Visual C++ runtime for x86 is downloaded and installed, under Microsoft's terms. |
| `A1_RESIZE` | `scale` | `scale` | noVNC: `scale` the picture, or `remote`: Windows takes the size of the browser's window. |
| `A1_EDGE` | `1` | `1` | Microsoft Edge is installed with Windows (1.1 GB). Only at installation. |
| `A1_LANGUAGE` | `en` | `en` | The language of Windows that is downloaded. Only at installation. |
| `ACCEPT_MICROSOFT_LICENSE` | | | `yes`: see the note at the top. Needed once, for the download. |

Upstream's own variables (`POCKETNT_*`, in its [docs/linux.md](docs/linux.md)) pass through.

Container limits that were measured with: `--cpus 2 --cpu-shares 16 --memory 4g`. A bare desktop holds
0.12 GB of anonymous memory, with Edge and four other programs open 0.46 GB, so the memory limit is
room for what you run and for file cache, not a need (a smaller limit was not tried).

### Two images

| Tag | Holds | Download, arm64 / amd64 | `docker images`, arm64 |
| --- | --- | --- | --- |
| `latest` | all that the `a1` profile uses | 72 / 74 MB | 0.32 GB |
| `latest-full` | also the X server with upstream's window (`A1_VIEWER=x11`), Mesa's lavapipe (`A1_RENDERER=lavapipe`) and ImageMagick | 252 / 253 MB | 1.09 GB |

`A1_PROFILE=upstream` takes both of these and so needs `latest-full`. Asked for one of them, the smaller image says which one has it
and ends; it does not go on with something else. The volume is the same for both: change the image's name and start again. Every
other tag has its `-full` too, and `docker build --target full .` builds it. `vnc_host.py shot FILE.png` writes the screen as a PNG
in either one.

## Old programs

Windows 11 runs no program for MS-DOS and none for 16-bit Windows (Windows 3.x): Microsoft's part for that, NTVDM, only ever was in
32-bit Windows for x86. With `-e A1_LEGACY=1` such a program starts all the same, from Explorer, `cmd` or another program, in an
emulator:

| Program | Starts in | From | License |
| --- | --- | --- | --- |
| 16-bit Windows (`NE`) | [otvdm (winevdm)](https://github.com/otya128/winevdm) 0.9.0, a 32-bit program | its release on GitHub | GPL-2.0 |
| MS-DOS (`MZ`, `.com`) | [DOSBox-X](https://github.com/joncampbell123/dosbox-x) 2026.12.01, for ARM64 or x64 | its release on GitHub | GPL-2.0 |

Off by default. At the first start with the setting, the entrypoint downloads both from their authors' release pages (45 MB), checks
each against a SHA-256 that is written in `docker/entrypoint.sh`, and unpacks them into `C:\legacy`; neither is in the image or in this
repository. otvdm needs Microsoft's Visual C++ runtime for x86, which Windows 11 does not bring: it is downloaded from Microsoft's
server (14 MB) and installed by its own installer, but only when you also set `ACCEPT_VCREDIST_LICENSE=yes`, which says that
you accept [Microsoft's license terms for it](https://visualstudio.microsoft.com/license-terms/vs2022-cruntime/); without it programs
for MS-DOS start and programs for 16-bit Windows do not. PocketNT's kernel then starts the
emulator in place of the old program (`POCKETNT_WIN16` and `POCKETNT_DOS`, which the entrypoint sets; a value of your own for either
names another emulator: its full path and first arguments).

What to expect: it is an emulator inside Windows, on ARM64 the 16-bit one is itself translated from x86 by Windows, so these programs
are slow by today's measure and fast by theirs. A program for MS-DOS gets a DOSBox-X window of its own, with its folder as drive C:,
and does not get the arguments it was started with; its output does not come back to the `cmd` window that started it. Without
`A1_LEGACY=1` at a later start the emulators stay in `C:\legacy` and are not used.

## Several machines

One container is one Windows machine for one person. More of them can share nearly everything:

```sh
# 1. Install once, as above, into the volume win11-base. Install what every machine shall have.
docker stop win11-1 && docker rm win11-1

# 2. Make machines on top of it. Each is a Docker volume: an overlay whose lower layer is the base.
scripts/a1-machines.sh add win11-base win11-1
scripts/a1-machines.sh add win11-base win11-2
scripts/a1-machines.sh add win11-base win11-3

# 3. One container for each, with its own ports and password.
docker compose -f docker-compose.machines.yml up -d
```

| | |
| --- | --- |
| Shared by all machines | Windows itself and what was installed in the base: 7.6 GB on disk once, and once in the host's file cache |
| A machine's own | what it writes: registry, the user's folder, programs installed later. About 0.3 GB after its first start |
| Identity | each machine gets a `MachineGuid` and a serial number of drive `C:` of its own at its first start. The computer's name is `POCKETNT` in all of them (the kernel sets it), and so is the user's name |
| Memory | see [docs/oci-a1.md](docs/oci-a1.md): an idle desktop is about 0.15 GB of memory that nothing else can use |
| Not kept apart | nothing inside one machine: one person for each container. Between containers it is Docker's isolation |

Once machines exist, no container may mount the base volume itself (the script refuses while one
runs): to change the base, remove the machines first. `scripts/a1-machines.sh ls` shows what each
machine wrote, `rm NAME` removes one.

Two switches are the host's, for when memory gets short, and are never touched from a container:

```sh
sudo scripts/a1-host-memory.sh on zram      # compressed swap in RAM
sudo scripts/a1-host-memory.sh park win11-3   # put an idle machine away now
sudo scripts/a1-host-memory.sh on ksm       # merge identical pages of containers with A1_KSM=1
sudo scripts/a1-host-memory.sh status | off | install
```

Measured with three machines that each had Notepad, Explorer and Edge open (0.36 GB of anonymous
memory each): KSM took 57 to 88 MB from each, a fifth, for a `ksmd` that used 1 to 33 % of a core
depending on its pace; `park` put a machine's 0.3 GB into 0.07 GB of compressed swap in 3 to 4
seconds, and the first program started in it afterwards came up in 0.8 to 1.5 s, not 0.4 s. For a
handful of machines on an A1 neither is worth switching on: four machines in use are under 2 GB of
the 24, and the four cores run out first. Both are for hosts with a dozen machines or more and
memory short, and parking the idle ones is the cheaper of the two ([docs/oci-a1.md](docs/oci-a1.md)).

KSM lets one container learn, by timing, whether another holds a page with given contents: do not run
it between people who must not learn about each other.

## Limits

- **No GPU.** Direct3D is computed on the processor. Desktop programs and a browser are usable; games
  and video are not what this is for.
- **No sound** reaches the viewer, and there is **no RDP**: what runs is not Windows' kernel but single
  programs on a user-mode kernel, whose screen this repository serves as VNC. Windows' Remote Desktop
  service is in the files and does not start.
- Several viewers of one machine that ask for different screen sizes: the last request is the screen for all.
- **One desktop for each container.** Two viewers of one machine see and steer the same screen.
- Windows reports the **host's** 4 processors and 24 GB whatever the container's limits are.
- `x11` viewer only: `pocketnt-desktop` was seen to hang at its start three times in about twenty,
  each time right after a console command had run. The entrypoint waits for that command's processes
  to end and starts the window again if no Windows process appears within 45 seconds. The cause was not found.
- What the kernel cannot run yet is in upstream's [docs/roadmap.md](docs/roadmap.md) and
  [docs/programs.md](docs/programs.md).

## Troubleshooting

| What you see | What to do |
| --- | --- |
| `No Windows is installed in /data/rootfs` | Set `ACCEPT_MICROSOFT_LICENSE=yes` after reading the note at the top. |
| `kernel.yama.ptrace_scope is 2` or `3` | The kernel needs 0 or 1 on the host: `sudo sysctl kernel.yama.ptrace_scope=1`. Ubuntu's default is 1. |
| `memory pages of 16384 bytes` (or 65536) | Windows needs 4 KB pages. Oracle's Ubuntu images have them; some arm64 kernels do not. |
| `/data is not writable` | Use a named volume. The container runs as user 1000. |
| The download stops | Start the container again; it goes on. 15 GB must be free. |
| A black screen with a taskbar | That is the desktop: `A1_WALLPAPER=keep` brings the picture back. |
| The browser page says it cannot connect | `docker logs` must show `browser: ...`; the tunnel must forward the port you published. |
| The same, and `docker logs` says `a page of ... asked for the screen and was refused` | A proxy in front changes the `Host` header: set `A1_WEB_ORIGINS` to the name you open, or `A1_VNC_PASSWORD`. |
| A console program started with `vnc_host.py raw` has no window | Use `run`, which starts it as the Start menu does. |
| Everything is slow | `docker exec NAME python3 /opt/a1/measure.py idle 20` shows which process takes the time, and how often the container's CPU limit held it back. |

Logs: `docker logs`, and `/data/state/pocketnt/kernel.log` in the volume.

## On x64

The image is also published for linux/amd64, where x64 and 32-bit programs run directly and no
translator is involved. The entrypoint, the VNC host, the settings and the scripts are the same files
and have nothing in them that depends on the processor; upstream's `setup.sh` fetches Windows 11 for
x64 there. **Nothing in this repository was measured on x64**: every number is from the A1, and the
defaults are the A1's. What the workflow checks for x64 without a copy of Windows: the image builds
from source, holds no Windows file, the programs start and say their version, the VNC host loads, and
the entrypoint stops where it should when no Windows is installed. Upstream tests its x64 build on
GitHub's runners with Mesa's software driver; a GPU in a container is not something this image sets up.

## Building

GitHub Actions builds everything ([.github/workflows/docker.yml](.github/workflows/docker.yml)), for
each processor on a runner of that processor, about 11 minutes in all:

| Built from the source in this repository | With |
| --- | --- |
| `pocketnt`, `pntsetup` (the kernel and the installer) | CMake and the Android NDK, as static programs, the way upstream builds them |
| `pntshell.exe` and the drivers that go into Windows (`pnt*.dll`) | zig, and llvm-mingw for the ARM64EC ones |
| `pocketnt-desktop`, `pntgpu`, `pntvk` | `linux/build_desktop.sh`, in an Ubuntu 22.04 container |

| Downloaded while building | From | Pinned |
| --- | --- | --- |
| SDL 3, Vulkan-Headers, `stb_truetype.h` | their GitHub repositories | SHA-256, in upstream's script |
| zlib-ng 2, python-zlib-ng 1.1.0 (zlib and PSF-2.0; its licences are in the image) | pypi.org/project/zlib-ng | SHA-256, in the Dockerfile |
| llvm-mingw 20261215 | github.com/mstorsjo/llvm-mingw | SHA-256 |
| zig 0.17.0 | PyPI (`ziglang`) | version |
| noVNC 1.7.0 (MPL-2.0 and others; its licences are in `/usr/share/novnc` in the image) | github.com/novnc/noVNC | SHA-256, in the Dockerfile |
| Android NDK 29.0.14206865 | Google, through `sdkmanager` | version |
| Ubuntu packages, the base image `ubuntu:24.04`, GitHub's actions | Ubuntu, Docker Hub, GitHub | by name or tag |

Nothing of Microsoft's is downloaded while building, and the workflow fails if a Windows file is found
in an image. Against upstream's published archive of 0.6.0 for ARM64, the archive built here has the
same 35 files; 28 are identical byte for byte (among them `pntshell.exe`, 15 of the 18 drivers, `pntgpu`
and `pntvk`), and 7 have the same or nearly the same size and other bytes (`pocketnt`, `pntsetup`,
`pocketnt-desktop`, the three ARM64EC drivers and the checksum file made from them). Why those differ
was not looked into; builds of this kind carry paths and times. It shows that the build is the same
recipe, not that the two are the same program.

A manual run of the workflow with *prebuilt* takes upstream's published archives instead, whose version
and SHA-256 for each processor are pinned in the [Dockerfile](Dockerfile).

### Keeping up with upstream

1. Merge upstream's `main` into this repository's `main`. Only `README.md` is changed in both; keep this one.
2. Upstream's workflows come back switched off as they were; check with `gh workflow list --all`.
3. The push builds the image from the merged source. Try it on a test machine (`scripts/a1-machines.sh add`,
   then what is under [What was seen working](#what-was-seen-working)) before a machine in use is moved to it:
   `vnc_host.py` speaks the kernel's protocol for its display (`kernel/src/win32k/host.cpp`), which upstream may change.
4. Set `POCKETNT_VERSION` and the two checksums in the `Dockerfile` to upstream's matching release, for the prebuilt way.

A machine that starts on a newer image gets the new drivers written into its own layer by upstream's
`setup.sh --update`, which the entrypoint runs when the versions differ.

## License

[GPL-3.0](LICENSE), as upstream. Upstream's source is kept here unchanged, and the image is built
from it. What this repository adds, and so what is changed:
the files under `docker/`, `scripts/a1-*.sh`, the compose files, the `Dockerfile`, the workflow
`docker.yml`, this README and `docs/oci-a1.md`, all under the same license; upstream's README was
replaced by this one and its workflows are switched off here. `scripts/a1-host-memory.sh` comes from
[iDroid-OCI-A1](https://github.com/ptrinh/iDroid-OCI-A1), the same kind of project for iOS and macOS.

Win11-OCI-A1 is not a Microsoft product and is not affiliated with or endorsed by Microsoft or Oracle.
Windows and Windows 11 are trademarks of Microsoft; the name here only says what the programs are
written for. No file of Windows is shipped in this repository or in the image: you need your own
license for Windows 11, and Microsoft's license terms apply to the copy that is downloaded from
Microsoft. Oracle Cloud and Ampere are trademarks of their owners. The license covers the code here
only: Windows and the programs you run have their own.
