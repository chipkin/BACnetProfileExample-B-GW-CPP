# BACnet B-GW (Gateway) - C++ example

A copy-paste-friendly example of the BACnet **B-GW (Gateway)** device profile in
C++, using the [CAS BACnet Stack](https://store.chipkin.com/services/stacks/bacnet-stack).

**What it does:** the gateway polls three devices on a foreign (non-BACnet)
bus and presents their data as BACnet objects. Reads follow the foreign
values, writes are carried through to the foreign devices, and a foreign
device that stops answering is reported, not hidden. It runs as either kind of
gateway Annex L.7.2 allows:

- **`--mode eo`** (the default) - **GW-EO-B**: the foreign data are objects
  inside the gateway device.
- **`--mode vn`** - **GW-VN-B**: each foreign device becomes its own virtual
  BACnet device on a virtual network behind the gateway, which acts as a
  router to it (NM-RC-B).

> **The foreign bus is simulated.** There is no real field bus here: three
> pretend field devices ("slaves") live inside the process
> ([`simulation/`](simulation/)), each with a small Modbus-style register map,
> its own poll cycle and response latency, and a sensor that drifts. The
> gateway reaches them only through one interface, [`ForeignBus.h`](ForeignBus.h)
> - **the seam**. A real product deletes `simulation/` and implements
> `ForeignBus.h` with its own driver: **Modbus TCP or Modbus RTU**, M-Bus, a
> PLC's native protocol (EtherNet/IP, S7, ...), a vendor's serial protocol, a
> REST API - any BACnet-unaware system. Everything a BACnet client sees is
> real BACnet behaviour of the CAS BACnet Stack; only the far side of the
> gateway is pretend.

**[Download a prebuilt binary](https://github.com/chipkin/BACnetProfileExample-B-GW-CPP/releases)**
(Windows and Linux x64) - or build it yourself, see [Build](#build) below.

- **[TUTORIAL.md](TUTORIAL.md)** - how to put your own driver behind the seam,
  extend the register map, and review the example for conformance.
- **[docs/PICS.md](docs/PICS.md)** - the Protocol Implementation Conformance
  Statement: every object in both modes, every property, and who answers it.
- **[tests/](tests/README.md)** - the Wire Tests that prove the gateway works,
  from outside it, over BACnet/IP.

> **Versions:** this document describes **example v2.2.0**, built and
> verified against **CAS BACnet Stack 6.4.0** (`6.x` @ `1cafa459b`), at
> **Protocol_Revision 30**, with the vendored `common/` helper at **v3.7.0**
> and `wiretest/` at **v0.6.0**. Running the example prints the first three -
> if what it prints disagrees with this line, trust the program and check
> `CHANGELOG.md`.

## What is the B-GW (Gateway) profile?

**B-GW** (Annex L.7.2, Miscellaneous) is "intended for connecting one or more
non-BACnet networks into a BACnet internetwork". Annex H.1 describes the ways
to do it; Annex K.7 turns two of them into BIBBs:

| BIBB | Annex | What the gateway does | This example |
|---|---|---|---|
| **GW-EO-B** (Embedded Objects) | K.7.2, H.1.1.3 | The foreign devices' data are objects in the gateway's own device. Requires DS-RP-B. | `--mode eo` |
| **GW-VN-B** (Virtual Network) | K.7.1, H.1.1.1 | Each foreign device is a virtual BACnet device on a virtual network; the gateway "appears to the BACnet network as a router". Requires NM-RC-B and DS-RP-B. | `--mode vn` |

A B-GW claims one or the other (Annex L.7 table footnote 1), so one run of the
example is one B-GW. Annex H.2 then lists what a gateway must get right, and
this example demonstrates each one it can:

| Annex H.2 | Requirement | Where |
|---|---|---|
| H.2.1.1 | A write may be acknowledged before it reaches the foreign device (write caching). | Writes are acknowledged at once and written through on the next pass; retried until they land. |
| H.2.1.3 | Priority_Array implemented correctly with all 16 entries. | Analog Output / Binary Output. |
| H.2.1.4 | Never keep a BACnet client waiting on the foreign bus. | Every answer comes from the gateway's cache; the bus is polled asynchronously. |
| H.2.3.2 (eo) | A communication error shows in Reliability and the FAULT flag; reads still return values. | Kill a slave: Reliability = `communication-failure`, FAULT set, values still read. |
| H.2.2.1 (vn) | An offline foreign device's virtual device sends no I-Am and stays silent. | No I-Am: done. Silent: **blocked on the stack**, see [TODO.md](TODO.md). |

More: [the B-GW profile](https://bacnetstack.com/documentation/profiles/b-gw/) on
bacnetstack.com, and [all the profiles](https://bacnetstack.com/profiles/).
How the stack presents a virtual network and the devices on it (`--mode vn`):
[virtual devices and gateways](https://bacnetstack.com/documentation/guides/virtual-devices/).

## The device this example creates

`--mode eo` (default) - one device:

```
Device 389019  "Chipkin Example B-GW"                  (Vendor 389, Chipkin Automation Systems)
    +-- Analog Input  1, 2, 3   "Bronze", "Bronze 2", "Bronze 3"              <- units 1-3 input register 0
    +-- Analog Output 1, 2, 3   "Chartreuse", "Chartreuse 2", "Chartreuse 3"  -> units 1-3 holding register 0
    +-- Binary Output 1, 2, 3   "Fuchsia", "Fuchsia 2", "Fuchsia 3"           -> units 1-3 coil 0
    +-- Network Port 1          "Vermilion"                                  BACnet/IP
```

`--mode vn` - the gateway plus one virtual device per slave on virtual network 100:

```
Device 389019  "Chipkin Example B-GW"                  (the gateway - a router to network 100)
    +-- Network Port 1          "Vermilion"            BACnet/IP
    +-- Network Port 2          "Vermilion 2"          virtual network 100 (created by the stack)

Device 389119  "Chipkin Example B-GW (Boiler)"         (virtual, network 100, unit 1)
Device 389120  "Chipkin Example B-GW (Air Handler)"    (virtual, network 100, unit 2)
Device 389121  "Chipkin Example B-GW (Chiller)"        (virtual, network 100, unit 3)
    each:
    +-- Analog Input  1         "Bronze"               <- input register 0
    +-- Analog Output 1         "Chartreuse"           -> holding register 0
    +-- Binary Output 1         "Fuchsia"              -> coil 0
    +-- Network Port 1          "Vermilion"            virtual network 100 (created by the stack)
```

The gateway has only the objects the foreign bus maps to, plus its Device and
Network Port objects: nothing else on the bus would give another object a
value. Object names follow this series' colour-naming convention.

**Reaching a virtual device.** In `--mode vn` a virtual device shares the
gateway's UDP socket but lives on network 100, so a client addresses it the
way it would any device behind a router: an NPDU with **DNET = 100** and
**DADR = the virtual device's address**, which the stack makes the 3-octet
device instance (`05 EF FF` for 389119). A routing-aware client learns it from
the I-Am the virtual device answers a Who-Is with (it carries SNET 100 and that
SADR) - nothing example-specific.

## The scenario: three field devices on a foreign bus, seen from BACnet

### The foreign bus (simulated) and its register map

Three slaves, all with the same register map (addresses from 0, Modbus
convention; temperatures are degrees Celsius x 10, so `652` = 65.2 C):

| Unit | Slave | Poll cycle | Latency | Input register 0 | Holding register 0 | Coil 0 |
|:---:|---|---:|---:|---|---|---|
| 1 | Boiler | 500 ms | 20 ms | supply temperature (starts 65.2, drifts) | supply setpoint (65.0) | burner enable (1) |
| 2 | Air Handler | 700 ms | 45 ms | discharge temperature (13.1, drifts) | discharge setpoint (13.0) | fan enable (1) |
| 3 | Chiller | 900 ms | 80 ms | chilled-water temperature (7.1, drifts) | chilled-water setpoint (7.0) | compressor enable (0) |

A transaction to a slave that is offline times out after 300 ms; two
unanswered polls in a row and the gateway declares the slave offline. The
**`k`** key pulls the Boiler's cable (and plugs it back in) so you can watch
what the gateway does when a foreign device stops answering.

How each column becomes BACnet:

| Foreign point | BACnet object (`--mode eo`, on Device 389019) | BACnet object (`--mode vn`, on the slave's virtual device) |
|---|---|---|
| Unit *n* input register 0 | Analog Input *n* "Bronze *n*" - Present_Value follows the register | Analog Input 1 "Bronze" |
| Unit *n* holding register 0 | Analog Output *n* "Chartreuse *n*" - commandable; the winning value is written to the register | Analog Output 1 "Chartreuse" |
| Unit *n* coil 0 | Binary Output *n* "Fuchsia *n*" - commandable; written to the coil | Binary Output 1 "Fuchsia" |

(Instance 1's names are plain "Bronze", "Chartreuse", "Fuchsia".) Every
mapped object has Reliability, Status_Flags and a Description naming its slave
and register. BACnet reads are answered from the gateway's cache of the bus,
never by waiting on it. More:
[serving property values](https://bacnetstack.com/documentation/using-the-stack/serving-property-values/)
on bacnetstack.com.

## What this example supports

### BIBBs (BACnet Interoperability Building Blocks)

| BIBB | Description | `--mode eo` | `--mode vn` |
|------|-------------|:---------:|:---------:|
| [DS-RP-B](https://bacnetstack.com/documentation/bibbs/ds-rp-b/) | Data Sharing - ReadProperty - B | ✅ | ✅ |
| [DS-WP-B](https://bacnetstack.com/documentation/bibbs/ds-wp-b/) | Data Sharing - WriteProperty - B | ✅ | ✅ (on the virtual devices' outputs) |
| [DM-DDB-B](https://bacnetstack.com/documentation/bibbs/dm-ddb-b/) | Device Management - Dynamic Device Binding - B | ✅ | ✅ |
| [DM-DOB-B](https://bacnetstack.com/documentation/bibbs/dm-dob-b/) | Device Management - Dynamic Object Binding - B | ✅ | ✅ |
| [DM-DCC-B](https://bacnetstack.com/documentation/bibbs/dm-dcc-b/) | Device Management - Device Communication Control - B | ✅ (gateway) | ✅ (gateway) |
| [GW-EO-B](https://bacnetstack.com/documentation/bibbs/gw-eo-b/) | Gateway - Embedded Objects - B | ✅ | - |
| [GW-VN-B](https://bacnetstack.com/documentation/bibbs/gw-vn-b/) | Gateway - Virtual Network - B | - | ✅ (one gap, see below) |
| [NM-RC-B](https://bacnetstack.com/documentation/bibbs/nm-rc-b/) | Network Management - Router Configuration - B | - | ✅ Who-Is-Router-To-Network answered (broadcast), verified on the wire |

✅ here means **proved by a Wire Test** ([tests/](tests/README.md)), not read
from source. DeviceCommunicationControl is answered by the gateway only; the
virtual devices do not claim it.

One gap is outside this example, and it is reported as `[KNOWN GAP]` on
every Wire Test run; [TODO.md](TODO.md) has the details:

- **`--mode vn`: an offline virtual device is not silent (Annex H.2.2.1).**
  The clause asks the gateway to "remain silent" to requests directed to an
  offline foreign device. The stack has no customer export to silence a
  virtual device, so the example stops its I-Am / I-Have (that part of
  H.2.2.1 works) and keeps answering reads from the cache with Reliability =
  `communication-failure` and the FAULT flag set - honest, but not silence.

This example does not implement DM-LM-B, physical inter-datalink routing (that
is B-RTR), alarming, scheduling or trending. Annex H.2.3.2 says a gateway
"should support initiation of event notifications" for faults - optional, and
not shown here; the fault is visible in Reliability and Status_Flags.

### Services (executed / B-side)

| Service | Notes |
|---------|-------|
| ReadProperty | Gateway and virtual devices; answered from the gateway's cache. |
| WriteProperty | Present_Value of the mapped Analog/Binary Outputs, at a priority; NULL relinquishes. |
| DeviceCommunicationControl | Gateway only. |
| Who-Is / I-Am | Gateway; in `--mode vn` every ONLINE virtual device (an offline one stops answering). |
| Who-Has / I-Have | Same as Who-Is. |
| Who-Is-Router-To-Network | `--mode vn`: answered with I-Am-Router-To-Network(100) by the stack's virtual router. |

The DeviceCommunicationControl password is empty (any request is accepted)
unless the example is started with `--dcc-password <text>`.

More: [DeviceCommunicationControl](https://bacnetstack.com/documentation/using-the-stack/device-communication-control/)
and the [routing API](https://bacnetstack.com/documentation/api-reference/routing/)
(virtual networks and the devices on them) on bacnetstack.com.

### Object types

| Object type | `--mode eo` | `--mode vn` |
|-------------|-------------|-------------|
| Device | 389019 | 389019 (the gateway), 389119-389121 (virtual) |
| Analog Input | 1, 2, 3 on the gateway | 1 on each virtual device |
| Analog Output | 1, 2, 3 on the gateway | 1 on each virtual device |
| Binary Output | 1, 2, 3 on the gateway | 1 on each virtual device |
| Network Port | 1 | 1 and 2 on the gateway, 1 on each virtual device |

Every required property of every object, and who answers it, is in
[docs/PICS.md](docs/PICS.md).

## Requires the CAS BACnet Stack (licensed product)

This example **builds against the CAS BACnet Stack, which is a commercial Chipkin
product** - it is not free or open source, and there is no public/trial build.
The stack is referenced here as the **private** git submodule
`submodules/cas-bacnet-stack`; you can only fetch and build it once you have a CAS
BACnet Stack license and access to that repository.

**To get the CAS BACnet Stack (and access to build this example), contact
Chipkin:** <https://store.chipkin.com/services/stacks/bacnet-stack> or
sales@chipkin.com.

You do not need a stack licence to *read* this example, or to run a
[prebuilt release binary](https://github.com/chipkin/BACnetProfileExample-B-GW-CPP/releases).
The licence is what lets you *build* it - that is the part the stack submodule
gates.

## What's in this repository

This is a **self-contained** project. It ships:

- `main.cpp` - the gateway: its objects, its cache of the foreign bus, the poll
  scheduler and write-through, and the BACnet callbacks that answer from the cache.
- `ForeignBus.h` - **the seam** between the gateway and the non-BACnet network.
- `simulation/` - the **simulation**, not part of the product: the pretend field
  bus (`SimulatedForeignBus.cpp`, which implements `ForeignBus.h`) and the
  Wire Tests' test-only control socket (`SimulationControl.cpp`). A real
  product deletes this folder and implements `ForeignBus.h` with its own driver.
- `tests/` - the [Wire Tests](#wire-tests); `wiretest/` - the shared Python
  harness they are written against (vendored, like `common/`).
- `common/` - the shared helper (UDP, callbacks, CLI, keyboard) vendored in.
- `CMakeLists.txt` - the build, the same on Windows, Linux, and macOS.
- `docs/PICS.md` - the conformance statement.
- `TODO.md` - known gaps and open limits.
- `submodules/cas-bacnet-stack/` - the **CAS BACnet Stack as a git submodule**
  (private; requires a license - see above). Its sources are compiled into the
  executable, so there is no library or DLL to build, ship, or install.

## Prerequisites

- A C++17 compiler (MSVC, GCC, or Clang).
- CMake >= 3.15.
- Git (to fetch the stack submodule).
- Python 3 (standard library only) - only to run the Wire Tests.

### Windows

- **C++ compiler** - install
  [Visual Studio Community](https://visualstudio.microsoft.com/downloads/)
  (free) and select the **"Desktop development with C++"** workload.
- **CMake** - from <https://cmake.org/download/>, or `winget install Kitware.CMake`.

### Linux / macOS

- Debian/Ubuntu: `sudo apt install build-essential cmake git python3`
- macOS: `xcode-select --install` and `brew install cmake`

## Build

CMake only, and the same two commands on every platform:

```bash
git clone --recursive https://github.com/chipkin/BACnetProfileExample-B-GW-CPP.git
cd BACnetProfileExample-B-GW-CPP

cmake -B build -S .
cmake --build build --config Release
```

Already cloned without `--recursive`? Run `git submodule update --init --recursive`
first - the build needs the stack submodule.

> **The first build takes a few minutes** - it compiles the entire CAS BACnet
> Stack (~600 source files) into the executable. Rebuilds after that are
> incremental and take seconds.

If your CAS BACnet Stack lives somewhere other than the bundled submodule, point
CMake at it: `cmake -B build -S . -D CAS_STACK_DIR=/path/to/cas-bacnet-stack`.

More: [Building the examples](https://bacnetstack.com/documentation/getting-started/building-the-examples/)
and [stack presets](https://bacnetstack.com/documentation/configuration/presets/)
on bacnetstack.com. This example builds with the stack's default options. For a
smaller build, the `STACK_OPTION_PROFILE_B_GW` preset turns on virtual networks,
but not DeviceCommunicationControl, which this example also uses: define
`STACK_OPTION_DM_DCC_DEVICE_COMMUNICATION_CONTROL` as well, and choose its
object types (Analog Input, Analog Output and Binary Output) yourself.

## Run

```bash
# Linux / macOS
./build/BACnetExampleBGW --port 47808              # --mode eo, the default
./build/BACnetExampleBGW --port 47808 --mode vn

# Windows
.\build\Release\BACnetExampleBGW.exe --port 47808 --mode eo
```

Expected output (`--mode eo`):

```
BACnet B-GW (Gateway) Example - C++ v2.2.0
CAS BACnet Stack version: 6.4.0.0
Common helper (common/) version: 3.7.0
Mode: eo - GW-EO-B, the slaves' data as objects in the gateway
FYI: Listening for BACnet/IP on UDP port 47808 (Network Port 1).
TX 21 bytes to 192.168.3.255:47808 (broadcast) (Network Port 1) - Unconfirmed: I-Am
FYI: Device 389019 ("Chipkin Example B-GW") ready. Vendor ID 389. Gatewaying 3 slaves on a SIMULATED foreign bus (--mode eo: objects in this device). Press 'h' for help.
GATEWAY: wrote 65.0 to slave 1 holding register 0.
GATEWAY: wrote 1.0 to slave 1 coil 0.
...
```

The `GATEWAY: wrote` lines are the outputs' Relinquish_Default values going to
the slaves at start-up: Annex H.2.1.2 recommends Output objects for foreign
outputs "controlled only through BACnet", so the BACnet side owns the value. The device listens on UDP **47808** by default; allow it through your
firewall.

> **A red `Error:` line about a UUID not being set for a BACnet/SC datalink
> is expected and is not your bug** - the stack starts a BACnet/SC datalink
> this BACnet/IP-only example never configures. [TUTORIAL.md](TUTORIAL.md#troubleshooting)
> explains this and other benign start-up messages. More: [Troubleshooting](https://bacnetstack.com/documentation/getting-started/troubleshooting/)
> and [debug logging](https://bacnetstack.com/documentation/using-the-stack/debug-logging/)
> on bacnetstack.com.

### Command-line options

| Option | Default | Meaning |
|--------|---------|---------|
| `--mode eo\|vn` | `eo` | `eo`: GW-EO-B, the slaves' data as objects in the gateway. `vn`: GW-VN-B, each slave a virtual device on virtual network 100. Anything else is refused. |
| `--port <n>` | `47808` | UDP port for Network Port 1 (Vermilion). |
| `--deviceID <n>` | `389019` | The GATEWAY's instance. **Does not move the virtual devices** (`389119`-`389121`). |
| `--deviceName <text>` | `Chipkin Example B-GW` | The GATEWAY Device's `Object_Name`: 1..255 bytes, no control characters. It must be unique across the BACnet internetwork, so give every unit its own - BACnet requires it to be configurable, like the instance. In `--mode vn` the virtual devices' names are built from it (`<name> (Boiler)` and so on). An invalid value prints a warning and keeps the default. |
| `--dcc-password <text>` | `""` (none) | The DeviceCommunicationControl password. Empty: any request is accepted. It crosses the wire in plaintext: a guard against accidents, not a security boundary. |
| `--xml` | off | Print every received and sent BACnet message as an indented XML block instead of a one-line summary - very verbose, for protocol debugging. |
| `--help`, `-h` | - | Show usage and exit. |
| `--version` | - | Print the example, stack, and `common/` helper versions, then exit. |

**Test-only environment variable.** When `BGW_SIMULATION_CONTROL_PORT` names a
port, the gateway also **opens that UDP port on 127.0.0.1**: the Wire Tests use
it to drive the simulated field devices. It changes nothing the gateway does on
the BACnet network. Leave it unset; a real product deletes it with
`simulation/`.

### Interactive commands

| Key | Action |
|-----|--------|
| `h` | Show the version information and the command list. |
| `q` | Quit. |
| up / down arrow | Nudge the **simulated** Boiler's sensor by +/-1.1 C; Analog Input 1 follows on the next poll. |
| `k` | Kill / revive the **simulated** Boiler (slave 1) - its objects go to fault, then recover. |
| `r` | `--mode vn`: re-broadcast I-Am-Router-To-Network(100). `--mode eo` is not a router: re-sends the gateway's I-Am. |

## Verify

With a BACnet client such as the
[CAS BACnet Explorer](https://store.chipkin.com/products/tools/cas-bacnet-explorer)
(routing-aware, for `--mode vn`):

1. `--mode eo`: discover Device 389019; read Analog Input 1 "Bronze" - about
   65.2, moving by 0.1 C a second (the simulated sensor drifts). Press up: it
   follows within half a second.
2. Write Analog Output 1 "Chartreuse" = 70 at priority 8: the console prints
   `GATEWAY: wrote 70.0 to slave 1 holding register 0.` Write NULL at priority
   8: it writes 65.0 (Relinquish_Default) back.
3. Press `k`: within about 1.5 seconds Analog Input 1, Analog Output 1 and Binary
   Output 1 read Reliability `communication-failure` and Status_Flags FAULT;
   "Bronze 2" and "Bronze 3" stay normal. Press `k` again: they recover.
4. `--mode vn`: discover - four devices answer (389019 and the virtual 389119,
   389120, 389121 on network 100). Press `k`: a fresh Who-Is no longer finds
   389119.

For a property-by-property review against the conformance statement, see
[TUTORIAL.md](TUTORIAL.md).

## Wire Tests

The **Wire Tests** are the checks above, automated: Python scripts that start the
example and act as a BACnet client, talking to it over BACnet/IP (UDP) from
outside, as a real controller would. They drive the simulated bus through the
test-only control socket (see [Command-line options](#command-line-options)).
Python 3 standard library only:

```bash
python3 tests/run_wire_tests.py --exe build/BACnetExampleBGW          # Linux/macOS
python tests\run_wire_tests.py --exe build\Release\BACnetExampleBGW.exe   # Windows
```

It runs each script below in **both** modes and ends with
`ALL WIRE TESTS PASSED`. CI runs it on Linux after the smoke test.
[tests/README.md](tests/README.md) has every check, and the record of each one
failing when its feature is removed.

| Script | What it proves |
|---|---|
| `discovery_test.py` | Discovery the way a client does it: Who-Is gets the gateway's I-Am, and every property of every object of the gateway's own Device (eo: 11 objects; vn: 3 - the slaves' virtual devices are walked by `mapping_test.py`) reads as a value. |
| `mapping_test.py` | **What a B-GW is for.** The gateway has exactly the mapped objects (Object_List sizes); Analog Input follows its input register; WriteProperty to Analog Output reaches the holding register at the winning priority; relinquishing every slot falls back to Relinquish_Default; a value the register cannot hold is refused; Binary Output reaches the coil; all 16 Priority_Array entries. |
| `failure_mode_test.py` | **When it fails.** Kill a slave: eo - Reliability `communication-failure` + FAULT on its three objects (only its), values still read, writes still accepted and delivered after revive; vn - no I-Am for its virtual device. Revive: everything recovers. |
| `router_test.py` | vn: Who-Is-Router-To-Network gets I-Am-Router-To-Network(100), broadcast; a ReadProperty routed to DNET 100 reaches a virtual device and comes back with SNET 100. eo (the control): no router answer at all, while the gateway still answers a ReadProperty. |
| `dcc_test.py` | DeviceCommunicationControl with `--dcc-password`: a wrong or missing password gets SECURITY / PASSWORD_FAILURE, the deprecated DISABLE is refused, DISABLE_INITIATION and ENABLE with the right password are accepted and the gateway keeps answering; started without a password, none is required. |

Last local run (2026-11-01, v2.1.1, stack `6.x` @ `1e7dffe2b`, `common/` 3.6.1,
`wiretest/` 0.6.0): Windows, MSVC build - eo 17/17, 24/24, 15/15, 2/2; vn
9/9, 27/27, 19/19, 9/9 (router vn is 9/9 on Windows: its broadcast control needs
POSIX capture). `ALL WIRE TESTS PASSED`, with the known gaps
([TODO.md](TODO.md)) reported.

## The BACnet profile example series

<!-- PROFILE-TABLE:BEGIN (the same table is in every example repository: change them all together) -->
There is one example repository per standardized device profile in ASHRAE 135-2024 Annex L. An example marked ⛔ is blocked: the stack cannot yet perform that profile's function through its public API, and the example's README says what it does today. Pick the profile your device claims, then the language you build in. "Ask" means the example hasn't been built yet for that language - [contact Chipkin](https://store.chipkin.com/contact-us) if you need one.

### Controllers (Annex L.4)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-SS**](https://bacnetstack.com/documentation/profiles/b-ss/) Smart Sensor | [B-SS-CPP](https://github.com/chipkin/BACnetProfileExample-B-SS-CPP) | [B-SS-Node](https://github.com/chipkin/BACnetProfileExample-B-SS-Node) | [B-SS-CS](https://github.com/chipkin/BACnetProfileExample-B-SS-CS) | [B-SS-Rust](https://github.com/chipkin/BACnetProfileExample-B-SS-Rust) | [B-SS-Python](https://github.com/chipkin/BACnetProfileExample-B-SS-Python) | [B-SS-Go](https://github.com/chipkin/BACnetProfileExample-B-SS-Go) |
| [**B-SA**](https://bacnetstack.com/documentation/profiles/b-sa/) Smart Actuator | [B-SA-CPP](https://github.com/chipkin/BACnetProfileExample-B-SA-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ASC**](https://bacnetstack.com/documentation/profiles/b-asc/) Application Specific Controller | [B-ASC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ASC-CPP) | [B-ASC-Node](https://github.com/chipkin/BACnetProfileExample-B-ASC-Node) | [B-ASC-CS](https://github.com/chipkin/BACnetProfileExample-B-ASC-CS) | Ask | [B-ASC-Python](https://github.com/chipkin/BACnetProfileExample-B-ASC-Python) | Ask |
| [**B-AAC**](https://bacnetstack.com/documentation/profiles/b-aac/) Advanced Application Controller | [B-AAC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AAC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-BC**](https://bacnetstack.com/documentation/profiles/b-bc/) Building Controller | [B-BC-CPP](https://github.com/chipkin/BACnetProfileExample-B-BC-CPP) | Ask | [B-BC-CS](https://github.com/chipkin/BACnetProfileExample-B-BC-CS) | Ask | [B-BC-Python](https://github.com/chipkin/BACnetProfileExample-B-BC-Python) | Ask |

### Life safety controllers (Annex L.5)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-LSC**](https://bacnetstack.com/documentation/profiles/b-lsc/) Life Safety Controller | [B-LSC-CPP](https://github.com/chipkin/BACnetProfileExample-B-LSC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ALSC**](https://bacnetstack.com/documentation/profiles/b-alsc/) Advanced Life Safety Controller | [B-ALSC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ALSC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Access control controllers (Annex L.6)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-ACC**](https://bacnetstack.com/documentation/profiles/b-acc/) Access Control Controller | [B-ACC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACC-CPP) ⛔ blocked on stack #2150, #2044 | Ask | Ask | Ask | Ask | Ask |
| [**B-AACC**](https://bacnetstack.com/documentation/profiles/b-aacc/) Advanced Access Control Controller | [B-AACC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AACC-CPP) ⛔ blocked on stack #2150, #2044 | Ask | Ask | Ask | Ask | Ask |

### Lighting controllers (Annex L.11)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-LD**](https://bacnetstack.com/documentation/profiles/b-ld/) Lighting Device | [B-LD-CPP](https://github.com/chipkin/BACnetProfileExample-B-LD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-LS**](https://bacnetstack.com/documentation/profiles/b-ls/) Lighting Supervisor | [B-LS-CPP](https://github.com/chipkin/BACnetProfileExample-B-LS-CPP) | Ask | Ask | Ask | Ask | Ask |

### Elevator controllers (Annex L.13)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-EM**](https://bacnetstack.com/documentation/profiles/b-em/) Elevator Monitor | [B-EM-CPP](https://github.com/chipkin/BACnetProfileExample-B-EM-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-EC**](https://bacnetstack.com/documentation/profiles/b-ec/) Elevator Controller | [B-EC-CPP](https://github.com/chipkin/BACnetProfileExample-B-EC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-AEC**](https://bacnetstack.com/documentation/profiles/b-aec/) Advanced Elevator Controller | [B-AEC-CPP](https://github.com/chipkin/BACnetProfileExample-B-AEC-CPP) | Ask | Ask | Ask | Ask | Ask |

### Authentication and authorization (Annex L.14)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-AS**](https://bacnetstack.com/documentation/profiles/b-as/) Authorization Server | [B-AS-CPP](https://github.com/chipkin/BACnetProfileExample-B-AS-CPP) ⛔ blocked on stack #2043 | Ask | Ask | Ask | Ask | Ask |

### Miscellaneous (Annex L.7, combinable with any one family)

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-BBMD**](https://bacnetstack.com/documentation/profiles/b-bbmd/) Broadcast Management Device | [B-BBMD-CPP](https://github.com/chipkin/BACnetProfileExample-B-BBMD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ACDC**](https://bacnetstack.com/documentation/profiles/b-acdc/) Access Control Door Controller | [B-ACDC-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACDC-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-ACCR**](https://bacnetstack.com/documentation/profiles/b-accr/) Access Control Credential Reader | [B-ACCR-CPP](https://github.com/chipkin/BACnetProfileExample-B-ACCR-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-RTR**](https://bacnetstack.com/documentation/profiles/b-rtr/) Router | [B-RTR-CPP](https://github.com/chipkin/BACnetProfileExample-B-RTR-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-GW**](https://bacnetstack.com/documentation/profiles/b-gw/) Gateway | [B-GW-CPP](https://github.com/chipkin/BACnetProfileExample-B-GW-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-DAP**](https://bacnetstack.com/documentation/profiles/b-dap/) Device Address Proxy | [B-DAP-CPP](https://github.com/chipkin/BACnetProfileExample-B-DAP-CPP) ⛔ blocked on stack #2032 | Ask | Ask | Ask | Ask | Ask |
| [**B-SCHUB**](https://bacnetstack.com/documentation/profiles/b-schub/) BACnet/SC Hub | [B-SCHUB-CPP](https://github.com/chipkin/BACnetProfileExample-B-SCHUB-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-GENERAL**](https://bacnetstack.com/documentation/profiles/b-general/) General device (Annex L.8) | *(satisfied by every example above)* | — | — | — | — | — |

### Operator interfaces and workstations (Annex L.1–L.3, L.9–L.10, L.12)

Client-side profiles.

| Profile | C++ | Node.js | C# | Rust | Python | Go |
|---|---|---|---|---|---|---|
| [**B-OD**](https://bacnetstack.com/documentation/profiles/b-od/) Operator Display | [B-OD-CPP](https://github.com/chipkin/BACnetProfileExample-B-OD-CPP) | Ask | Ask | Ask | Ask | Ask |
| [**B-OWS**](https://bacnetstack.com/documentation/profiles/b-ows/) Operator Workstation | planned | — | — | — | — | — |
| [**B-AWS**](https://bacnetstack.com/documentation/profiles/b-aws/) Advanced Operator Workstation | planned | — | — | — | — | — |
| [**B-XAWS**](https://bacnetstack.com/documentation/profiles/b-xaws/) Extended Advanced Operator Workstation | planned | — | — | — | — | — |
| [**B-LSAP**](https://bacnetstack.com/documentation/profiles/b-lsap/) Life Safety Annunciator Panel | planned | — | — | — | — | — |
| [**B-LSWS**](https://bacnetstack.com/documentation/profiles/b-lsws/) Life Safety Workstation | planned | — | — | — | — | — |
| [**B-ALSWS**](https://bacnetstack.com/documentation/profiles/b-alsws/) Advanced Life Safety Workstation | planned | — | — | — | — | — |
| [**B-ACSD**](https://bacnetstack.com/documentation/profiles/b-acsd/) Access Control Security Display | planned | — | — | — | — | — |
| [**B-ACWS**](https://bacnetstack.com/documentation/profiles/b-acws/) Access Control Workstation | planned | — | — | — | — | — |
| [**B-AACWS**](https://bacnetstack.com/documentation/profiles/b-aacws/) Advanced Access Control Workstation | planned | — | — | — | — | — |
| [**B-LOD**](https://bacnetstack.com/documentation/profiles/b-lod/) Lighting Operator Display | planned | — | — | — | — | — |
| [**B-ALWS**](https://bacnetstack.com/documentation/profiles/b-alws/) Advanced Lighting Workstation | planned | — | — | — | — | — |
| [**B-LCS**](https://bacnetstack.com/documentation/profiles/b-lcs/) Lighting Control Station | planned | — | — | — | — | — |
| [**B-ALCS**](https://bacnetstack.com/documentation/profiles/b-alcs/) Advanced Lighting Control Station | planned | — | — | — | — | — |
| [**B-ED**](https://bacnetstack.com/documentation/profiles/b-ed/) Elevator Display | planned | — | — | — | — | — |
| [**B-EWS**](https://bacnetstack.com/documentation/profiles/b-ews/) Elevator Workstation | planned | — | — | — | — | — |
| [**B-AEWS**](https://bacnetstack.com/documentation/profiles/b-aews/) Advanced Elevator Workstation | planned | — | — | — | — | — |

⛔ = Blocked Example (blocked on the named stack gap). "Ask" = not yet built for that language; contact Chipkin if you need it. Profile definitions: ANSI/ASHRAE 135-2024 Annex L, and each profile's page on <https://bacnetstack.com/profiles/>. BIBB definitions: Annex K. Get the stack: <https://store.chipkin.com/services/stacks/bacnet-stack>.
<!-- PROFILE-TABLE:END -->

## References

- **ANSI/ASHRAE Standard 135** (BACnet) - the protocol standard. Object model
  (Clause 12), services (Clause 15), BACnet/IP (Annex J), device profiles
  (Annex L). Purchase / preview via the [ASHRAE store](https://www.ashrae.org/technical-resources/standards-and-guidelines).
- **What is BACnet?** - the BACnet primer:
  <https://bacnetstack.com/documentation/getting-started/bacnet-primer/>.
- **CAS BACnet Stack documentation** - <https://bacnetstack.com/documentation/>.
- **CAS BACnet Stack** - product page:
  <https://store.chipkin.com/services/stacks/bacnet-stack>.
- **CAS BACnet Explorer** - client for testing this device:
  <https://store.chipkin.com/products/tools/cas-bacnet-explorer>.
- **Shared helper used by this example** - [`common/README.md`](common/README.md).

See also [TUTORIAL.md](TUTORIAL.md), [docs/PICS.md](docs/PICS.md),
[CHANGELOG.md](CHANGELOG.md) and [TODO.md](TODO.md) (known gaps).
