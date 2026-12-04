# TODO / known gaps

Both gaps below are outside this example - in the CAS BACnet Stack, or in the
series' shared `common/` helper - and each is reported on every Wire Test run as
a `[KNOWN GAP]` line (`tests/`), so the day one is fixed the test says so
(`[GAP CLOSED]`): then turn it into a counted check and delete its entry here.
Where a line has a `ref:` tag, quote it when you contact Chipkin support.

Verified 2026-11-01 at v2.1.1 against stack `6.x` @ `1e7dffe2b` (reports
6.0.23): the Wire Tests still report both gaps below.

## `--mode vn`: an offline virtual device cannot be made silent (Annex H.2.2.1) - blocked

Annex H.2.2.1 (135-2024): "communication timeout errors between the gateway and
the non-BACnet device shall not result in the gateway returning an error,
abort, or reject PDU in response to BACnet requests directed to the non-BACnet
device. Instead, the gateway shall remain silent." and "When a gateway has
determined that a non-BACnet device is offline, it shall also not send I-Am or
I-Have requests on behalf of that device."

- The second sentence is done: `main.cpp` switches the virtual device's Who-Is
  and Who-Has off (`BACnetStack_SetServiceEnabled`) while its slave is
  offline, and back on when it returns. `tests/failure_mode_test.py --mode vn`
  checks it.
- The first is **not possible through the customer interface**:
  - `BACnetStack_RemoveDevice` is one-way - the stack keeps the virtual
    device's router mapping, so `BACnetStack_AddDeviceToVirtualNetwork`
    refuses the same instance for the life of the process. A device that
    comes back online could never be re-added.
  - `BACnetStack_SetServiceEnabled(..., SERVICE_READ_PROPERTY, false)` makes
    the stack answer with a Reject (unrecognized service) - an answer.
  - No `GetProperty*` callback return value means "drop this request".
- So today the virtual device keeps answering ReadProperty from the cache, with
  Reliability `communication-failure` and the FAULT flag - honest, but not the
  silence the clause asks for. The Wire Test reports `[KNOWN GAP] slave
  offline: virtual device 389121 stays silent to a ReadProperty (Annex H.2.2.1)`.

Needs a stack export, tracked by the stack team. (ref: stack #3932)

## I-Am-Router-To-Network answering Who-Is-Router-To-Network is unicast (cl. 6.4.2)

Cl. 6.4.2: I-Am-Router-To-Network "shall always be transmitted with a broadcast
MAC address". The stack's virtual router answers Who-Is-Router-To-Network with
a frame it marks as a broadcast but addresses to the requester, and the shared
`common/` helper sends such a frame to that one address, as a unicast. The
content (network 100) is right. `tests/router_test.py --mode vn` reports it; the
start-up and `r`-key announcements, which `main.cpp` sends itself with an
explicit broadcast address, are broadcast correctly. Fix: change `common/`, then
copy it into every example.

## Open limits of the example

- **`--mode vn` has writable outputs only on the virtual devices** behind network
  100, not on the gateway Device itself, so a test tool that writes to the
  gateway's own address finds nothing to write.
- **The gateway answers Who-Is, ReadProperty and Who-Is-Router-To-Network while
  DeviceCommunicationControl has disabled initiation**; it sends nothing
  unsolicited in that state (a one-shot start-up I-Am only).
- **Annex H.2.3.2's "should support initiation of event notifications"** for a
  foreign device's fault is not implemented: the fault shows in Reliability and
  Status_Flags only.
