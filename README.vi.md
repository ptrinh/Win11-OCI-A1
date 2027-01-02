# Win11-OCI-A1

[English](README.md) · **Tiếng Việt** · [简体中文](README.zh-CN.md)

![Một tab trình duyệt với Apache Guacamole hiển thị desktop Windows trên A1: ArtCraft Launcher với danh sách ứng dụng, PdfCraft mở phía sau](docs/images/guacamole-artcraft.png)

*Điều khiển từ trình duyệt web qua [Apache Guacamole](https://guacamole.apache.org/), kết nối tới cổng VNC của
container. Trên A1, không có GPU: ArtCraft Launcher và PdfCraft, các chương trình cho x64.*

**Chương trình Windows 11 ARM64 chạy trong Docker trên VM Ampere A1 "Always Free" của Oracle Cloud (arm64, 4 nhân,
24 GB, không KVM, không GPU, không màn hình), dùng qua trình duyệt hoặc trình xem VNC.**

Không có máy ảo nào: các chương trình Windows không chỉnh sửa và các DLL của chính Microsoft chạy trong những
tiến trình Linux bình thường, trên một nhân NT chạy ở user mode, nên không cần KVM và mã ARM64 chạy trực tiếp trên
các nhân của A1. Nhân đó không phải của chúng tôi: xem [Dựa trên](#dựa-trên). Repository này thêm những thứ mà một
máy chủ thuê cần có quanh nó:

- một **Docker image** (`ghcr.io/ptrinh/win11-oci-a1`, linux/arm64 và linux/amd64) chứa lớp nhân,
  được build từ mã nguồn giữ nguyên trong repository này, và **không chứa file nào của Windows**;
- một **màn hình cho máy không có màn hình**: `docker/vnc_host.py` vừa là màn hình của nhân vừa là VNC server
  trong cùng một tiến trình, kèm noVNC cho trình duyệt. Nó thay cho X server cộng với cửa sổ của upstream và chỉ tốn
  một phần ba thời gian xử lý khi kéo một cửa sổ;
- **các thiết lập được chọn từ số đo** trên một máy A1 ([docs/oci-a1.md](docs/oci-a1.md)), mỗi thiết lập là một
  biến môi trường;
- **nhiều máy từ một bản Windows đã cài** (mỗi người một container), cùng phần bộ nhớ và ổ đĩa mà chúng
  dùng chung được.

## Dựa trên

**[PocketNT](https://github.com/everettjf/PocketNT)** của [everettjf](https://github.com/everettjf) và
những người đóng góp, giấy phép [GPL-3.0](LICENSE) với [điều khoản bổ sung](ADDITIONAL-TERMS.md) về tên và biểu tượng của nó.
Win11-OCI-A1 là một fork của nó dành cho một loại máy tính, và là một phiên bản đã thay đổi theo nghĩa của GPL: những gì
đã thay đổi được liệt kê ở mục [Giấy phép](#giấy-phép). Nó không phải là PocketNT và không phải một ấn bản của PocketNT, và các tác giả của PocketNT
không làm ra, không kiểm tra và không hỗ trợ repository này. Với điện thoại, PC có GPU và máy Mac, và với
mọi thứ về bản thân nhân, hãy tìm đến upstream và
[tài liệu](https://github.com/everettjf/PocketNT/tree/main/docs) của nó; các tài liệu của upstream được giữ nguyên trong
[docs/](docs/), còn vấn đề với image này hoặc các script này thì thuộc về mục issues của repository này,
không phải của upstream.

> **Windows là của Microsoft.** Cả repository này lẫn image đều không chứa Windows. Ở lần khởi động
> đầu tiên, `setup.sh` của chính upstream tải Windows 11 cho ARM64 từ máy chủ của Microsoft, và nó chỉ làm vậy
> sau khi bạn đã đặt `ACCEPT_MICROSOFT_LICENSE=yes`, tức là khẳng định rằng **bạn có giấy phép
> Windows 11 và chấp nhận các điều khoản cấp phép của Microsoft**. Các điều khoản đó có bao trùm cách dùng của bạn hay không (máy chủ
> thuê, nhiều máy từ một bản sao) là việc bạn phải tự kiểm tra; upstream cũng nói như vậy trong
> [docs/windows-image.md](docs/windows-image.md). Không ai đăng nhập vào tài khoản Microsoft và không có
> product key nào được nhập ở bất cứ đâu.

> **Không phải sandbox.** Nhân này không thực thi các ranh giới bảo mật của Windows: mọi chương trình đều chạy với quyền
> quản trị viên của máy đó, với các quyền của người dùng của container. Chỉ chạy chương trình bạn tin tưởng, giữ
> các cổng ở loopback, và cho mỗi người một container riêng.

## Những gì đã thấy chạy được

Trên một máy A1 (4 nhân Neoverse-N1, 24 GB, Ubuntu, kernel 7.0, Docker 29) vào ngày 2027-01-01, bản phát hành 0.5.7 của upstream
(các dòng cuối thử lại với 0.6.0), Windows 11 Pro 26H2 (build 26300.10251), trong một container giới hạn 2 nhân, trong khi VM đang làm việc khác:

| | |
| --- | --- |
| Profile seccomp mặc định của Docker, không đặc quyền, không thiết bị, không đổi thiết lập nào của host | chạy được |
| Tải và cài đặt Windows bằng `setup.sh` của upstream | 6.4 GB trong khoảng một phút, toàn bộ quá trình cài đặt khoảng 5 phút, sau đó chiếm 7.6 GB |
| Desktop, thanh tác vụ, menu Start | chạy được |
| File Explorer, Notepad (gõ chữ, ký hiệu với Shift) | chạy được |
| Command Prompt và PowerShell 5.1 trong cửa sổ | chạy được (PowerShell mất 20 đến 40 giây mới hiện dấu nhắc đầu tiên) |
| Task Manager, Registry Editor | chạy được |
| Microsoft Edge 158, một trang qua HTTPS | chạy được, render bằng phần mềm |
| Mạng: `curl.exe` qua HTTPS, `ping` | chạy được |
| Cài một MSI (7-Zip 24.09 x64, `msiexec /qn`) | chạy được, 28 giây |
| Một chương trình x64 qua Prism (benchmark của 7-Zip) | chạy được, 60 đến 80 % tốc độ của bản ARM64 |
| Một chương trình ARM64 (benchmark của 7-Zip) so với cùng chương trình đó trên Linux | cùng tốc độ, trong mức nhiễu của một VM đang bận |
| Trình duyệt (trang noVNC và WebSocket), trình xem VNC, Apache Guacamole (VNC) | chạy được |
| `docker stop` | Windows tắt máy, 15 đến 21 giây (hãy đặt `--stop-timeout 30`) |
| Tương tự với 0.6.0, từ bản phát hành của upstream và bản build từ mã nguồn ở đây: desktop, Explorer, gõ chữ, Edge, MSI, 7-Zip, đổi kích thước từ trình xem | chạy được, bộ nhớ và tốc độ như cũ trong mức nhiễu |
| Remote Desktop server của chính Windows (`sc start TermService`) | không khởi động; không có gì lắng nghe ở 3389 |
| Âm thanh, GPU, USB, in ấn | không có: xem [Giới hạn](#giới-hạn) |

Đó là mỗi thứ chạy một lần trên một VM, không phải một bộ test. Những gì upstream kiểm thử nằm trong
[docs/programs.md](docs/programs.md).

## Bắt đầu

VM cần có Docker và 15 GB ổ đĩa trống (7.6 GB sẽ tiếp tục bị chiếm). Không cài gì lên host.

```sh
docker run -d --name win11-1 --init --cpus 2 --cpu-shares 16 --memory 4g --stop-timeout 30 \
  -e ACCEPT_MICROSOFT_LICENSE=yes \
  -e A1_VNC_PASSWORD='choose one' \
  -v win11-base:/data \
  -p 127.0.0.1:8098:8080 -p 127.0.0.1:5908:5900 \
  ghcr.io/ptrinh/win11-oci-a1:latest
docker logs -f win11-1      # the download and the installation, then "browser: ..."
```

hoặc `ACCEPT_MICROSOFT_LICENSE=yes docker compose -f docker-compose.oci-a1.yml up -d`.
Hãy đọc ghi chú về giấy phép của Microsoft ở trên trước khi đặt biến đó.

Sau đó, từ máy tính của bạn:

```sh
ssh -L 8098:127.0.0.1:8098 -L 5908:127.0.0.1:5908 your-vm
```

rồi mở <http://127.0.0.1:8098/> trong trình duyệt, hoặc trỏ một trình xem VNC tới `127.0.0.1:5908`. Trong Apache
Guacamole, đó là một kết nối với giao thức VNC, cổng đó và mật khẩu đó. Các cổng chỉ được publish trên
loopback của VM; đừng mở chúng ra Internet (mật khẩu VNC dài tám ký tự và
lưu lượng không được mã hoá).

Từ shell của VM:

```sh
docker exec win11-1 python3 /opt/a1/vnc_host.py run notepad.exe      # start a program
docker exec win11-1 python3 /opt/a1/vnc_host.py open /data/file.txt  # open a file of the volume
docker exec win11-1 pocketnt cmd.exe /c ver                          # a console program, output here
docker exec win11-1 python3 /opt/a1/measure.py snapshot              # processes, memory, disk
docker stop win11-1                                                  # Windows shuts down first
```

Thư mục của volume là ổ `Z:\data` trong Windows; `C:` là `/data/rootfs`.

## Thiết lập

`A1_PROFILE=a1` (mặc định) đặt các giá trị ở cột giữa; `A1_PROFILE=upstream` để
nhân nguyên như ban đầu, trong cửa sổ của chính upstream bên trong một X server. Biến do bạn đặt luôn được ưu tiên.
Các số liệu đằng sau từng lựa chọn nằm trong [docs/oci-a1.md](docs/oci-a1.md).

| Biến | `a1` | `upstream` | Tác dụng |
| --- | --- | --- | --- |
| `A1_VIEWER` | `direct` | `x11` | `direct`: `vnc_host.py` là màn hình và là VNC server. `x11`: `pocketnt-desktop` của upstream trong Xvnc với openbox. Kéo một cửa sổ: 60 % một nhân so với 155 %. `x11` cần image [`-full`](#hai-image). |
| `A1_FPS` | `30` | `60` | Số khung hình mỗi giây mà Windows dựng và trình xem nhận được (`POCKETNT_HZ`). 60 tốn thêm một nửa thời gian xử lý để được 35 khung hình mỗi giây. |
| `A1_RENDERER` | `warp` | `lavapipe` | Direct3D không có GPU: WARP của Microsoft, hoặc lavapipe của Mesa qua đường Vulkan của upstream. `lavapipe` cần image [`-full`](#hai-image). |
| `A1_RENDER_THREADS` | `2` | `0` | Số luồng của lavapipe (`0`: mỗi bộ xử lý một luồng). |
| `A1_WALLPAPER` | `none` | `keep` | `none`: desktop màu đen. Một cửa sổ kéo qua ảnh nền gửi đi gấp đôi số byte. |
| `A1_IDLE_HIDE` | `1` | `0` | `direct`: Windows được báo rằng màn hình của nó đang bị ẩn khi không có trình xem nào kết nối, và không dựng gì cả. |
| `A1_KSM` | `1` | không đặt | Cho phép host gộp các trang bộ nhớ giống hệt nhau của container này (chỉ khi host đang chạy KSM, xem bên dưới). |
| `A1_RESOLUTION` | `1280x800` | `1280x800` | Màn hình cho tới khi một trình xem yêu cầu kích thước khác (Guacamole và noVNC với `resize=remote` thì có yêu cầu). |
| `A1_SCALE` | `auto` | `100` | `direct`: cỡ chữ và biểu tượng tính theo phần trăm, 100 đến 300. `auto` là 100, và trình xem nào yêu cầu chiều rộng hơn 2000 pixel (màn hình HiDPI yêu cầu đủ mọi pixel thiết bị) thì nhận một nửa mỗi chiều rồi tự phóng to: 28 khung hình mỗi giây so với 20 cho kích thước đầy đủ ở 200 %. |
| `A1_VIEWER_RESIZE` | `1` | `1` | `direct`: `0` giữ `A1_RESOLUTION` bất kể trình xem yêu cầu gì. |
| `A1_MAX_PIXELS` | `2304000` | | `direct`: số pixel tối đa mà yêu cầu của một trình xem có thể làm màn hình đạt tới (1920x1200). Tăng nó cùng với `A1_SCALE=200` để có hình ảnh HiDPI sắc nét. |
| `A1_VNC_ZLIB` | `1` | | `direct`: mức nén 1 đến 9, hoặc `rle`. Mức 1 do zlib-ng làm (mức 2 của nó), tốn 45 đến 70 % thời gian CPU của zlib và ít byte hơn. |
| `A1_VNC_PASSWORD` | không có | không có | VNC hỏi mật khẩu này. Không đặt thì bất kỳ ai tới được cổng đều vào được. |
| `A1_VNC_COPY` | `1` | | `direct`: mảng hình chỉ đổi chỗ (cửa sổ bị kéo, trang được cuộn) thì trình xem tự chép. `0`: gửi lại. |
| `A1_WEB_ORIGINS` | không có | | `direct`, khi không có mật khẩu: trang của một site khác không lấy được màn hình. Nếu đứng sau một proxy đổi header `Host` thì đặt tên bạn dùng để mở trang; `*` cho mọi trang vào. |
| `A1_SERVICES_OFF` | không có | không có | Các service của Windows không bao giờ khởi động, theo tên (`POCKETNT_SERVICES`). |
| `A1_LEGACY` | `0` | `0` | `1`: chương trình cho MS-DOS và Windows 16-bit khởi động trong các trình giả lập được tải về cho việc đó. Xem [Chương trình cũ](#chương-trình-cũ). |
| `ACCEPT_VCREDIST_LICENSE` | | | `yes`, cùng với `A1_LEGACY=1`: Visual C++ runtime cho x86 của Microsoft được tải về và cài, theo điều khoản của Microsoft. |
| `A1_RESIZE` | `scale` | `scale` | noVNC: `scale` co giãn hình ảnh, hoặc `remote`: Windows nhận kích thước của cửa sổ trình duyệt. |
| `A1_EDGE` | `1` | `1` | Microsoft Edge được cài cùng Windows (1.1 GB). Chỉ có tác dụng lúc cài đặt. |
| `A1_LANGUAGE` | `en` | `en` | Ngôn ngữ của bản Windows được tải về. Chỉ có tác dụng lúc cài đặt. |
| `ACCEPT_MICROSOFT_LICENSE` | | | `yes`: xem ghi chú ở đầu trang. Cần một lần, cho việc tải về. |

Các biến của chính upstream (`POCKETNT_*`, trong [docs/linux.md](docs/linux.md) của nó) được truyền thẳng qua.

Giới hạn container đã dùng khi đo: `--cpus 2 --cpu-shares 16 --memory 4g`. Một desktop trống giữ
0.12 GB bộ nhớ anonymous, khi mở Edge và bốn chương trình khác là 0.46 GB, nên giới hạn bộ nhớ là
chỗ cho những gì bạn chạy và cho file cache, không phải mức cần thiết (chưa thử giới hạn nhỏ hơn).

### Hai image

| Tag | Có gì | Tải về, arm64 / amd64 | `docker images`, arm64 |
| --- | --- | --- | --- |
| `latest` | mọi thứ mà profile `a1` dùng | 72 / 74 MB | 0.32 GB |
| `latest-full` | thêm X server với cửa sổ của upstream (`A1_VIEWER=x11`), lavapipe của Mesa (`A1_RENDERER=lavapipe`) và ImageMagick | 252 / 253 MB | 1.09 GB |

`A1_PROFILE=upstream` dùng cả hai thứ đó nên cần `latest-full`. Khi được yêu cầu một trong hai, image nhỏ nói rõ image nào có
rồi dừng; nó không tự chuyển sang cách khác. Volume dùng chung được cho cả hai: đổi tên image rồi khởi động lại. Mọi tag khác
cũng có bản `-full`, và `docker build --target full .` build ra nó. `vnc_host.py shot FILE.png` ghi màn hình ra PNG ở cả hai image.

## Chương trình cũ

Windows 11 không chạy chương trình nào cho MS-DOS và cũng không chạy chương trình nào cho Windows 16-bit (Windows 3.x): phần của
Microsoft lo việc đó, NTVDM, chỉ từng có trong Windows 32-bit cho x86. Với `-e A1_LEGACY=1`, chương trình như vậy vẫn khởi động
được, từ Explorer, `cmd` hoặc một chương trình khác, trong một trình giả lập:

| Chương trình | Khởi động trong | Lấy từ | Giấy phép |
| --- | --- | --- | --- |
| Windows 16-bit (`NE`) | [otvdm (winevdm)](https://github.com/otya128/winevdm) 0.9.0, một chương trình 32-bit | bản phát hành của nó trên GitHub | GPL-2.0 |
| MS-DOS (`MZ`, `.com`) | [DOSBox-X](https://github.com/joncampbell123/dosbox-x) 2026.12.01, cho ARM64 hoặc x64 | bản phát hành của nó trên GitHub | GPL-2.0 |

Mặc định tắt. Ở lần khởi động đầu tiên có thiết lập này, entrypoint tải cả hai từ trang phát hành của tác giả (45 MB), kiểm từng
cái với SHA-256 ghi trong `docker/entrypoint.sh`, rồi giải nén vào `C:\legacy`; không cái nào nằm trong image hay trong repo này.
otvdm cần Visual C++ runtime cho x86 của Microsoft, thứ Windows 11 không có sẵn: nó được tải từ máy chủ của Microsoft (14 MB) và
cài bằng bộ cài của chính nó, nhưng chỉ khi bạn đặt thêm `ACCEPT_VCREDIST_LICENSE=yes`, tức là bạn chấp nhận
[điều khoản giấy phép của Microsoft cho nó](https://visualstudio.microsoft.com/license-terms/vs2022-cruntime/); không có thiết lập đó
thì chương trình cho MS-DOS khởi động được còn chương trình cho Windows 16-bit thì không. Sau đó nhân của PocketNT khởi động trình
giả lập thay cho chương trình cũ (`POCKETNT_WIN16` và `POCKETNT_DOS`, do entrypoint đặt; tự đặt giá trị cho một trong hai là chỉ
định trình giả lập khác: đường dẫn đầy đủ và các tham số đầu của nó).

Nên chờ đợi gì: đây là trình giả lập bên trong Windows, và trên ARM64 trình giả lập 16-bit còn được Windows dịch từ x86, nên các
chương trình này chậm theo chuẩn ngày nay và nhanh theo chuẩn của chúng. Chương trình cho MS-DOS có một cửa sổ DOSBox-X riêng, với
thư mục của nó làm ổ C:, và không nhận được các tham số nó được gọi kèm; đầu ra của nó không quay về cửa sổ `cmd` đã gọi nó. Ở lần
khởi động sau mà không có `A1_LEGACY=1`, các trình giả lập vẫn nằm trong `C:\legacy` và không được dùng.

## Nhiều máy

Một container là một máy Windows cho một người. Nhiều máy như vậy có thể dùng chung gần như mọi thứ:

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
| Mọi máy dùng chung | bản thân Windows và những gì đã cài vào base: 7.6 GB trên ổ đĩa một lần, và một lần trong file cache của host |
| Của riêng từng máy | những gì nó ghi: registry, thư mục người dùng, chương trình cài về sau. Khoảng 0.3 GB sau lần khởi động đầu tiên |
| Danh tính | mỗi máy nhận một `MachineGuid` và một số serial của ổ `C:` riêng ở lần khởi động đầu tiên. Tên máy tính là `POCKETNT` ở tất cả các máy (nhân đặt tên này), và tên người dùng cũng giống nhau |
| Bộ nhớ | xem [docs/oci-a1.md](docs/oci-a1.md): một desktop rảnh là khoảng 0.15 GB bộ nhớ mà không thứ gì khác dùng được |
| Không được tách biệt | không gì bên trong một máy: mỗi container một người. Giữa các container là sự cô lập của Docker |

Khi đã có các máy, không container nào được mount chính volume base (script từ chối khi còn một container
đang chạy): muốn thay đổi base thì xoá các máy trước. `scripts/a1-machines.sh ls` cho thấy mỗi
máy đã ghi những gì, `rm NAME` xoá một máy.

Có hai công tắc thuộc về host, dùng khi bộ nhớ trở nên thiếu, và không bao giờ được đụng tới từ trong container:

```sh
sudo scripts/a1-host-memory.sh on zram      # compressed swap in RAM
sudo scripts/a1-host-memory.sh park win11-3   # put an idle machine away now
sudo scripts/a1-host-memory.sh on ksm       # merge identical pages of containers with A1_KSM=1
sudo scripts/a1-host-memory.sh status | off | install
```

Đo với ba máy, mỗi máy mở Notepad, Explorer và Edge (0.36 GB bộ nhớ anonymous
mỗi máy): KSM lấy lại 57 đến 88 MB từ mỗi máy, tức một phần năm, đổi lại `ksmd` dùng 1 đến 33 % một nhân
tuỳ nhịp chạy của nó; `park` đưa 0.3 GB của một máy vào 0.07 GB swap nén trong 3 đến 4
giây, và chương trình đầu tiên khởi động trong máy đó sau đấy lên hình trong 0.8 đến 1.5 giây, thay vì 0.4 giây. Với
vài máy trên một A1 thì không cái nào đáng bật: bốn máy đang dùng chiếm dưới 2 GB trong
24 GB, và bốn nhân sẽ hết trước. Cả hai dành cho host có từ một tá máy trở lên và
thiếu bộ nhớ, và trong hai cách thì park các máy rảnh là cách rẻ hơn ([docs/oci-a1.md](docs/oci-a1.md)).

KSM cho phép một container biết được, bằng cách đo thời gian, liệu container khác có giữ một trang với nội dung cho trước hay không: đừng chạy
nó giữa những người không được phép biết về nhau.

## Giới hạn

- **Không có GPU.** Direct3D được tính trên bộ xử lý. Chương trình desktop và trình duyệt dùng được; game
  và video không phải là mục đích của dự án này.
- **Không có âm thanh** tới được trình xem, và **không có RDP**: thứ đang chạy không phải nhân của Windows mà là từng
  chương trình riêng lẻ trên một nhân user mode, và repository này phục vụ màn hình của nhân đó dưới dạng VNC. Dịch vụ Remote Desktop
  của Windows có trong các file và không khởi động.
- Nhiều trình xem của cùng một máy yêu cầu các kích thước màn hình khác nhau: yêu cầu cuối cùng là màn hình cho tất cả.
- **Mỗi container một desktop.** Hai trình xem của cùng một máy thấy và điều khiển cùng một màn hình.
- Windows báo 4 bộ xử lý và 24 GB của **host**, bất kể giới hạn của container là bao nhiêu.
- Chỉ với trình xem `x11`: đã thấy `pocketnt-desktop` treo lúc khởi động ba lần trong khoảng hai mươi lần,
  lần nào cũng ngay sau khi một lệnh console vừa chạy. Entrypoint chờ các tiến trình của lệnh đó
  kết thúc và khởi động lại cửa sổ nếu không có tiến trình Windows nào xuất hiện trong vòng 45 giây. Chưa tìm ra nguyên nhân.
- Những gì nhân chưa chạy được nằm trong [docs/roadmap.md](docs/roadmap.md) và
  [docs/programs.md](docs/programs.md) của upstream.

## Xử lý sự cố

| Bạn thấy gì | Cần làm gì |
| --- | --- |
| `No Windows is installed in /data/rootfs` | Đặt `ACCEPT_MICROSOFT_LICENSE=yes` sau khi đọc ghi chú ở đầu trang. |
| `kernel.yama.ptrace_scope is 2` hoặc `3` | Nhân cần giá trị 0 hoặc 1 trên host: `sudo sysctl kernel.yama.ptrace_scope=1`. Mặc định của Ubuntu là 1. |
| `memory pages of 16384 bytes` (hoặc 65536) | Windows cần trang 4 KB. Các image Ubuntu của Oracle có trang cỡ đó; một số kernel arm64 thì không. |
| `/data is not writable` | Dùng một named volume. Container chạy với user 1000. |
| Việc tải về bị dừng | Khởi động lại container; nó sẽ tải tiếp. Phải còn trống 15 GB. |
| Màn hình đen với một thanh tác vụ | Đó chính là desktop: `A1_WALLPAPER=keep` đưa ảnh nền trở lại. |
| Trang trên trình duyệt báo không kết nối được | `docker logs` phải hiện `browser: ...`; tunnel phải forward đúng cổng bạn đã publish. |
| Như trên, và `docker logs` ghi `a page of ... asked for the screen and was refused` | Một proxy phía trước đổi header `Host`: đặt `A1_WEB_ORIGINS` là tên bạn mở, hoặc đặt `A1_VNC_PASSWORD`. |
| Một chương trình console khởi động bằng `vnc_host.py raw` không có cửa sổ | Dùng `run`, nó khởi động chương trình giống như menu Start. |
| Mọi thứ đều chậm | `docker exec NAME python3 /opt/a1/measure.py idle 20` cho biết tiến trình nào chiếm thời gian, và giới hạn CPU của container đã kìm nó lại bao nhiêu lần. |

Log: `docker logs`, và `/data/state/pocketnt/kernel.log` trong volume.

## Trên x64

Image cũng được phát hành cho linux/amd64, ở đó các chương trình x64 và 32-bit chạy trực tiếp và không có
bộ dịch mã nào tham gia. Entrypoint, VNC host, các thiết lập và các script là cùng những file đó
và không có gì trong chúng phụ thuộc vào bộ xử lý; ở đó `setup.sh` của upstream tải Windows 11 cho
x64. **Không có gì trong repository này được đo trên x64**: mọi con số đều từ A1, và các
giá trị mặc định là của A1. Những gì workflow kiểm tra cho x64 mà không có bản Windows nào: image build được
từ mã nguồn, không chứa file Windows nào, các chương trình khởi động và báo phiên bản của chúng, VNC host nạp được, và
entrypoint dừng đúng chỗ khi chưa cài Windows. Upstream kiểm thử bản build x64 của mình trên
các runner của GitHub với driver phần mềm của Mesa; GPU trong container không phải là thứ image này thiết lập.

## Build

GitHub Actions build mọi thứ ([.github/workflows/docker.yml](.github/workflows/docker.yml)), cho
mỗi loại bộ xử lý trên một runner dùng bộ xử lý đó, tổng cộng khoảng 11 phút:

| Build từ mã nguồn trong repository này | Bằng |
| --- | --- |
| `pocketnt`, `pntsetup` (nhân và trình cài đặt) | CMake và Android NDK, thành các chương trình static, theo cách upstream build chúng |
| `pntshell.exe` và các driver được đưa vào Windows (`pnt*.dll`) | zig, và llvm-mingw cho các driver ARM64EC |
| `pocketnt-desktop`, `pntgpu`, `pntvk` | `linux/build_desktop.sh`, trong một container Ubuntu 22.04 |

| Tải về trong lúc build | Từ | Được ghim theo |
| --- | --- | --- |
| SDL 3, Vulkan-Headers, `stb_truetype.h` | các repository GitHub của chúng | SHA-256, trong script của upstream |
| zlib-ng 2, python-zlib-ng 1.1.0 (giấy phép zlib và PSF-2.0; kèm trong image) | pypi.org/project/zlib-ng | SHA-256, trong Dockerfile |
| llvm-mingw 20261215 | github.com/mstorsjo/llvm-mingw | SHA-256 |
| zig 0.17.0 | PyPI (`ziglang`) | phiên bản |
| noVNC 1.7.0 (MPL-2.0 và các giấy phép khác; các file giấy phép ở `/usr/share/novnc` trong image) | github.com/novnc/noVNC | SHA-256, trong Dockerfile |
| Android NDK 29.0.14206865 | Google, qua `sdkmanager` | phiên bản |
| Các gói Ubuntu, base image `ubuntu:24.04`, các action của GitHub | Ubuntu, Docker Hub, GitHub | theo tên hoặc tag |

Không có gì của Microsoft được tải về trong lúc build, và workflow báo lỗi nếu tìm thấy một file Windows
trong image. So với archive 0.6.0 cho ARM64 mà upstream đã phát hành, archive build ở đây có
cùng 35 file; 28 file giống hệt từng byte (trong đó có `pntshell.exe`, 15 trong 18 driver, `pntgpu`
và `pntvk`), và 7 file có kích thước bằng hoặc gần bằng nhưng byte khác (`pocketnt`, `pntsetup`,
`pocketnt-desktop`, ba driver ARM64EC và file checksum tạo từ chúng). Vì sao chúng khác nhau
thì chưa được xem xét; các bản build kiểu này mang theo đường dẫn và thời gian. Điều đó cho thấy bản build dùng cùng
một công thức, chứ không cho thấy hai bên là cùng một chương trình.

Một lần chạy workflow thủ công với *prebuilt* thì lấy các archive upstream đã phát hành, với phiên bản
và SHA-256 cho mỗi bộ xử lý được ghim trong [Dockerfile](Dockerfile).

### Theo kịp upstream

1. Merge `main` của upstream vào `main` của repository này. Chỉ `README.md` bị thay đổi ở cả hai bên; giữ bản này.
2. Các workflow của upstream quay lại ở trạng thái đã tắt như trước; kiểm tra bằng `gh workflow list --all`.
3. Lần push đó build image từ mã nguồn đã merge. Hãy thử nó trên một máy thử (`scripts/a1-machines.sh add`,
   rồi những gì ở mục [Những gì đã thấy chạy được](#những-gì-đã-thấy-chạy-được)) trước khi chuyển một máy đang dùng sang nó:
   `vnc_host.py` nói giao thức của nhân dành cho màn hình (`kernel/src/win32k/host.cpp`), thứ mà upstream có thể thay đổi.
4. Đặt `POCKETNT_VERSION` và hai checksum trong `Dockerfile` theo bản phát hành tương ứng của upstream, cho cách prebuilt.

Một máy khởi động trên image mới hơn sẽ được `setup.sh --update` của upstream ghi các driver mới vào lớp riêng của nó;
entrypoint chạy lệnh này khi phiên bản khác nhau.

## Giấy phép

[GPL-3.0](LICENSE), như upstream. Mã nguồn của upstream được giữ nguyên ở đây, và image được build
từ đó. Những gì repository này thêm vào, và do đó là những gì đã thay đổi:
các file trong `docker/`, `scripts/a1-*.sh`, các file compose, `Dockerfile`, workflow
`docker.yml`, README này và `docs/oci-a1.md`, tất cả theo cùng giấy phép; README của upstream đã được
thay bằng README này và các workflow của nó bị tắt ở đây. `scripts/a1-host-memory.sh` lấy từ
[iDroid-OCI-A1](https://github.com/ptrinh/iDroid-OCI-A1), một dự án cùng loại cho iOS và macOS.

Win11-OCI-A1 không phải sản phẩm của Microsoft, không liên kết với và không được Microsoft hay Oracle bảo trợ.
Windows và Windows 11 là nhãn hiệu của Microsoft; cái tên ở đây chỉ nói lên các chương trình được
viết cho hệ nào. Không có file nào của Windows được phân phối trong repository này hay trong image: bạn cần giấy phép
Windows 11 của riêng mình, và các điều khoản cấp phép của Microsoft áp dụng cho bản sao được tải về từ
Microsoft. Oracle Cloud và Ampere là nhãn hiệu của các chủ sở hữu tương ứng. Giấy phép này chỉ bao trùm mã ở đây:
Windows và các chương trình bạn chạy có giấy phép riêng của chúng.
