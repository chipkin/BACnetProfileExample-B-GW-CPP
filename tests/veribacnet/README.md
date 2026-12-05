# VeriBACnet Project

This folder is the **VeriBACnet Project** for the BACnet B-GW (Gateway) C++
example. VeriBACnet is Chipkin's BACnet conformance tool; it runs the BTL test
plan (ANSI/ASHRAE 135.1) against a running BACnet device. The files here
describe this example the way VeriBACnet's desktop app saves a project: which
device to test, what that device is, and which tests apply to it. You can open
the project in the app, or run it from the command line.

Nothing in here is needed to build or run the example itself.

## Which mode each project tests

The example runs as one of two gateways (`--mode eo` or `--mode vn`, see the
top-level README), and they are different devices on the wire, so each mode
gets its own project:

| Project | Mode | Start the example with |
|---|---|---|
| `b-gw-cpp-eo` | GW-EO-B (the default): the three foreign devices' data are objects in the gateway, Device 389019 | `--mode eo` |
| `b-gw-cpp-vn` | GW-VN-B: each foreign device is a virtual device (389119-389121) on virtual network 100 behind the gateway | `--mode vn` |

Both projects test the gateway device, 389019. In `--mode vn` the virtual
devices are reached only through the gateway's virtual network (DNET 100), and
the test tool addresses one device on its own network, so the virtual devices'
objects (and the writable outputs on them) are not measured by the
`b-gw-cpp-vn` project; the example's own Wire Tests (`tests/mapping_test.py`,
`tests/router_test.py`) cover them.

## What is in the project

Each project is a set of files with the project's id as their prefix
(`<id>` below is `b-gw-cpp-eo` or `b-gw-cpp-vn`):

| File | What it is |
|---|---|
| `<id>.project.json` | The project: its name and id, the device to test (address 127.0.0.1, UDP port 47841, device instance 389019), the profile (B-GW), and the list of selected tests. It names the other files. |
| `<id>.iut-description.json` | What the tests expect the device to be: its identity strings, the services and object types it supports, its segmentation and maximum APDU size, its objects, and the BIBBs it claims. Written from this example's `docs/PICS.md`, `docs/objects.json` and `main.cpp`. |
| `<id>.device-model.json` | The desktop app's view of the same device: the claimed BIBBs, the EPICS header (profile, product description), and the test settings. |
| `<id>.tpi` | The EPICS (the device's capabilities statement), consistent with `docs/PICS.md`, as the device answers in that project's mode. |
| `<id>.device-snapshot.json` | What VeriBACnet read from the running example in that project's mode (its objects and properties). The device's own network settings (IP address, subnet mask, gateway, DNS server, MAC address and the like) are replaced by the text `host-specific (not recorded)`. |

The files contain no machine names and no absolute paths, and the target is
always `127.0.0.1`. In the EPICS, a property shown as `?` is one whose value
changes while the device runs, or one the tool could not decode.

If you change what the example does (a new object, a new service, a different
identity string), change these files to match, the same way you would update
`docs/PICS.md`.

## How to re-run it

1. Build the example (see the top-level README).
2. Start it on UDP port 47841 with device instance 389019, from the root of
   this repository, in the mode of the project you want to run:

   ```
   build\Release\BACnetExampleBGW.exe --port 47841 --deviceID 389019 --mode eo
   build\Release\BACnetExampleBGW.exe --port 47841 --deviceID 389019 --mode vn
   ```

   The first line is for `b-gw-cpp-eo`, the second for `b-gw-cpp-vn`. Wait
   until it prints `FYI: Device 389019 ("Chipkin Example B-GW") ready.`
   Use port 47841, not the standard 47808, so the test does not collide with
   other BACnet software on the machine. Started without `--dcc-password`, the
   example requires no DeviceCommunicationControl password, and the projects carry none. Leave it
   running.
3. In a second terminal, from the root of this repository:

   ```
   VeriBACnet.exe --cli run --project tests/veribacnet/b-gw-cpp-eo.project.json
   VeriBACnet.exe --cli run --project tests/veribacnet/b-gw-cpp-vn.project.json
   ```

   (the one that matches the mode you started).
4. Stop the example when the run has finished.

VeriBACnet does not start or stop the example; you do.

## Where the results go

Each run writes its own **Results Folder**: the report (`report.md` and
`report.json`), the findings (`findings.json`), a summary of the run
(`run.json`), and the evidence for every test (a packet capture and a decoded
wire log). By default it is a new, time-stamped folder under
`tests/veribacnet/veribacnet-output/`. Pass `--out-dir <folder>` to put it
somewhere else. The evidence holds the IP addresses of the machine that ran
the test, so do not commit it or publish it.

## What "BTL-clean" means

A run executes the BTL tests that apply to this example's profile and BIBBs.
The example is **BTL-clean** when, on the transport tested, no failure or error
is the example's own fault, every other failure or error is tracked, and every
skipped test has a stated reason (for example, it needs hardware the example
does not simulate). Each failure, error or coverage gap is recorded as a
**Finding**, so a result that is not clean tells you exactly what to look at.

BTL-clean is a statement about this tool's test run. It is not BTL
certification, which is granted by a BACnet Testing Laboratory; the example
has not been submitted for certification.
