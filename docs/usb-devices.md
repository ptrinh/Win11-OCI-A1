# USB devices for ADB and fastboot (design note)

This note proposes a staged way to support issue #1330: a phone or tablet
connected to the PocketNT host over USB OTG, used from Windows programs such as
`adb.exe` and `fastboot.exe`. The motivating use case is phone service work:
inspecting another phone, flashing it, or running the vendor's official
bootloader-unlock tool where the vendor allows unlocking.

This is not a promise that every vendor tool will work. It is a design for the
smallest useful surface first, with read-only checks before any operation that
can erase or brick a target phone.

## Why this is different from USB drives

A USB drive can be presented as a volume. ADB, fastboot, fastbootd, EDL and
vendor service modes are vendor-specific USB interfaces, usually with bulk IN
and bulk OUT endpoints. Windows programs find them through SetupAPI/PnP and
talk to them through WinUSB or a vendor driver.

PocketNT has no Windows kernel and cannot load a vendor kernel driver. The
useful target is therefore the user-mode surface:

- a PnP device that Device Manager and SetupAPI can enumerate;
- a device interface path that `CreateFile` can open;
- the WinUSB functions that ADB/fastboot-style tools call;
- bulk and control transfers forwarded to Android's USB host API.

Programs that require a real kernel driver, direct PCI access, or a signed
vendor driver running in ring 0 remain out of scope.

## Proposed architecture

```text
Windows tool (adb.exe / fastboot.exe / vendor unlock tool)
        |
        | SetupAPI + WinUSB user-mode calls
        v
PocketNT device/WinUSB layer
        |
        | serialized transfer requests
        v
Android app USB bridge (UsbManager permission + claimed interface)
        |
        | UsbDeviceConnection bulk/control transfers
        v
Target phone over USB OTG
```

### 1. Android host bridge

The Android app should:

- discover attached USB devices and show VID, PID, product/manufacturer strings
  when available, serial number when Android exposes it, and interface
  class/subclass/protocol;
- ask for USB permission for one selected device/interface;
- claim only the selected interface;
- serialize transfers from all Windows child processes through one bridge, as
  the USB optical bridge already does for mass-storage transfers;
- report attach, detach, permission denial, endpoint stalls, short reads,
  timeouts and transfer errors distinctly;
- release the interface promptly when the user disconnects it in PocketNT or
  Android reports detachment.

The bridge must not claim every interface by default. A target phone may expose
MTP, ADB, tethering and other functions at once; taking the wrong interface can
break the user's connection or hide the function the Windows tool needs.

### 2. PocketNT device surface

PocketNT should expose one virtual PnP device per claimed interface, with:

- hardware IDs derived from VID/PID and interface number;
- a stable instance ID for the attachment session;
- a device interface GUID suitable for WinUSB-style enumeration;
- Device Manager presence that appears on attach and disappears on detach;
- SetupAPI enumeration by class GUID and by device interface GUID;
- `CreateFile` on the interface path returning a handle tied to the bridge
  session.

The first version can be deliberately narrow: one claimed interface, one open
WinUSB handle at a time, bulk endpoints plus endpoint-zero control transfers.
That matches ADB/fastboot better than a general USB stack and keeps failure
modes understandable.

### 3. WinUSB surface

The first WinUSB subset to implement and test is:

- `WinUsb_Initialize` and `WinUsb_Free`;
- `WinUsb_QueryDeviceInformation`;
- `WinUsb_QueryInterfaceSettings`;
- `WinUsb_QueryPipe`;
- `WinUsb_GetDescriptor`;
- `WinUsb_ControlTransfer`;
- `WinUsb_ReadPipe` and `WinUsb_WritePipe`;
- pipe policy timeouts where tools set them;
- abort/flush/reset pipe operations, mapped honestly to what Android can do.

Asynchronous I/O should be added only with tests for cancellation and detach
while a transfer is pending. A flashing tool that hangs forever on disconnect
is worse than one that fails immediately and clearly.

## Staged delivery

### Stage 0: design and fixtures

- This note.
- Captured descriptor fixtures for ADB, bootloader fastboot, fastbootd and, if
  a tester has one, Qualcomm EDL `9008`.
- Guest tests that enumerate a fake device and check SetupAPI/WinUSB answers
  without physical hardware.

### Stage 1: read-only enumeration

- Android UI or menu entry to select a USB device/interface.
- PocketNT shows the device in Device Manager.
- A small Windows test program prints VID/PID, interface, endpoints and
  descriptors through SetupAPI/WinUSB.
- No writes to the target except standard descriptor/control requests needed
  for enumeration.

Done when a target phone can be attached, enumerated, detached and reattached
without restarting PocketNT.

### Stage 2: ADB and fastboot queries

- `adb devices` sees the target and can complete RSA authorization.
- `adb shell getprop` or an equivalent read-only command works.
- `fastboot devices` sees a bootloader target.
- `fastboot getvar all` completes without truncated or reordered replies.

Done when repeated attach/detach and mode changes (Android ADB -> bootloader
fastboot -> fastbootd) recover cleanly.

### Stage 3: controlled writes

- ADB push/pull of a test file and APK install to a disposable target.
- Fastboot `boot` of a known-good image before any `flash` test.
- Flashing only on a disposable, already-unlocked target with a verified image,
  sufficient battery on both devices, and a log that records every command and
  response.
- Large transfers tested for throughput, short writes, stalls and disconnect
  handling.

### Stage 4: vendor tools

- Test official tools one at a time, starting with tools that use WinUSB.
- Record exactly where a tool stops: enumeration, driver binding, descriptor
  query, transfer, signing/account check, or kernel-driver requirement.
- Bootloader unlocking remains governed by the vendor: account binding,
  waiting periods, region rules and data wipe still apply. PocketNT would only
  provide the USB transport; it must not bypass those checks.

## Safety rules

- Default to read-only until enumeration and query commands are proven.
- Never auto-run flashing or unlock commands on attach.
- Show the target VID/PID/serial and mode before a write operation.
- Require an explicit user action in PocketNT to claim an interface.
- On detach during a write, fail the Windows call promptly and log that the
  target may be in an unknown state.
- Keep a transfer log that can be shared for debugging without including file
  contents or account credentials.

## Test matrix

| Host | Target | Mode | First check |
| --- | --- | --- | --- |
| Xiaomi Mi Pad 5 | Android phone | ADB | `adb devices`, read-only shell command |
| Xiaomi Mi Pad 5 | Android phone | Bootloader fastboot | `fastboot devices`, `fastboot getvar all` |
| Xiaomi Mi Pad 5 | Android phone | Fastbootd | `fastboot devices`, `fastboot getvar is-userspace` |
| Pixel host, if available | Android phone | ADB/fastboot | Same checks, compare Android USB behavior |
| Any host | Qualcomm device | EDL 9008 | Enumeration and descriptor read only |

## Open questions

- Should the Android bridge live beside the USB optical bridge, or should both
  share a general claimed-interface transport?
- Which device interface GUID should PocketNT register so existing tools find
  the device without pretending to be a specific vendor driver?
- How should PocketNT present composite devices when only one interface is
  claimed?
- What is the minimum asynchronous I/O and cancellation behavior ADB and
  fastboot need on detach?
- Can the same bridge serve Linux and macOS hosts later, or should the first
  version stay Android-only?
