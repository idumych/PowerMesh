# PowerMesh

![PowerMesh: a native MeshCore client on Renku OS, VitruvianOS and Linux](docs/hero.png)

**A native client for [MeshCore](https://meshcore.io/) mesh radios**, on
[Renku OS](https://github.com/RenkuOS/Source) (a fork of Haiku), on
[VitruvianOS](https://v-os.dev) (V\OS), a BeOS-like OS based on Linux, and on Linux
through [Hokku](https://github.com/idumych/hokku).

PowerMesh connects to a MeshCore companion radio over a USB cable or over TCP
(a Wi-Fi bridge). You chat with contacts and channels, see where nodes are,
manage repeaters and sensors, change the radio's settings and watch the raw
packets go by. It is written in C++ against the BeAPI, with no Python, GTK or
GLib.

> **[Download PowerMesh 0.2.0](https://github.com/idumych/PowerMesh/releases/tag/v0.2.0)** for
> Renku OS (x86_64, arm64), VitruvianOS (amd64, arm64) and Linux (x86_64, aarch64).
> Renku: `pkgman install ./powermesh-0.2.0-1-x86_64.hpkg` (or `-arm64.hpkg`) ·
> VitruvianOS: `sudo apt install ./powermesh_0.2.0-1_amd64.deb` (or `_arm64.deb`) ·
> Linux: `chmod +x PowerMesh-0.2.0-x86_64.AppImage && ./PowerMesh-0.2.0-x86_64.AppImage`
> (or `-aarch64`). [Status](#status) says what has been tested.
>
> On Renku OS, PowerMesh is also in [Spritz Depot](https://spritzdepot.desktoponfire.com/app/io.github.idumych.powermesh), which installs it and follows new releases.

## Where it comes from

PowerMesh is a port of [Meshy](https://codeberg.org/sesivany/meshy) by Jiří
Eischmann and contributors, a Python and GTK4 MeshCore client. Until 0.2.0 it
was called Meshy for Haiku. It follows Meshy's protocol handling, storage
schema and features; the protocol, crypto, storage and transports were
reimplemented in C++ and checked against Meshy's own code (see
[Verification](#verification)). The UI is new, written for the Interface Kit,
and follows the
[Haiku Human Interface Guidelines](https://www.haiku-os.org/community/getting-involved/designing/).
PowerMesh is **not affiliated with or endorsed by** the Meshy project.

Licensed under the GNU GPL v3 or later, the same as Meshy.

## Features

**Connecting**
- **USB serial or TCP:** pick a serial port, or type a Wi-Fi bridge's address.
- **Sync:** contacts, channels and waiting messages are pulled from the radio
  on connect, and the radio's clock is corrected when it is off.

**Messaging**
- **Direct chats:** send and receive, with sending, sent, delivered and
  failed shown per message; unacknowledged messages are retried, then marked
  failed.
- **Channels:** public and private channels, with their own keys; add, edit
  and remove them.
- **Contacts:** favourites, reset route, share, remove, and nodes heard
  recently that you can add.

**The radio and the mesh**
- **Map:** nodes with a known position on a projection with a graticule, a
  distance scale and links to your own node.
- **Device:** name, radio parameters, transmit power, location, auto-add
  rules, battery and statistics, reboot.
- **Repeaters and sensors:** log in, status, neighbours, remote commands,
  telemetry.
- **Packet log:** every raw packet the radio hears, decoded.

## Screenshots

Taken on Renku OS and VitruvianOS 0.7 in VMs and on Linux under Wayland,
connected to a test radio (`tests/fixture.cpp`).

| | |
|---|---|
| ![Contacts on Renku OS](docs/screenshots/renku-contacts.png) | ![A chat on Renku OS](docs/screenshots/renku-chat.png) |
| **Contacts** on Renku OS: synced from the radio | **A chat** on Renku OS: a message to alice, delivered |
| ![A chat on VitruvianOS](docs/screenshots/vos-chat.png) | ![Connecting on Linux](docs/screenshots/linux-connection.png) |
| **A chat** on VitruvianOS | **Connecting** on Linux (Wayland, through Hokku) |

## Status

| Part | State |
|---|---|
| Portable core (`src/core/`) | 155 unit tests pass on the host (`make test`); 1,407 protocol cases identical to Meshy |
| Connecting over TCP, contact sync, sending a message | Tested on every platform against a fake radio (`tests/fixture.cpp`) |
| Connecting over USB serial | Not tested with a real radio in this release |
| `.hpkg` for Renku OS x86_64 and arm64 | Installed and tested on Renku OS x86_64 and on Renku arm64 (emulated) |
| `.deb` for VitruvianOS amd64 and arm64 | Installed and tested on VitruvianOS 0.7 amd64 and arm64 (emulated) |
| AppImage for Linux x86_64 and aarch64 | x86_64 tested under X11; both started under X11 and Wayland in CI |

**Known limits:** no Bluetooth LE (Haiku has no BLE stack, so connect by USB
or Wi-Fi bridge). The map has no street tiles.

**Where it differs from Meshy:** no Bluetooth; a drawn map instead of tiles;
chat history in a selectable text view rather than bubbles; serial I/O through
POSIX termios, so the same code runs on every platform.

## Platforms

| Platform | State |
|---|---|
| Renku OS x86_64 | Released and tested |
| Renku OS arm64 | Released; tested on Renku's arm64 nightly in emulated QEMU |
| VitruvianOS 0.7, amd64 and arm64 | Released and tested (arm64 emulated) |
| Linux (through Hokku), x86_64 and aarch64 | Released; x86_64 tested under X11, both started under X11 and Wayland in CI |

## Using it

Start PowerMesh from the Deskbar (Applications), or run `powermesh`. In the
**Connection** tab, choose **USB / serial** and a port, or **TCP (Wi-Fi)** and
the bridge's address (`host:port`, port 5000 by default), then **Connect**.

| Keys | Action |
|---|---|
| Alt+R (Ctrl+R on V\OS and Linux) | Refresh contacts |
| Alt+Q (Ctrl+Q on V\OS and Linux) | Quit |

Your data lives in `~/config/settings/PowerMesh` on Renku OS (moved there from
`Meshy` the first time 0.2.0 starts) and `~/.local/share/powermesh` on
VitruvianOS and Linux. The `meshy.db` in it can be swapped with Meshy's own.

### On VitruvianOS and Linux

Serial ports are `/dev/ttyUSB*` and `/dev/ttyACM*`; your user needs access to
them (the `dialout` group on most systems). Ctrl is the command key.

## Building

On Renku OS (or Haiku), with `gcc`, `make`, `haiku_devel`, `sqlite_devel` and
`openssl3_devel` installed:

    make            # ./PowerMesh
    make test       # unit tests of the portable core (any OS)
    make hpkg       # powermesh-0.2.0-1-x86_64.hpkg

On VitruvianOS (`vos-dev`) or Linux with Hokku (`COSMOE_ROOT=<prefix>`), `make`
builds `./PowerMesh` the same way. On any Linux host, `make test` runs the core
tests, `sh tools/haiku-typecheck.sh` checks the BeAPI sources against Haiku's
headers, and `tests/run_diff.sh /path/to/meshy` runs the differential test
against Meshy. Release packages are built in CI (`.github/workflows/`).

## How it's built

- `src/core/` is portable C++17 with no BeAPI headers, tested on any host:
  bounds-checked byte readers, crypto (OpenSSL), SMAZ, the protocol's frame
  builders and parsers, packet decoding, the data model, SQLite storage,
  serial and TCP transports, and the engine.
- The engine owns all protocol state on one worker thread. Its public methods
  queue a command and return; results come back through an `EngineListener`.
  `EngineBridge` turns those callbacks into `BMessage`s for the window, so all
  UI work happens on the window thread.
- `src/haiku/` is the Interface Kit UI: the app, the main window and ten views.

### Verification

The protocol layer is checked against Meshy's actual Python, not against a
reading of it. `tests/diffgen.cpp` and `tests/diffgen.py` generate the same
1,407 deterministic cases (every builder and parser, path and scope helpers,
SMAZ, Cayenne LPP, fuzzed and truncated frames) and the outputs are compared
byte for byte. The engine is tested against a mock radio that speaks the real
wire protocol (`tests/MockDevice.h`); the same mock, as `tests/fixture.cpp`,
is the fake radio of the release tests.

## Licence

GNU GPL v3 or later, see [LICENSE](LICENSE). Copyright 2026, the PowerMesh
contributors; Meshy is by Jiří Eischmann and contributors.

Claude (Anthropic) assisted with this port's development: code generation,
review and testing.
