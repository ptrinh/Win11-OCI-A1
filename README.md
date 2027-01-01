# Win11-OCI-A1

**Windows 11 ARM64 programs in Docker on an Oracle Cloud "Always Free" Ampere A1 VM (arm64, 4 cores,
24 GB, no KVM, no GPU, no screen), used from a browser or a VNC viewer.**

There is no virtual machine: unmodified Windows programs and Microsoft's own DLLs run in ordinary
Linux processes on a user-mode NT kernel, so no KVM is needed and ARM64 code runs directly on the A1's
cores. That kernel is not ours: see [Based on](#based-on). This repository adds what a rented server
needs around it:

- a **Docker image** (`ghcr.io/ptrinh/win11-oci-a1`, linux/arm64) that holds the kernel's unchanged
  Linux release and **no file of Windows**;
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

On an A1 (4 Neoverse-N1 cores, 24 GB, Ubuntu, kernel 7.0, Docker 29) on 2027-01-01, upstream release 0.5.7,
Windows 11 Pro 26H2 (build 26300.10251), in a container limited to 2 cores, while the VM did other work:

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
| `docker stop` | Windows shuts down, 15 s |
| Sound, a GPU, RDP, USB, printing | not there: see [Limits](#limits) |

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
| `A1_VIEWER` | `direct` | `x11` | `direct`: `vnc_host.py` is the screen and the VNC server. `x11`: upstream's `pocketnt-desktop` in Xvnc with openbox. Dragging a window: 60 % of a core against 155 %. |
| `A1_FPS` | `30` | `60` | Frames a second that Windows composes and viewers get (`POCKETNT_HZ`). 60 costs half as much processor time again for 35 frames a second. |
| `A1_RENDERER` | `warp` | `lavapipe` | Direct3D without a GPU: Microsoft's WARP, or Mesa's lavapipe through upstream's Vulkan path. |
| `A1_RENDER_THREADS` | `2` | `0` | lavapipe's threads (`0`: one for each processor). |
| `A1_WALLPAPER` | `none` | `keep` | `none`: a black desktop. A window dragged over the picture sends twice the bytes. |
| `A1_IDLE_HIDE` | `1` | `0` | `direct`: Windows is told that its screen is hidden while no viewer is connected, and composes nothing. |
| `A1_KSM` | `1` | unset | Lets the host merge this container's identical memory pages (only while the host runs KSM, see below). |
| `A1_RESOLUTION` | `1280x800` | `1280x800` | The screen. A viewer that asks for another size gets it (Guacamole and noVNC with `resize=remote` do). |
| `A1_VNC_ZLIB` | `1` | | `direct`: compression level 1 to 9, or `rle`. |
| `A1_VNC_PASSWORD` | none | none | VNC asks for it. Without one, anybody who reaches the port is in. |
| `A1_SERVICES_OFF` | none | none | Windows services that never start, by name (`POCKETNT_SERVICES`). |
| `A1_RESIZE` | `scale` | `scale` | noVNC: `scale` the picture, or `remote`: Windows takes the size of the browser's window. |
| `A1_EDGE` | `1` | `1` | Microsoft Edge is installed with Windows (1.1 GB). Only at installation. |
| `A1_LANGUAGE` | `en` | `en` | The language of Windows that is downloaded. Only at installation. |
| `ACCEPT_MICROSOFT_LICENSE` | | | `yes`: see the note at the top. Needed once, for the download. |

Upstream's own variables (`POCKETNT_*`, in its [docs/linux.md](docs/linux.md)) pass through.

Container limits that were measured with: `--cpus 2 --cpu-shares 16 --memory 4g`. A bare desktop holds
0.12 GB of anonymous memory, with Edge and four other programs open 0.46 GB, so the memory limit is
room for what you run and for file cache, not a need (a smaller limit was not tried).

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

KSM lets one container learn, by timing, whether another holds a page with given contents: do not run
it between people who must not learn about each other.

## Limits

- **No GPU.** Direct3D is computed on the processor. Desktop programs and a browser are usable; games
  and video are not what this is for.
- **No sound** reaches the viewer, and there is **no RDP**: what runs is not Windows' kernel with its
  Remote Desktop service but single programs on a user-mode kernel, whose screen this fork serves as VNC.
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
| A console program started with `vnc_host.py raw` has no window | Use `run`, which starts it as the Start menu does. |
| Everything is slow | `docker exec NAME python3 /opt/a1/measure.py idle 20` shows which process takes the time, and how often the container's CPU limit held it back. |

Logs: `docker logs`, and `/data/state/pocketnt/kernel.log` in the volume.

## Building

The image is built by GitHub Actions on an arm64 runner ([.github/workflows/docker.yml](.github/workflows/docker.yml))
from upstream's published Linux archive, whose checksum is pinned in the [Dockerfile](Dockerfile); the
workflow fails if a file of Windows is found in the image. Upstream's source is kept in this repository
unchanged, and upstream's own workflows are switched off in the fork.

## License

[GPL-3.0](LICENSE), as upstream. The image carries upstream's release 0.5.7 as published, byte for
byte, and upstream's source is kept here unchanged. What this repository adds, and so what is changed:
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
