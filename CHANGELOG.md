# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- Updated to CAS BACnet Stack 6.x `1cafa459` (6.4.0, 2026-12-25); no example code
  changed. The PICS Firmware Revision is now 6.4.0.0.
- **VeriBACnet project** refreshed on stack 6.4.0: 65 tests selected, was 64. The run on 2026-12-25 (VeriBACnet 0.22.0, unattended): 41 PASS, 24 SKIP, 0 FAIL.
  `tests/veribacnet/RESULTS.md` still describes an earlier run.

## [2.2.0] - 2026-12-09

### Added

- **`--dcc-password <text>`** sets the DeviceCommunicationControl password
  (default "": no password required); the console says when one is set, never
  what it is. `tests/dcc_test.py` covers it on the wire in both modes (wrong or
  missing password refused with PASSWORD_FAILURE, deprecated DISABLE refused,
  DISABLE_INITIATION and ENABLE accepted with the right password).

### Changed

- Updated to CAS BACnet Stack 6.x `343774c8` (6.3.0, 2026-12-09). The PICS
  Firmware Revision is now 6.3.0.0, and the VeriBACnet project (device snapshot,
  EPICS and IUT description) is re-captured from the 6.3.0 build.
- `common/` updated to 3.7.0 (shared password check, `--help` hook).
- **The DeviceCommunicationControl password is no longer a constant in
  `main.cpp`**: it comes from `--dcc-password` and is checked with `common/`'s
  `PasswordMatches()`; the local `PasswordAccepted()` is gone.
- **`--help` lists every option the example reads**, `--mode` and
  `--dcc-password` included (`SetExampleOptionsHelp`).
- The simulation's console lines start `Simulation:` (was `SIMULATION:`), as
  in the rest of the series.
