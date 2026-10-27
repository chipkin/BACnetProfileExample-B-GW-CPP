# TODO / known gaps

Every gap below is outside this example - in the CAS BACnet Stack - and each is
reported on every Wire Test run as a `[KNOWN GAP]` line (`tests/`), so the day
one is fixed the test says so (`[GAP CLOSED]`): then turn it into a counted
check and delete its entry here.

Verified 2026-10-27 against the pinned stack, `6.x` @ `69b6249f` (reports 6.0.23;
earlier `64b2cfac`),
which also carries the customer-build link fix
([#3850](https://github.com/chipkin/cas-bacnet-stack/issues/3850)) that held the pin at
`e6de4ffd`. Neither gap below closed at this pin.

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
    refuses the same instance "for the life of the process" (its own doc
    comment). A device that comes back online could never be re-added.
  - `BACnetStack_SetServiceEnabled(..., SERVICE_READ_PROPERTY, false)` makes
    the stack answer with a Reject (unrecognized service) - an answer.
  - No `GetProperty*` callback return value means "drop this request".
- So today the virtual device keeps answering ReadProperty from the cache, with
  Reliability `communication-failure` and the FAULT flag. The Wire Test
  reports `[KNOWN GAP] slave offline: virtual device 389121 stays silent to a
  ReadProperty (Annex H.2.2.1)`.

Needs a stack export - filed as [#3932](https://github.com/chipkin/cas-bacnet-stack/issues/3932) (related: [#2873](https://github.com/chipkin/cas-bacnet-stack/issues/2873)).

## I-Am-Router-To-Network answering Who-Is-Router-To-Network is unicast (cl. 6.4.2)

Cl. 6.4.2: I-Am-Router-To-Network "shall always be transmitted with a broadcast
MAC address". The stack's virtual router answers Who-Is-Router-To-Network with
an I-Am-Router-To-Network sent to the requester only. The content (network 100)
is right. The same stack defect B-RTR reports for physical routing. Filed as
[#3931](https://github.com/chipkin/cas-bacnet-stack/issues/3931).
`tests/router_test.py --mode vn` reports it; the start-up and `r`-key
announcements, which `main.cpp` sends itself with an explicit broadcast
address, are broadcast correctly.

## Related tracked items (references for support)

- **The I-Am-Router-To-Network reply is sent to the requester, not broadcast
  (`--mode vn`).** Besides the stack defect above, `common/`'s helper sends a
  frame marked "broadcast" to the address it was given; a fix in the shared helper
  waits on a stack decision. (ref: `chipkin/chipkin-bacnet-testing-tool#698`,
  `chipkin/cas-bacnet-stack#4014`)
- **`--mode vn` has writable outputs only on the virtual devices** behind network
  100, not on the gateway Device itself, so a BTL DS-WP-B check run against the
  gateway's address finds nothing to write. (ref: `chipkin/chipkin-bacnet-testing-tool#361`)
- **Clause 10 conformance rows for GW-VN-B and NM-RC-B** (34 rows) need fixtures
  that cannot be derived from a customer project. (ref: `chipkin/chipkin-bacnet-testing-tool#735`)
- **`--mode eo`, GW-EO-B 9.18.1.9** is an operator-driven step.
  (ref: `chipkin/chipkin-bacnet-testing-tool#696`)
- **The gateway answers Who-Is, ReadProperty and Who-Is-Router-To-Network while
  DeviceCommunicationControl has disabled initiation**; it sends nothing
  unsolicited in that state (a one-shot start-up I-Am only).
  (ref: `chipkin/chipkin-bacnet-testing-tool#355`)
