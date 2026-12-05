#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# Public-domain example code (CC0) - see ../LICENSE.
"""DM-DCC-B: DeviceCommunicationControl on the gateway, with a password (--dcc-password).

    python3 tests/dcc_test.py --mode eo|vn [--exe build/BACnetExampleBGW] [--port 47890]

Cl. 16.1.1.3.1: "If the 'Password' parameter is invalid or absent when a password is
required ... an Error-PDU with 'Error Class' = SECURITY and 'Error Code' =
PASSWORD_FAILURE shall be issued." Cl. 16.1.2: with DISABLE_INITIATION "the responding
BACnet-user shall discontinue the initiation of messages except for I-Am requests
issued in accordance with the Who-Is service procedure" - it stops initiating, and
keeps answering. The plain DISABLE (stop answering too) is deprecated, and a device at
Protocol_Revision 30 refuses it. The gateway Device answers DeviceCommunicationControl
in both modes; the virtual devices of --mode vn do not claim it.

What a management station sees:

    1. When it fails: DISABLE_INITIATION with a wrong password, and with none ->
       SECURITY / PASSWORD_FAILURE each time; the deprecated DISABLE with the right
       password -> SERVICES / SERVICE_REQUEST_DENIED. The gateway still answers.
    2. DISABLE_INITIATION with the right password -> SimpleACK, and the console says
       so; a ReadProperty and a Who-Is are still answered ("disable initiation", not
       "disable").
    3. ENABLE with the right password -> SimpleACK; the gateway answers as before.
    4. Started without --dcc-password, the gateway requires none: a request with no
       password is accepted.

Exit code 0 = every check passed.
"""
import sys

import gw_setup as setup
from gw_setup import wiretest
from wiretest import alarm, record

DEVICE_INSTANCE = setup.GATEWAY_DEVICE_INSTANCE
PASSWORD = "olive"   # started with --dcc-password olive
DCC_DISABLE = 1      # deprecated (cl. 16.1.1.1.2); not in the shared harness
ERROR_CODE_SERVICE_REQUEST_DENIED = 29
SECURITY_PASSWORD_FAILURE = (alarm.ERROR_CLASS_SECURITY, alarm.ERROR_CODE_PASSWORD_FAILURE)
SERVICES_SERVICE_REQUEST_DENIED = (alarm.ERROR_CLASS_SERVICES, ERROR_CODE_SERVICE_REQUEST_DENIED)
RETRIES = 2          # an unanswered Who-Is is sent again


def dcc(client, port, enable_disable, password=None):
    return client.request(lambda invoke_id: alarm.device_communication_control_request(
        invoke_id, enable_disable, password), port, timeout=1.0)


def answers(client, port):
    """True if the gateway still answers a ReadProperty (its Device's Object_Name)."""
    return client.read_property(port, wiretest.OBJECT_TYPE_DEVICE, DEVICE_INSTANCE,
                                wiretest.PROPERTY_OBJECT_NAME, timeout=1.0).ok


def who_is_answered(client, port):
    """True if a Who-Is for the gateway gets an I-Am (asked up to 1 + RETRIES times)."""
    for _ in range(1 + RETRIES):
        client.frames.clear()
        client.send(wiretest.bvlc(wiretest.npdu(wiretest.who_is(DEVICE_INSTANCE, DEVICE_INSTANCE))), port)
        if client.wait_for(lambda frame: wiretest.i_am_device_instance(frame.payload) == DEVICE_INSTANCE,
                           1.0) is not None:
            return True
    return False


def with_password(args, client):
    gateway = setup.start_gateway(args, "gateway-dcc", options=["--dcc-password", PASSWORD])
    try:
        output = gateway.output()
        record("Started with --dcc-password: the console says a password is required (and not what it is)",
               "requires a password (--dcc-password)" in output and PASSWORD not in output)

        # 1. When it fails.
        answer = dcc(client, args.port, alarm.DCC_DISABLE_INITIATION, "wrong")
        record("When it fails: DISABLE_INITIATION, wrong password -> SECURITY / PASSWORD_FAILURE",
               answer.error == SECURITY_PASSWORD_FAILURE, answer.describe())
        answer = dcc(client, args.port, alarm.DCC_DISABLE_INITIATION)
        record("When it fails: DISABLE_INITIATION, no password -> SECURITY / PASSWORD_FAILURE",
               answer.error == SECURITY_PASSWORD_FAILURE, answer.describe())
        answer = dcc(client, args.port, DCC_DISABLE, PASSWORD)
        record("When it fails: DISABLE (deprecated), right password -> SERVICES / SERVICE_REQUEST_DENIED",
               answer.error == SERVICES_SERVICE_REQUEST_DENIED, answer.describe())
        record("... and after the refusals the gateway still answers a ReadProperty", answers(client, args.port))

        # 2. Disable initiation: still answering.
        answer = dcc(client, args.port, alarm.DCC_DISABLE_INITIATION, PASSWORD)
        record("DISABLE_INITIATION with the right password -> SimpleACK", answer.ok, answer.describe())
        record("... the console shows the request",
               "DeviceCommunicationControl: disable-initiation" in gateway.output())
        record("... a ReadProperty is still answered", answers(client, args.port))
        record("... a Who-Is is still answered with an I-Am (cl. 16.1.2 exempts it)",
               who_is_answered(client, args.port))

        # 3. Enable.
        answer = dcc(client, args.port, alarm.DCC_ENABLE, PASSWORD)
        record("ENABLE with the right password -> SimpleACK", answer.ok, answer.describe())
        record("... the console shows the request", "DeviceCommunicationControl: enable" in gateway.output())
        record("... and the gateway answers a ReadProperty", answers(client, args.port))
    finally:
        gateway.stop()
        if not all(wiretest.results.RESULTS):
            gateway.keep_log()


def without_password(args, client):
    gateway = setup.start_gateway(args, "gateway-nodcc")
    try:
        answer = dcc(client, args.port, alarm.DCC_ENABLE)
        record("Started without --dcc-password: ENABLE with no password -> SimpleACK (none required)",
               answer.ok, answer.describe())
    finally:
        gateway.stop()
        if not all(wiretest.results.RESULTS):
            gateway.keep_log()


def main():
    args = setup.parser(__doc__).parse_args()
    client = wiretest.Client()
    try:
        with_password(args, client)
        without_password(args, client)
    finally:
        client.close()
    return wiretest.summary()


if __name__ == "__main__":
    sys.exit(main())
