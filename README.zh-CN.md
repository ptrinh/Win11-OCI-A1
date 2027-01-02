# Win11-OCI-A1

[English](README.md) · [Tiếng Việt](README.vi.md) · **简体中文**

![浏览器标签页中的 Apache Guacamole 显示着 A1 上的 Windows 桌面：ArtCraft Launcher 及其应用列表，后面开着 PdfCraft](docs/images/guacamole-artcraft.png)

*在网页浏览器中通过 [Apache Guacamole](https://guacamole.apache.org/) 操控，它连接到容器的 VNC 端口。
在 A1 上，没有 GPU：ArtCraft Launcher 和 PdfCraft，都是 x64 程序。*

**在 Oracle Cloud “Always Free” Ampere A1 虚拟机（arm64，4 核，24 GB，无 KVM，无 GPU，无屏幕）上的 Docker 里运行
Windows 11 ARM64 程序，通过浏览器或 VNC 查看器使用**。

这里没有虚拟机：未经修改的 Windows 程序和 Microsoft 自己的 DLL 运行在普通的 Linux 进程里，
底下是一个用户态 NT 内核，所以不需要 KVM，ARM64 代码直接在 A1 的核心上执行。
这个内核不是我们的：见[基于](#基于)。本仓库在它周围补上一台租来的服务器所需要的东西：

- 一个 **Docker 镜像**（`ghcr.io/ptrinh/win11-oci-a1`，linux/arm64 和 linux/amd64），里面是内核层，
  由保存在本仓库中、未经改动的源码构建，并且**不含任何 Windows 文件**；
- 一块**给没有屏幕的机器用的显示器**：`docker/vnc_host.py` 在同一个进程里既是内核的屏幕又是 VNC 服务器，
  并为浏览器配了 noVNC。它取代了 X 服务器加上游的窗口，拖动窗口时只花三分之一的处理器时间；
- **根据在 A1 上的实测选定的设置**（[docs/oci-a1.md](docs/oci-a1.md)），每一项都是一个环境变量；
- **由一份已安装的 Windows 得到多台机器**（每人一个容器），以及它们能够共享的内存和磁盘。

## 基于

**[PocketNT](https://github.com/everettjf/PocketNT)**，作者 [everettjf](https://github.com/everettjf)
及其贡献者，以 [GPL-3.0](LICENSE) 授权，并对其名称和图标附有[附加条款](ADDITIONAL-TERMS.md)。
Win11-OCI-A1 是它针对一类计算机的 fork，也是 GPL 意义上的修改版本：改动的内容列在[许可证](#许可证)一节。
它不是 PocketNT，也不是 PocketNT 的某个版本，PocketNT 的作者既没有制作、也没有检查、也不支持本仓库。
手机、带 GPU 的 PC 和 Mac，以及有关内核本身的一切，请去上游及其
[文档](https://github.com/everettjf/PocketNT/tree/main/docs)；上游的文档原样保存在
[docs/](docs/) 中，而本镜像或这些脚本的问题应提到本仓库的 issues，不要提到上游。

> **Windows 属于 Microsoft**。本仓库和镜像都不包含 Windows。首次启动时，上游自己的 `setup.sh`
> 从 Microsoft 的服务器下载 ARM64 版 Windows 11，而且只有在你设置了
> `ACCEPT_MICROSOFT_LICENSE=yes` 之后才会下载，这表示**你拥有 Windows 11 的许可证并接受 Microsoft
> 的许可条款**。这些条款是否涵盖你的用法（租用的服务器、由一份副本得到多台机器）需要你自己核实；
> 上游在 [docs/windows-image.md](docs/windows-image.md) 中也是这样说的。
> 不会有人登录 Microsoft 账户，任何地方都不会输入产品密钥。

> **不是沙箱**。这个内核不执行 Windows 的安全边界：每个程序都以其所在机器的管理员身份运行，
> 拥有容器用户的权限。只运行你信任的程序，把端口留在环回地址上，并给每个人一个单独的容器。

## 实测可用的部分

在一台 A1（4 个 Neoverse-N1 核心，24 GB，Ubuntu，内核 7.0，Docker 29）上，2027-01-01，上游 0.5.7 版
（最后几行用 0.6.0 又试了一遍），Windows 11 Pro 26H2（build 26300.10251），容器限制为 2 核，同时虚拟机还在做别的工作：

| | |
| --- | --- |
| Docker 默认的 seccomp 配置，无特权，无设备，不改动宿主机的任何设置 | 可用 |
| 由上游的 `setup.sh` 下载并安装 Windows | 6.4 GB 约一分钟下完，整个安装约 5 分钟，之后占用 7.6 GB |
| 桌面、任务栏、开始菜单 | 可用 |
| File Explorer、Notepad（打字，用 Shift 输入符号） | 可用 |
| 窗口中的 Command Prompt 和 PowerShell 5.1 | 可用（PowerShell 要 20 到 40 秒才出现第一个提示符） |
| Task Manager、Registry Editor | 可用 |
| Microsoft Edge 158，一个 HTTPS 页面 | 可用，软件渲染 |
| 网络：通过 HTTPS 的 `curl.exe`、`ping` | 可用 |
| 安装一个 MSI（7-Zip 24.09 x64，`msiexec /qn`） | 可用，28 秒 |
| 通过 Prism 运行的 x64 程序（7-Zip 的基准测试） | 可用，速度为 ARM64 版的 60 到 80 % |
| ARM64 程序（7-Zip 的基准测试）与 Linux 上的同一程序相比 | 速度相同，差别在一台繁忙虚拟机的噪声之内 |
| 浏览器（noVNC 页面和 WebSocket）、VNC 查看器、Apache Guacamole（VNC） | 可用 |
| `docker stop` | Windows 关机，15 到 21 秒（请给它 `--stop-timeout 30`） |
| 用 0.6.0 再做一遍，分别用上游的发布版和在这里从源码构建的版本：桌面、Explorer、打字、Edge、MSI、7-Zip、查看器调整大小 | 可用，内存和速度在噪声范围内相同 |
| Windows 自带的 Remote Desktop 服务器（`sc start TermService`） | 启动不了；3389 上没有任何监听 |
| 声音、GPU、USB、打印 | 没有：见[限制](#限制) |

这只是在一台虚拟机上每项各跑一次，不是测试套件。上游测试的内容见
[docs/programs.md](docs/programs.md)。

## 开始

虚拟机需要 Docker 和 15 GB 空闲磁盘（其中 7.6 GB 会一直占用）。宿主机上不安装任何东西。

```sh
docker run -d --name win11-1 --init --cpus 2 --cpu-shares 16 --memory 4g --stop-timeout 30 \
  -e ACCEPT_MICROSOFT_LICENSE=yes \
  -e A1_VNC_PASSWORD='choose one' \
  -v win11-base:/data \
  -p 127.0.0.1:8098:8080 -p 127.0.0.1:5908:5900 \
  ghcr.io/ptrinh/win11-oci-a1:latest
docker logs -f win11-1      # the download and the installation, then "browser: ..."
```

或者 `ACCEPT_MICROSOFT_LICENSE=yes docker compose -f docker-compose.oci-a1.yml up -d`。
设置这个变量之前，请先阅读上面关于 Microsoft 许可证的说明。

然后，在你自己的电脑上：

```sh
ssh -L 8098:127.0.0.1:8098 -L 5908:127.0.0.1:5908 your-vm
```

再用浏览器打开 <http://127.0.0.1:8098/>，或者让 VNC 查看器连接 `127.0.0.1:5908`。在 Apache
Guacamole 里，它是一个协议为 VNC、使用该端口和该密码的连接。这些端口只发布在虚拟机的环回地址上；
不要把它们开放到互联网（VNC 的密码只有八个字符，流量也没有加密）。

在虚拟机的 shell 里：

```sh
docker exec win11-1 python3 /opt/a1/vnc_host.py run notepad.exe      # start a program
docker exec win11-1 python3 /opt/a1/vnc_host.py open /data/file.txt  # open a file of the volume
docker exec win11-1 pocketnt cmd.exe /c ver                          # a console program, output here
docker exec win11-1 python3 /opt/a1/measure.py snapshot              # processes, memory, disk
docker stop win11-1                                                  # Windows shuts down first
```

卷的目录在 Windows 里是 `Z:\data` 盘；`C:` 是 `/data/rootfs`。

## 设置

`A1_PROFILE=a1`（默认）采用中间一列的值；`A1_PROFILE=upstream` 则让内核保持原样，
运行在 X 服务器里上游自己的窗口中。你自己设置的变量总是优先。
每项选择背后的数据见 [docs/oci-a1.md](docs/oci-a1.md)。

| 变量 | `a1` | `upstream` | 作用 |
| --- | --- | --- | --- |
| `A1_VIEWER` | `direct` | `x11` | `direct`：`vnc_host.py` 就是屏幕和 VNC 服务器。`x11`：上游的 `pocketnt-desktop` 运行在带 openbox 的 Xvnc 里。拖动窗口：占一个核心的 60 %，对比 155 %。`x11` 需要 [`-full`](#两个镜像) 镜像。 |
| `A1_FPS` | `30` | `60` | Windows 每秒合成、查看器每秒收到的帧数（`POCKETNT_HZ`）。60 要多花一半的处理器时间，换来每秒 35 帧。 |
| `A1_RENDERER` | `warp` | `lavapipe` | 没有 GPU 时的 Direct3D：Microsoft 的 WARP，或者经由上游 Vulkan 路径的 Mesa lavapipe。`lavapipe` 需要 [`-full`](#两个镜像) 镜像。 |
| `A1_RENDER_THREADS` | `2` | `0` | lavapipe 的线程数（`0`：每个处理器一个）。 |
| `A1_WALLPAPER` | `none` | `keep` | `none`：黑色桌面。窗口拖过壁纸图片时发送的字节数是两倍。 |
| `A1_IDLE_HIDE` | `1` | `0` | `direct`：没有查看器连接时，告诉 Windows 它的屏幕被隐藏了，它就什么都不合成。 |
| `A1_KSM` | `1` | 未设置 | 允许宿主机合并这个容器中内容相同的内存页（仅当宿主机运行 KSM 时，见下文）。 |
| `A1_RESOLUTION` | `1280x800` | `1280x800` | 查看器请求其他尺寸之前的屏幕大小（Guacamole 和带 `resize=remote` 的 noVNC 会请求）。 |
| `A1_SCALE` | `auto` | `100` | `direct`：文字和图标的大小，以百分比计，100 到 300。`auto` 是 100，而请求宽度超过 2000 像素的查看器（要求每个设备像素的 HiDPI 显示器）得到长宽各一半的画面并自行放大：每秒 28 帧，对比 200 % 下完整尺寸的 20 帧。 |
| `A1_VIEWER_RESIZE` | `1` | `1` | `direct`：`0` 表示无论查看器请求什么都保持 `A1_RESOLUTION`。 |
| `A1_MAX_PIXELS` | `2304000` | | `direct`：查看器的请求最多能让屏幕达到的像素数（1920x1200）。想要清晰的 HiDPI 画面，就把它和 `A1_SCALE=200` 一起调高。 |
| `A1_VNC_ZLIB` | `1` | | `direct`：压缩级别 1 到 9，或 `rle`。级别 1 由 zlib-ng 完成（它的级别 2），处理器时间为 zlib 的 45 % 到 70 %，字节也更少。 |
| `A1_VNC_PASSWORD` | 无 | 无 | VNC 会要求输入它。不设的话，任何能连到端口的人都能进来。 |
| `A1_VNC_COPY` | `1` | | `direct`：画面中只是移动了位置的部分（拖动的窗口、滚动的页面）由查看器自己复制。`0`：重新发送。 |
| `A1_WEB_ORIGINS` | 无 | | `direct` 且没有密码时：别的网站的页面拿不到屏幕。如果前面的代理会改 `Host` 头，就填你打开页面所用的名称；`*` 允许所有页面。 |
| `A1_SERVICES_OFF` | 无 | 无 | 永不启动的 Windows 服务，按名称指定（`POCKETNT_SERVICES`）。 |
| `A1_LEGACY` | `0` | `0` | `1`：MS-DOS 和 16 位 Windows 的程序在为此下载的模拟器中启动。见[老程序](#老程序)。 |
| `ACCEPT_VCREDIST_LICENSE` | | | `yes`，与 `A1_LEGACY=1` 一起：按 Microsoft 的条款下载并安装 Microsoft 的 x86 版 Visual C++ 运行库。 |
| `A1_RESIZE` | `scale` | `scale` | noVNC：`scale` 缩放画面，或 `remote`：Windows 采用浏览器窗口的大小。 |
| `A1_EDGE` | `1` | `1` | Microsoft Edge 随 Windows 一起安装（1.1 GB）。仅在安装时有效。 |
| `A1_LANGUAGE` | `en` | `en` | 所下载的 Windows 的语言。仅在安装时有效。 |
| `ACCEPT_MICROSOFT_LICENSE` | | | `yes`：见页首的说明。只需要一次，用于下载。 |

上游自己的变量（`POCKETNT_*`，见它的 [docs/linux.md](docs/linux.md)）会原样传递进去。

测量时使用的容器限制：`--cpus 2 --cpu-shares 16 --memory 4g`。一个空桌面占用
0.12 GB 匿名内存，打开 Edge 和另外四个程序时是 0.46 GB，所以内存限制是留给你运行的程序和文件缓存的空间，
而不是必需的量（没有试过更小的限制）。

### 两个镜像

| 标签 | 内容 | 下载量，arm64 / amd64 | `docker images`，arm64 |
| --- | --- | --- | --- |
| `latest` | `a1` 配置用到的全部内容 | 72 / 74 MB | 0.32 GB |
| `latest-full` | 另有带上游窗口的 X 服务器（`A1_VIEWER=x11`）、Mesa 的 lavapipe（`A1_RENDERER=lavapipe`）和 ImageMagick | 252 / 253 MB | 1.09 GB |

`A1_PROFILE=upstream` 两者都用，所以需要 `latest-full`。如果向小镜像要求其中之一，它会说明哪个镜像里有，然后退出；
不会自行换成别的方式。两个镜像可以用同一个卷：改掉镜像名再启动即可。其他标签也都有对应的 `-full`，
`docker build --target full .` 可以构建它。两个镜像里都可以用 `vnc_host.py shot FILE.png` 把屏幕存成 PNG。

## 老程序

Windows 11 既不运行 MS-DOS 程序，也不运行 16 位 Windows（Windows 3.x）程序：Microsoft 负责这件事的部分 NTVDM 只存在于 x86 的
32 位 Windows 中。加上 `-e A1_LEGACY=1` 后，这类程序仍然可以从 Explorer、`cmd` 或其他程序启动，运行在模拟器里：

| 程序 | 在其中启动 | 来源 | 许可证 |
| --- | --- | --- | --- |
| 16 位 Windows（`NE`） | [otvdm (winevdm)](https://github.com/otya128/winevdm) 0.9.0，一个 32 位程序 | 它在 GitHub 上的发布版 | GPL-2.0 |
| MS-DOS（`MZ`、`.com`） | [DOSBox-X](https://github.com/joncampbell123/dosbox-x) 2026.12.01，ARM64 或 x64 版 | 它在 GitHub 上的发布版 | GPL-2.0 |

默认关闭。第一次带此设置启动时，entrypoint 从作者的发布页下载两者（45 MB），分别用写在 `docker/entrypoint.sh` 里的 SHA-256
校验，然后解压到 `C:\legacy`；两者都不在镜像里，也不在本仓库里。otvdm 需要 Microsoft 的 x86 版 Visual C++ 运行库，而 Windows 11
不自带：它从 Microsoft 的服务器下载（14 MB），由它自己的安装程序安装，但仅当你同时设置 `ACCEPT_VCREDIST_LICENSE=yes` 时才会这样做，
这表示你接受 [Microsoft 针对它的许可条款](https://visualstudio.microsoft.com/license-terms/vs2022-cruntime/)；不设置的话，MS-DOS
程序可以启动，16 位 Windows 程序不能。之后 PocketNT 的内核用模拟器代替老程序启动（`POCKETNT_WIN16` 和 `POCKETNT_DOS`，由
entrypoint 设置；自行给其中之一赋值即指定另一个模拟器：它的完整路径和起始参数）。

可以期待什么：这是 Windows 里面的模拟器，在 ARM64 上 16 位模拟器本身还要由 Windows 从 x86 翻译，所以这些程序按今天的标准算慢，
按它们当年的标准算快。MS-DOS 程序有一个自己的 DOSBox-X 窗口，以它所在的文件夹作为 C: 盘，并且拿不到启动它时带的参数；它的输出
不会回到启动它的 `cmd` 窗口。之后某次启动不带 `A1_LEGACY=1` 时，模拟器仍留在 `C:\legacy` 中，但不会被使用。

## 多台机器

一个容器就是给一个人用的一台 Windows 机器。多台机器几乎可以共享一切：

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
| 所有机器共享 | Windows 本身以及装进 base 的东西：磁盘上只占一次 7.6 GB，宿主机的文件缓存里也只占一次 |
| 每台机器自己的 | 它写入的内容：注册表、用户文件夹、之后安装的程序。首次启动后约 0.3 GB |
| 身份 | 每台机器在首次启动时得到自己的 `MachineGuid` 和 `C:` 盘序列号。所有机器的计算机名都是 `POCKETNT`（由内核设置），用户名也都一样 |
| 内存 | 见 [docs/oci-a1.md](docs/oci-a1.md)：一个空闲桌面大约占 0.15 GB 别的东西无法使用的内存 |
| 不做隔离的 | 一台机器内部没有任何隔离：每个容器一个人。容器之间靠的是 Docker 的隔离 |

一旦有了机器，任何容器都不得挂载 base 卷本身（只要还有容器在运行，脚本就会拒绝）：
要修改 base，先删除这些机器。`scripts/a1-machines.sh ls` 显示每台机器写入了什么，`rm NAME` 删除一台。

有两个开关属于宿主机，在内存紧张时使用，绝不从容器里去动它们：

```sh
sudo scripts/a1-host-memory.sh on zram      # compressed swap in RAM
sudo scripts/a1-host-memory.sh park win11-3   # put an idle machine away now
sudo scripts/a1-host-memory.sh on ksm       # merge identical pages of containers with A1_KSM=1
sudo scripts/a1-host-memory.sh status | off | install
```

用三台机器测量，每台都开着 Notepad、Explorer 和 Edge（每台 0.36 GB 匿名内存）：
KSM 从每台机器省下 57 到 88 MB，即五分之一，代价是 `ksmd` 占用一个核心的 1 到 33 %，
视它的扫描速度而定；`park` 在 3 到 4 秒内把一台机器的 0.3 GB 放进 0.07 GB 的压缩交换区，
之后在这台机器里启动的第一个程序要 0.8 到 1.5 秒才出来，而不是 0.4 秒。对于一台 A1 上的
几台机器，两者都不值得打开：四台使用中的机器占不到 24 GB 里的 2 GB，先用完的是那四个核心。
两者都是给有十几台或更多机器而内存紧张的宿主机准备的，其中 park 空闲机器是代价较小的一种
（[docs/oci-a1.md](docs/oci-a1.md)）。

KSM 会让一个容器通过计时得知另一个容器是否持有某个给定内容的内存页：
不要在彼此不应了解对方的人之间运行它。

## 限制

- **没有 GPU**。Direct3D 在处理器上计算。桌面程序和浏览器可以用；游戏和视频不是这个项目的用途。
- **没有声音**传到查看器，也**没有 RDP**：运行的不是 Windows 的内核，而是用户态内核上的一个个程序，
  本仓库把这个内核的屏幕以 VNC 的形式提供出来。Windows 的 Remote Desktop 服务在文件里，但不会启动。
- 同一台机器的多个查看器请求不同的屏幕尺寸时：最后一个请求就是所有人的屏幕。
- **每个容器一个桌面**。同一台机器的两个查看器看到并操控的是同一个屏幕。
- 无论容器的限制是多少，Windows 报告的都是**宿主机**的 4 个处理器和 24 GB。
- 仅限 `x11` 查看器：曾见到 `pocketnt-desktop` 在启动时挂起，大约二十次里有三次，
  每次都紧接在一条控制台命令运行之后。entrypoint 会等待那条命令的进程结束，如果 45 秒内没有出现
  Windows 进程，就重新启动窗口。原因没有找到。
- 内核目前还不能运行的东西见上游的 [docs/roadmap.md](docs/roadmap.md) 和
  [docs/programs.md](docs/programs.md)。

## 故障排除

| 你看到的 | 该怎么做 |
| --- | --- |
| `No Windows is installed in /data/rootfs` | 阅读页首的说明后设置 `ACCEPT_MICROSOFT_LICENSE=yes`。 |
| `kernel.yama.ptrace_scope is 2` 或 `3` | 内核需要宿主机上的值为 0 或 1：`sudo sysctl kernel.yama.ptrace_scope=1`。Ubuntu 的默认值是 1。 |
| `memory pages of 16384 bytes`（或 65536） | Windows 需要 4 KB 的内存页。Oracle 的 Ubuntu 镜像是这样的；有些 arm64 内核不是。 |
| `/data is not writable` | 使用命名卷。容器以用户 1000 运行。 |
| 下载中断 | 重新启动容器；它会接着下载。必须有 15 GB 空闲空间。 |
| 黑屏加一条任务栏 | 那就是桌面：`A1_WALLPAPER=keep` 可以把壁纸找回来。 |
| 浏览器页面提示无法连接 | `docker logs` 必须显示 `browser: ...`；隧道必须转发你发布的那个端口。 |
| 同上，并且 `docker logs` 里有 `a page of ... asked for the screen and was refused` | 前面的代理改了 `Host` 头：把 `A1_WEB_ORIGINS` 设为你打开的名称，或设置 `A1_VNC_PASSWORD`。 |
| 用 `vnc_host.py raw` 启动的控制台程序没有窗口 | 改用 `run`，它像开始菜单那样启动程序。 |
| 一切都很慢 | `docker exec NAME python3 /opt/a1/measure.py idle 20` 会显示哪个进程占用了时间，以及容器的 CPU 限制有多少次拖住了它。 |

日志：`docker logs`，以及卷里的 `/data/state/pocketnt/kernel.log`。

## 在 x64 上

镜像也发布了 linux/amd64 版本，在那里 x64 和 32 位程序直接运行，不涉及任何转译器。
entrypoint、VNC host、各项设置和脚本都是同样的文件，其中没有任何依赖处理器的内容；
上游的 `setup.sh` 在那里获取的是 x64 版 Windows 11。**本仓库中没有任何数据是在 x64 上测得的**：
每个数字都来自 A1，默认值也是 A1 的。在没有 Windows 副本的情况下，工作流为 x64 检查的内容：
镜像能从源码构建、不含任何 Windows 文件、各程序能启动并报出自己的版本、VNC host 能加载，
以及没有安装 Windows 时 entrypoint 在该停的地方停下。上游在 GitHub 的 runner 上用 Mesa 的软件驱动测试它的
x64 构建；容器里的 GPU 不是这个镜像负责配置的东西。

## 构建

一切都由 GitHub Actions 构建（[.github/workflows/docker.yml](.github/workflows/docker.yml)），
每种处理器在该处理器的 runner 上构建，总共约 11 分钟：

| 由本仓库中的源码构建 | 使用 |
| --- | --- |
| `pocketnt`、`pntsetup`（内核和安装程序） | CMake 和 Android NDK，构建为静态程序，与上游的构建方式相同 |
| `pntshell.exe` 以及放进 Windows 的驱动（`pnt*.dll`） | zig，ARM64EC 的那些用 llvm-mingw |
| `pocketnt-desktop`、`pntgpu`、`pntvk` | `linux/build_desktop.sh`，在 Ubuntu 22.04 容器里 |

| 构建时下载 | 来源 | 固定方式 |
| --- | --- | --- |
| SDL 3、Vulkan-Headers、`stb_truetype.h` | 它们的 GitHub 仓库 | SHA-256，在上游的脚本里 |
| zlib-ng 2、python-zlib-ng 1.1.0（zlib 和 PSF-2.0 许可，随附于镜像中） | pypi.org/project/zlib-ng | SHA-256，在 Dockerfile 里 |
| llvm-mingw 20261215 | github.com/mstorsjo/llvm-mingw | SHA-256 |
| zig 0.17.0 | PyPI（`ziglang`） | 版本 |
| noVNC 1.7.0（MPL-2.0 等；许可证文件在镜像的 `/usr/share/novnc` 里） | github.com/novnc/noVNC | SHA-256，在 Dockerfile 里 |
| Android NDK 29.0.14206865 | Google，通过 `sdkmanager` | 版本 |
| Ubuntu 软件包、基础镜像 `ubuntu:24.04`、GitHub 的 action | Ubuntu、Docker Hub、GitHub | 按名称或标签 |

构建时不下载任何属于 Microsoft 的东西，如果在镜像里发现 Windows 文件，工作流就会失败。
与上游发布的 0.6.0 ARM64 归档相比，这里构建的归档有同样的 35 个文件；28 个逐字节相同
（其中有 `pntshell.exe`、18 个驱动中的 15 个、`pntgpu` 和 `pntvk`），另外 7 个大小相同或几乎相同而字节不同
（`pocketnt`、`pntsetup`、`pocketnt-desktop`、三个 ARM64EC 驱动，以及由它们生成的校验和文件）。
它们为什么不同没有去查；这类构建会带上路径和时间。这说明构建用的是同一套配方，并不说明两者是同一个程序。

手动运行工作流并选择 *prebuilt* 时，改用上游发布的归档，其版本和每种处理器的 SHA-256
固定在 [Dockerfile](Dockerfile) 里。

### 跟进上游

1. 把上游的 `main` 合并到本仓库的 `main`。只有 `README.md` 在两边都有改动；保留这一份。
2. 上游的工作流合并回来时仍像原先一样是关闭的；用 `gh workflow list --all` 检查。
3. 这次 push 会从合并后的源码构建镜像。先在一台测试机器上试用（`scripts/a1-machines.sh add`，
   然后是[实测可用的部分](#实测可用的部分)里的内容），再把使用中的机器迁移过去：
   `vnc_host.py` 使用的是内核的显示协议（`kernel/src/win32k/host.cpp`），上游可能会改动它。
4. 把 `Dockerfile` 里的 `POCKETNT_VERSION` 和两个校验和设为上游对应的发布版，供 prebuilt 方式使用。

在较新镜像上启动的机器，会由上游的 `setup.sh --update` 把新驱动写进它自己的层；
版本不同时 entrypoint 会运行这条命令。

## 许可证

[GPL-3.0](LICENSE)，与上游相同。上游的源码原样保存在这里，镜像由它构建。
本仓库添加的内容，也就是改动的内容：
`docker/` 下的文件、`scripts/a1-*.sh`、compose 文件、`Dockerfile`、工作流
`docker.yml`、本 README 和 `docs/oci-a1.md`，全部采用同一许可证；上游的 README 已被本 README 取代，
它的工作流在这里是关闭的。`scripts/a1-host-memory.sh` 来自
[iDroid-OCI-A1](https://github.com/ptrinh/iDroid-OCI-A1)，那是面向 iOS 和 macOS 的同类项目。

Win11-OCI-A1 不是 Microsoft 的产品，与 Microsoft 或 Oracle 没有关联，也未获得它们的认可。
Windows 和 Windows 11 是 Microsoft 的商标；这里的名称只说明这些程序是为什么系统编写的。
本仓库和镜像都不分发任何 Windows 文件：你需要自己的 Windows 11 许可证，
从 Microsoft 下载的那份副本适用 Microsoft 的许可条款。Oracle Cloud 和 Ampere 是其各自所有者的商标。
本许可证只涵盖这里的代码：Windows 和你运行的程序各有自己的许可证。