- **The I-Am-Router-To-Network that answers Who-Is-Router-To-Network is
  broadcast** (cl. 6.4.2), fixed in the stack before 6.1.2: the known gap is
  gone from README, PICS and `TODO.md`, and `tests/router_test.py` now checks
  it (on Windows, from the gateway's own TX line).
- `tests/discovery_test.py` describes the three Network Port checks instead of
  citing tracker numbers.
- **README in the series order:** "What is the B-GW (Gateway) profile?", the
  devices, the scenario (the simulated foreign bus and its register map), what
  the example supports, and the rest; "Verify" comes before "Wire Tests". The
  known gaps are summarised under "What this example supports" and
  described in `TODO.md`, like every other example, instead of in a README
  section of their own (#9). The README says that the test-only
  `BGW_SIMULATION_CONTROL_PORT` variable opens a UDP port on 127.0.0.1.
- **Links to the stack documentation on bacnetstack.com:** the B-GW profile
  page, every BIBB in the table (GW-EO-B, GW-VN-B and NM-RC-B included),
  virtual devices and gateways, the routing API, serving property values,
  DeviceCommunicationControl, building the examples and presets (with what
  `STACK_OPTION_PROFILE_B_GW` leaves out), troubleshooting and debug logging,
  the new-device checklist, the property callbacks, the objects API, the
  Network Port and the `BACnetStack_Tick()` lifecycle. The README's "What is
  BACnet?" now points to the BACnet primer (#9).
- **The profile example table** links each profile to its bacnetstack.com page,
  and names the stack issues blocked examples wait on without linking them.
- **`main.cpp`:** sections 1 to 9 are named by what they do. The property
  callback and DeviceCommunicationControl sections explain the `errorCode`
  argument here instead of pointing to another repository's `main.cpp`, and
  the DeviceCommunicationControl comment says what 6.1.2 sends for an unset
  `errorCode` (SECURITY / password-failure). Nothing points to
  `docs/colour-table.md`, a file this repository does not have (#9).
- **Plain words, no internal material:** "Profile Function", "Failure Mode",
  "BACnet Surface", "Peers" and "Simulation" as a term are replaced with plain
  words in the code, README, TUTORIAL, PICS, `docs/objects.json`, AGENTS and
  the Wire Tests; private stack issue links, "at this Stack Pin" and history
  notes are gone, and `TODO.md` no longer lists internal test-run items. Where
  the code came from is in AGENTS.md. `docs/plan.md` (a stub) is removed.
- `common/` 3.7.0 also keeps the device clock it hands the stack
  (`SetClockOffsetSeconds`, `GetDeviceTime`), for the examples that execute
  TimeSynchronization; this example does not, so nothing changes here.
- `wiretest/` (the series' shared test harness) updated from 0.6.0 to 0.7.0. It
  only adds helpers; the Wire Tests are unchanged.
- CI: the checkout no longer leaves the access token in `.git/config`
  (`persist-credentials: false`). The Wire Tests step's comment no longer uses
  internal terms.
- docs/PICS.md gives Firmware Revision 6.1.2.0, the stack this example is built
  on.

### Fixed

- **A declined `Object_Name` is described as reading "Object <type>,<instance>"**,
  as the stack answers at 6.x, not "undefined" (#9). The unused Network Port
  `APDU_Length` branch is removed: the stack answers it.
- **A CharacterString that fills the stack's buffer is cut one octet shorter**
  (`ReturnCharacterString`): the stack holds at most `maxElementCount - 1`
  octets and refuses a string that fills the whole buffer.
- **AGENTS.md's Windows run line** read `.<backspace>uild\Release\...`; it is
  `.\build\Release\...` again.
- **The VeriBACnet project matches this build again**, so its 7.1.1 and 7.1.3
  pass (they failed). The device snapshot is re-captured; the EPICS and IUT
  description give Firmware_Revision 6.1.2.0 (they had 6.0.23.0), and the EPICS
  lists the Network Port's BBMD_Accept_FD_Registrations,
  BBMD_Broadcast_Distribution_Table and BBMD_Foreign_Device_Table, which stack
  6.1.2 lists on every BACnet/IP port it can make a BBMD (Table 12-71.3,
  footnote 4). Both projects (`--mode eo` and `--mode vn`).

## [2.1.1] - 2026-11-02

Built on CAS BACnet Stack 6.x (`1e7dffe2b`).

### Changed

- **CAS BACnet Stack updated** to 6.x (`1e7dffe2b`). At this version the stack
  no longer gives the example an address for a broadcast it sends on its own,
  such as the I-Am that answers a Who-Is; the vendored helper chooses it (next
  item).
- **Vendored `common/` updated to 3.6.1.** A broadcast the stack sends without
  a destination address (a network layer message, or an unconfirmed I-Am or
  I-Have) is broadcast on the subnet and also sent unicast to the last client
  heard from on another UDP port of the same host, so a tool running beside the
  gateway still hears the answer. Event notifications and BBMD-forwarded
  messages are not copied. See `common/CHANGELOG.md`.
- **README**: the profile example table is the same in every example; the five
  blocked examples are marked with their open stack issue.
- **TODO.md** brought up to date for this version.

## [2.1.0] - 2026-10-27

Built on CAS BACnet Stack 6.x (`69b6249f`).

The example has two modes: `--mode eo` (embedded objects, the default), where
the foreign devices' data appear as objects in the gateway's own BACnet device,
and `--mode vn` (virtual network), where each foreign device appears as its own
BACnet device on a virtual network behind the gateway.

### Added

- **`--deviceName <text>`** sets the gateway Device's Object_Name at start-up,
  like `--deviceID` sets its instance. Object_Name must be unique on the
  internetwork, so two gateways can now be installed together. The default is
  unchanged (`Chipkin Example B-GW`); a name must be 1 to 255 bytes with no
  control characters, otherwise a warning is printed and the default is kept.
  In `--mode vn` the virtual devices' names are built from it (for example
  `<name> (Boiler)`). A WriteProperty of the Device's Object_Name is refused.
- **`--xml`** prints each received and sent frame as an XML block.

### Changed

- **`--help` lists only the options the example reads.** It no longer lists
  `--dcc-password`; the DeviceCommunicationControl password is the
  `DCC_PASSWORD` constant in `main.cpp`.
- Vendored `common/` updated to 3.5.0; see `common/CHANGELOG.md`.
- **Documentation**: the README, TODO.md and PICS follow the current stack
  version. No behaviour change.

### Fixed

- **PICS: Database_Revision** is documented as the value the devices actually
  report: 11 for the gateway in `--mode eo`, 3 in `--mode vn`, and 5 for each
  virtual device. The PICS objects block now cites the stack's property
  profiles.
- **Requests no longer go unanswered on Windows**: a request arriving just as
  a receive timed out could be silently discarded (vendored `common/` 3.4.1).

## [2.0.0] - 2026-10-16

Built on CAS BACnet Stack 6.x (`64b2cfac`, 6.0.23).

The example now performs a gateway's Profile Function against simulated
foreign devices and shows how it behaves when one goes offline. This is a major
version because the BACnet surface changed: objects were removed and renumbered
and `--mode vn` has new devices. It also rolls up the earlier 1.0.1 and 1.0.2
work, which was never released separately.

### Added

- **A simulated foreign bus** behind one seam. `ForeignBus.h` is the
  asynchronous interface between the gateway and the non-BACnet network;
  `simulation/SimulatedForeignBus.cpp` implements it with three in-memory
  slaves (Boiler, Air Handler, Chiller), each with a Modbus-style register map
  (input register, holding register, coil), its own poll cycle and latency, and
  a drifting sensor. A real product replaces it with its own driver (Modbus
  TCP/RTU, a PLC protocol, and so on) behind `ForeignBus.h`.
- **`--mode eo`** (default, GW-EO-B, Annex K.7.2): each slave's input register
  is an Analog Input that follows the polled value; its holding register is a
  commandable Analog Output and its coil a commandable Binary Output, all on
  the gateway. Outputs have a full 16-slot Priority_Array (Annex H.2.1.3), and
  the winning value is written through to the slave after the acknowledgement
  and re-sent after an outage. A slave that misses two polls sets
  Reliability to `communication-failure` and the FAULT flag on its objects,
  values still read (H.2.3.2); it recovers when the slave answers again.
- **`--mode vn`** (GW-VN-B, Annex K.7.1): each slave is a virtual device
  (389119 to 389121) on virtual network 100 with the same three objects. The
  gateway broadcasts I-Am-Router-To-Network(100) at start-up and on the `r`
  key, and answers Who-Is-Router-To-Network (NM-RC-B). An offline slave's
  virtual device stops sending I-Am / I-Have.
- **Write validation**: a WriteProperty of an Analog Output value the 16-bit
  register cannot hold (outside -3276.8 to 3276.7, NaN or infinity) is refused
  with VALUE_OUT_OF_RANGE. A write the slave does not acknowledge is retried
  one poll cycle later.
- `--mode vn` refuses a `--deviceID` that collides with a virtual device.
- **Network Port objects** created by the stack are named ("Vermilion 2" on the
  gateway, "Vermilion" in each virtual device) instead of reading
  "undefined".
- **Automated self-tests** under `tests/`, in both modes: discovery, point
  mapping and priorities, offline and recovery behaviour, and routing.
- **Known limitations** (both in the stack, listed in `TODO.md`): an offline
  virtual device cannot be made fully silent to requests (H.2.2.1), and
  I-Am-Router-To-Network answering Who-Is-Router-To-Network is unicast
  (cl. 6.4.2).

### Removed

- The template objects that mapped to nothing: Binary Input 1, Multi-State
  Input 1 and Multi-State Output 1. Analog Input 1, Analog Output 1 and Binary
  Output 1 remain, mapped to slave 1 (instances 2 and 3 map to slaves 2 and 3).
- The single constant virtual device 389119 "Chipkin Example B-GW (virtual)".
  `--mode vn` replaces it with one live virtual device per slave.

### Changed

- **Segmentation is supported** (`segmented-both`, 16 segments, 5000 ms segment
  timeout) on the gateway and every virtual device; it was
  `no-segmentation`. `docs/PICS.md` updated.
- **Protocol_Revision** is 30.
- **Up and down keys** nudge the simulated Boiler's sensor; Analog Input 1
  follows on the next poll.
- **NM-RC-B is claimed**: Annex K.7.1 makes it mandatory for GW-VN-B, and the
  documentation no longer says the example lacks it.
- **Device renamed** from "Rainbow" to "Chipkin Example B-GW" so examples from
  this series can be told apart on one network.
- **Build** uses the stack's source mode by default
  (`cmake -B build -S .` then `cmake --build build --config Release`); no
  prebuilt static library step is needed.
- **Documentation** restructured into README, `TUTORIAL.md` and `docs/PICS.md`
  (covering both modes).
- Vendored `common/` updated to 3.3.0.

### Fixed

- **`Application_Software_Version` and `Firmware_Revision`** were hard-coded
  and stale on both the gateway and the virtual device; they now follow the
  example and stack versions.

## [1.0.0] - 2026-09-15

Built on CAS BACnet Stack 6.x (`abd4cee1`, 6.0.21).

### Added

- **Initial B-GW (Gateway) example**: a device that represents a non-BACnet
  device as a virtual BACnet device on a virtual network behind it. BIBBs
  DS-RP-B, DS-WP-B, DM-DDB-B, DM-DOB-B, DM-DCC-B and GW-VN-B.
- **Gateway device** (389019) with Analog, Binary and Multi-State Inputs and
  commandable Outputs, plus Network Port 1.
- **Virtual device** (389119) on virtual network 100 with its own Analog
  Input 1.
- **`r` key** re-sends I-Am for both devices.
