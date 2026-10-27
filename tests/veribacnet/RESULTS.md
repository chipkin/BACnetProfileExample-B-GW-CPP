# VeriBACnet results

The latest VeriBACnet run of each of this folder's projects, summarised by hand
from that run's `report.json`, one section per mode (see [README.md](README.md)
for the two projects). The runs' own Results Folders (reports, packet captures,
wire logs) are not published: they hold the testing machine's network
addresses.

## `--mode eo` (project `b-gw-cpp-eo`)

| | |
|---|---|
| Date | 2026-10-27 |
| Example | BACnet B-GW (Gateway) Example - C++ v2.0.0 (`common/` 3.5.0), CAS BACnet Stack `6.x` @ `69b6249f` (6.0.23.0) |
| Mode | **`--mode eo`** (GW-EO-B: the three foreign devices' data are objects in the gateway, Device 389019) |
| Profile | B-GW (Gateway) |
| Transport | BACnet/IP, UDP port 47841 |
| VeriBACnet | 0.20.0 (its test device uses CAS BACnet Stack 6.0.23.0) |
| Test plan | 64 BTL tests (ANSI/ASHRAE 135.1-2023) selected for the B-GW profile |
| Result | **41 PASS · 0 FAIL · 0 ERROR · 23 SKIP** |

**Judged BTL-clean on BACnet/IP, in `--mode eo`, with a star**: nothing failed,
and every skipped test has a stated reason. The star means one function the
example claims was not measured by VeriBACnet in this run (below). See "What
BTL-clean means" in [README.md](README.md). This is not BTL certification.

**Measured coverage:** 41 of the 64 selected tests ran, and all passed. Of the
23 skipped, none waits on VeriBACnet, 5 need an operator (the gateway's
offline-device read test, and changing the gateway's name or instance, which
means restarting it with `--deviceName` / `--deviceID`), and 18 do not apply to
this device (no ReadPropertyMultiple or ReadRange, no writable REAL with a
restricted range, no writable fixed-size array, no writable non-commandable
value, objects are neither created nor deleted, three
DeviceCommunicationControl tests apply only to devices older than this one's
Protocol_Revision, and four disable-initiation tests are skipped by the test
plan's own condition: see below).

**Measured now:** ReadProperty (all 8 tests), WriteProperty (7.2.2, 9.22.1.2,
9.22.2.1, 9.22.2.3 and 9.22.2.9 passed), command prioritization on the
gateway's Analog and Binary Outputs (Relinquish_Default and the 16-slot
Priority_Array), Who-Is (9 of 9), Who-Has (15 of 17; the other 2 need an
operator) and the refusal of the deprecated DeviceCommunicationControl DISABLE.

**DeviceCommunicationControl disable-initiation (DM-DCC-B):** the project says
the gateway initiates only I-Am and I-Have. The gateway sends one I-Am at
start-up (and when you press `r`), no periodic I-Am, and answers Who-Has with
an I-Have; BACnet lets a device keep sending those while initiation is
disabled, so the test plan's own skip condition applies to the four
disable-initiation tests. The example's wire probe agrees: with initiation
disabled it still answers Who-Is and ReadProperty and sends nothing unsolicited.

**Not measured yet:**
- **The gateway function (GW-EO-B)**: its one test reads an object while its
  foreign device is offline, and needs an operator to take the device offline,
  so it does not run in an unattended run. The example's own Wire Test
  (`tests/failure_mode_test.py --mode eo`) covers it: with the Boiler offline,
  its three objects still answer reads, with Reliability
  `communication-failure` and the FAULT flag.

## `--mode vn` (project `b-gw-cpp-vn`)

| | |
|---|---|
| Date | 2026-10-27 |
| Example | as above |
| Mode | **`--mode vn`** (GW-VN-B: virtual devices 389119-389121 on virtual network 100 behind the gateway, Device 389019, which is a virtual router) |
| Profile | B-GW (Gateway) |
| Transport | BACnet/IP, UDP port 47841 (the gateway) |
| VeriBACnet | 0.20.0 |
| Test plan | 91 BTL tests selected for the B-GW profile (57 before the test tool followed the Test Plan's cross-references to the routing tests) |
| Result | **35 PASS · 0 FAIL · 0 ERROR · 56 SKIP**, and 4 coverage gaps |

**Judged BTL-clean on BACnet/IP, in `--mode vn`, with a star**: nothing failed,
every skipped test has a stated reason, and the coverage gaps are the test
tool's (below). The star means several functions the example claims were not
measured by VeriBACnet in this run.

**Measured coverage:** 35 of the 91 selected tests ran, and all passed. Of the
56 skipped, 41 wait on VeriBACnet (the 7 WriteProperty tests, because the
writable outputs are on the virtual devices, which the test tool cannot yet
address behind the gateway; and the 34 routing tests, which the test tool
cannot yet run against a gateway it did not ship), 4 need an operator, and 11
do not apply (as for `--mode eo`, including the four disable-initiation tests).

**Measured now:** the gateway device itself: ReadProperty (all 8 tests), Who-Is
(9 of 9), Who-Has (15 of 17) and the refusal of the deprecated
DeviceCommunicationControl DISABLE.

**Not measured yet:**
- **The virtual devices and their objects (DS-RP-B / DS-WP-B on 389119-389121)**:
  reaching them needs the test tool to address a device on network 100 through
  the gateway.
- **The virtual network gateway and router function (GW-VN-B, NM-RC-B)**: the
  test tool now selects the BTL virtual-routing tests for this profile, but
  every one of them skips: they need test data that describes a router, and
  some need the test device on two networks.

The example's own Wire Tests cover these on the wire (`tests/mapping_test.py`,
`tests/router_test.py`, `tests/failure_mode_test.py`, each with `--mode vn`).
Two known gaps are listed in the top-level README: an offline virtual device
still answers reads (the stack has no way to silence it), and the
I-Am-Router-To-Network reply to a directed Who-Is-Router-To-Network reaches
only the requester.
