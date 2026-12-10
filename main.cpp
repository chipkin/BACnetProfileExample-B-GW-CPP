// SPDX-License-Identifier: CC0-1.0
// Public-domain example code (CC0) - see LICENSE. The CAS BACnet Stack itself is
// a separate, commercially licensed product and is not covered by CC0.
// =============================================================================
// BACnet Profile Example - B-GW (Gateway) - C++
//
// A B-GW connects a non-BACnet network into a BACnet internetwork (135-2024
// Annex L.7.2). What a B-GW is for, in one sentence:
//
//     The gateway polls devices on a foreign (non-BACnet) bus and presents
//     their data as BACnet objects - reads follow the foreign values, writes
//     are carried through to the foreign devices, and a foreign device that
//     stops answering is reported, not hidden.
//
//   https://bacnetstack.com/documentation/profiles/b-gw/
//   https://bacnetstack.com/documentation/guides/virtual-devices/
//
// The foreign bus here is simulated (simulation/SimulatedForeignBus.cpp):
// three pretend field devices ("slaves") with a Modbus-style register map,
// each with its own poll cycle, response latency and a drifting sensor. The
// gateway only ever talks to it through ForeignBus.h - THE SEAM. A real
// product replaces the simulation with its own driver behind the same seam:
// Modbus TCP or RTU, a PLC's native protocol, a vendor serial protocol...
//
// The register map (every slave has the same one; see SimulatedForeignBus.h):
//
//     unit  slave          input register 0      holding register 0     coil 0
//     1     Boiler         supply temperature    supply setpoint        burner enable
//     2     Air Handler    discharge temperature discharge setpoint     fan enable
//     3     Chiller        chilled-water temp.   chilled-water setpoint compressor enable
//     (temperatures are degrees Celsius x 10 - 652 = 65.2 C)
//
// Annex L.7.2: "There are two types of B-GW devices, those that represent
// non-BACnet devices as a network of virtual BACnet devices, and those that
// represent non-BACnet devices as BACnet objects." This one example is
// either, picked at start-up with --mode:
//
//   --mode eo  (the default) - GW-EO-B, Annex K.7.2 / H.1.1.3. Every slave's
//              data becomes objects INSIDE the gateway device:
//                  Analog Input  n  "Bronze n"      <- slave n input register 0
//                  Analog Output n  "Chartreuse n"  -> slave n holding register 0
//                  Binary Output n  "Fuchsia n"     -> slave n coil 0
//              (instance 1 is plain "Bronze" etc.; the examples in this series
//              name their objects after colours).
//              A slave that stops answering: the three objects keep answering
//              reads from the cache, with Reliability = COMMUNICATION_FAILURE
//              and the FAULT flag set in Status_Flags (Annex H.2.3.2).
//
//   --mode vn  - GW-VN-B, Annex K.7.1 / H.1.1.1. Every slave becomes its own
//              VIRTUAL BACnet device on virtual network 100 behind the
//              gateway, which appears to the network as a router (NM-RC-B):
//                  Device 389119 + n - 1  "Chipkin Example B-GW (Boiler)" ...
//                      Analog Input 1 "Bronze", Analog Output 1 "Chartreuse",
//                      Binary Output 1 "Fuchsia" - mapped as above.
//              A slave that stops answering: its virtual device stops
//              answering Who-Is (no I-Am on its behalf - H.2.2.1). H.2.2.1
//              also requires the virtual device to stay SILENT to requests
//              directed to it; the stack has no customer export for that yet,
//              so reads are still answered (cached value, Reliability =
//              COMMUNICATION_FAILURE + FAULT flag). That gap is in TODO.md.
//
// BIBBs (Annex L.7.2): DS-RP-B, DS-WP-B, DM-DDB-B, DM-DOB-B, DM-DCC-B, plus
// GW-EO-B (--mode eo) or GW-VN-B and the NM-RC-B it requires (--mode vn).
//   https://bacnetstack.com/documentation/bibbs/gw-eo-b/
//   https://bacnetstack.com/documentation/bibbs/gw-vn-b/
//
// Outputs are COMMANDABLE with a full 16-slot Priority_Array (Annex H.2.1.3).
// The winning value is written through to the slave asynchronously: the
// WriteProperty gets its Result(+) at once, before the slave has the value
// (write caching, Annex H.2.1.1), and the gateway retries until it lands -
// including when an offline slave comes back.
//
// Interactive keys: h help, q quit, up/down nudge the simulated Boiler's
// sensor by 1.1 C (Analog Input 1 follows on the next poll), k kill / revive
// the simulated Boiler (a foreign device that stops answering), r re-send
// I-Am-Router-To-Network (--mode vn) or the gateway's I-Am (--mode eo).
// Command line: --mode eo|vn, --port <n>, --deviceID <n> (the gateway's
// instance; in --mode vn the virtual devices are fixed at 389119..389121),
// --deviceName <text> (the gateway's Object_Name; the virtual devices' names
// are built from it), --dcc-password <text> (the DeviceCommunicationControl
// password; default none), --xml. --help lists them all.
// =============================================================================

#include "CASExampleHelper.h"
#include "CASBACnetStackExampleConstants.h"
#include "CASBACnetStackAdapter.h" // the CAS BACnet Stack C API (BACnetStack_*); call
                                    // LoadBACnetFunctions() before any BACnetStack_* call -
                                    // see the top of main() below.
#include "ForeignBus.h"                      // THE SEAM to the non-BACnet network
#include "simulation/SimulatedForeignBus.h"  // simulation only: the 'k' and up/down keys
#include "simulation/SimulationControl.h"    // simulation only: the Wire Tests' back door

#include <chrono>
#include <stdio.h>
#include <string.h>
#include <string>

#if defined(_WIN32)
#include <windows.h> // Sleep()
#else
#include <unistd.h>  // usleep()
#endif

using namespace CASBACnetStackExampleConstants;

// -----------------------------------------------------------------------------
// 1. Configuration: the gateway's identity, its mode and the virtual network
// -----------------------------------------------------------------------------
static const char* APP_NAME = "BACnet B-GW (Gateway) Example - C++";
static const char* APP_VERSION = "2.2.0\";

// Which kind of gateway this run is (Annex L.7.2 allows either).
enum class GatewayMode {
    EmbeddedObjects, // --mode eo: GW-EO-B, the slaves' data are objects in the gateway
    VirtualNetwork   // --mode vn: GW-VN-B, each slave is a virtual device on a virtual network
};
static GatewayMode g_mode = GatewayMode::EmbeddedObjects;

// The GATEWAY device instance. BACnet requires this to be configurable, so it
// defaults to 389019 and can be overridden on the command line with
// --deviceID. Keep it configurable in your product: it must be unique across
// the internetwork.
static uint32_t g_deviceInstance = 389019;

// --mode vn: the virtual devices are 389119, 389120, 389121 - the gateway's
// number + 100 and up. NOT moved by --deviceID.
// CHANGE BEFORE YOU SHIP: each must be unique across the whole internetwork.
static const uint32_t FIRST_VIRTUAL_DEVICE_INSTANCE = 389119;

// --mode vn: the virtual network the virtual devices live on, and the Network
// Port object instance the stack creates for it. Not a real, wire-configured
// network: it exists only inside this process.
//   https://bacnetstack.com/documentation/api-reference/routing/
// CHANGE BEFORE YOU SHIP: unique among every network number on the internetwork.
static const uint16_t VIRTUAL_NETWORK_NUMBER = 100;
static const uint32_t VIRTUAL_NETWORK_PORT_INSTANCE = 2; // "Network Port 1" (Vermilion) is 1

// ---- Device identity: CHANGE ALL OF THIS BEFORE YOU SHIP --------------------
// Everything in this block is read by clients and shown to the operator in every
// discovery tool on the network. Left as-is, your product will appear on a real
// site announcing itself as a Chipkin demo. None of it is cosmetic:
// Object_Name must be unique across the BACnet internetwork, and Model_Name /
// Vendor_Identifier are what a building operator uses to identify your device.
// The full checklist for a new device:
//   https://bacnetstack.com/documentation/getting-started/new-device-checklist/
// -----------------------------------------------------------------------------

// Your BACnet Vendor Identifier. 389 = Chipkin Automation Systems; change this
// to YOUR company's vendor ID before shipping a product. Vendor IDs are assigned
// by ASHRAE - request one (free) at https://bacnet.org/assigned-vendor-ids/.
// The virtual devices share the gateway's vendor.
static const uint32_t VENDOR_IDENTIFIER = 389;

// The GATEWAY's Object_Name - the DEFAULT one. Object_Name MUST BE UNIQUE ACROSS
// THE BACNET INTERNETWORK (cl. 12.1.1.4) - two devices answering with the same
// Object_Name is a spec violation, and nothing on the wire flags it as an error.
// So it must be per-unit configurable, exactly like the instance: this example
// takes it at start-up with --deviceName <text> (common/ ParseDeviceNameArg, read
// into g_deviceName in main()); DEVICE_NAME is only what a unit announces when
// nobody configured it. The virtual devices' names (--mode vn) are built from
// g_deviceName, so they follow it. In your product, configure the name per unit
// (a serial number, DIP switches, a config file, or this argument).
static const char* DEVICE_NAME = "Chipkin Example B-GW";
static const char* g_deviceName = DEVICE_NAME; // --deviceName, or the default

static const char* DEVICE_DESCRIPTION_EO =
    "Chipkin CAS BACnet Stack example - B-GW (Gateway), GW-EO-B: the data of three devices "
    "on a SIMULATED foreign bus, as objects in this device.";
static const char* DEVICE_DESCRIPTION_VN =
    "Chipkin CAS BACnet Stack example - B-GW (Gateway), GW-VN-B: three devices on a "
    "SIMULATED foreign bus, as virtual BACnet devices on virtual network 100.";

static const char* VENDOR_NAME = "Chipkin Automation Systems";
static const char* MODEL_NAME = "CAS BACnet Stack Example - B-GW";
static const char* VIRTUAL_MODEL_NAME = "CAS BACnet Stack Example - B-GW (virtual device)";

// DeviceCommunicationControl password. A management station may include a password
// with a DeviceCommunicationControl request; the device accepts the command only if
// it matches. Empty = accept any request (no password required). The default is
// empty; `--dcc-password <string>` sets it at start-up (main() below). It crosses
// the wire in PLAINTEXT - a guard against accidents, not a security boundary. In
// your product, set it from your own configuration.
static const char* DEFAULT_DCC_PASSWORD = "";  // "" = no password required
static const char* g_dccPassword = DEFAULT_DCC_PASSWORD;

// Firmware_Revision names the stack's version (filled in main()); the
// Application_Software_Version is APP_VERSION.
static std::string g_firmwareRevision;

// The Network Port object for the gateway's BACnet/IP port.
static const uint32_t NETWORK_PORT_INSTANCE = 1;       // "Vermilion"
static uint8_t g_ipAddress[4] = { 0, 0, 0, 0 };
static uint8_t g_ipSubnetMask[4] = { 0, 0, 0, 0 };
static uint8_t g_ipDefaultGateway[4] = { 0, 0, 0, 0 };
static uint16_t g_bacnetIpUdpPort = 47808;

// Reliability (property 103) and the two values this gateway reports
// (BACnetReliability, cl. 21). The stack builds Status_Flags from it: any
// value other than NO_FAULT_DETECTED sets the FAULT flag.
static const uint32_t PROPERTY_IDENTIFIER_RELIABILITY = 103;
static const uint32_t RELIABILITY_NO_FAULT_DETECTED = 0;
static const uint32_t RELIABILITY_COMMUNICATION_FAILURE = 12;

static const uint32_t BACNET_PRIORITY_ARRAY_SIZE = 16;

// -----------------------------------------------------------------------------
// 2. The cache: what the gateway knows about each device on the foreign bus
//    https://bacnetstack.com/documentation/using-the-stack/serving-property-values/
//
// For every slave the gateway keeps a CACHE - the last value it read, the
// values BACnet clients have commanded - and the state of its conversation
// with that slave. BACnet requests are answered from the cache, never by
// waiting on the foreign bus (Annex H.2.1.4, H.2.3.2).
// -----------------------------------------------------------------------------

// A BACnet commandable value: a 16-slot Priority_Array plus a Relinquish_Default.
// Each slot is either null (relinquished) or holds a commanded value. The
// stack builds Priority_Array, Present_Value and Current_Command_Priority
// from what the callbacks below serve; the gateway resolves the same winner
// itself (WinningValue) to know what to write to the slave.
struct Commandable {
    bool isSet[BACNET_PRIORITY_ARRAY_SIZE];
    double value[BACNET_PRIORITY_ARRAY_SIZE];
    double relinquishDefault;
};

// One output's link to its foreign data point: what was last written there,
// and the write on the wire right now (if any).
struct WriteThrough {
    bool written;              // false = the slave may not hold the winning value yet
    double lastWrittenValue;
    uint32_t transactionId;    // 0 = no write in flight
    double inFlightValue;
    uint64_t retryAt;          // after a failed write, not before this time
};

struct GatewayedSlave {
    uint8_t unitId;                     // the slave's address on the foreign bus
    uint64_t pollPeriodMilliseconds;    // how often the gateway reads its sensor
    uint32_t virtualDeviceInstance;     // --mode vn only

    // The cache.
    double measuredTemperature;         // input register 0, in degrees C
    Commandable setpoint;               // Analog Output -> holding register 0 (degrees C)
    Commandable enable;                 // Binary Output -> coil 0 (0 inactive, 1 active)
    WriteThrough setpointLink;
    WriteThrough enableLink;

    // The conversation.
    bool online;                        // what the gateway BELIEVES (not what is true)
    uint32_t consecutiveFailedPolls;
    uint64_t nextPollAt;
    uint32_t pollTransactionId;         // 0 = no poll in flight
};

// The relinquish defaults match the slaves' starting setpoints and enables,
// so start-up writes leave each slave as it was.
static GatewayedSlave g_slaves[SimulatedForeignBus::SLAVE_COUNT] = {
    // unit, poll ms, virtual device,                     cache: temperature, setpoint, enable
    { 1, 500, FIRST_VIRTUAL_DEVICE_INSTANCE,     0.0, { { false }, { 0 }, 65.0 }, { { false }, { 0 }, 1.0 },
      { false, 0, 0, 0, 0 }, { false, 0, 0, 0, 0 }, true, 0, 0, 0 },
    { 2, 700, FIRST_VIRTUAL_DEVICE_INSTANCE + 1, 0.0, { { false }, { 0 }, 13.0 }, { { false }, { 0 }, 1.0 },
      { false, 0, 0, 0, 0 }, { false, 0, 0, 0, 0 }, true, 0, 0, 0 },
    { 3, 900, FIRST_VIRTUAL_DEVICE_INSTANCE + 2, 0.0, { { false }, { 0 }, 7.0 },  { { false }, { 0 }, 0.0 },
      { false, 0, 0, 0, 0 }, { false, 0, 0, 0, 0 }, true, 0, 0, 0 },
};

// A slave is declared offline after this many polls in a row go unanswered,
// so one lost frame on a noisy bus does not flap the BACnet objects into fault.
static const uint32_t OFFLINE_AFTER_FAILED_POLLS = 2;

// Each mapped point is one of three kinds - one per register-map column.
enum class PointKind { MeasuredTemperature, Setpoint, Enable };

static uint64_t NowMilliseconds() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

static uint8_t EffectivePriority(uint8_t priority) {
    return (priority >= 1 && priority <= BACNET_PRIORITY_ARRAY_SIZE) ? priority : 16;
}

static double WinningValue(const Commandable& command) {
    for (uint32_t slotIndex = 0; slotIndex < BACNET_PRIORITY_ARRAY_SIZE; ++slotIndex) {
        if (command.isSet[slotIndex]) {
            return command.value[slotIndex];
        }
    }
    return command.relinquishDefault;
}

// Which mapped point does a BACnet (device, object type, object instance) name?
// --mode eo: the gateway device's object instance n is slave n.
// --mode vn: the virtual device names the slave; every object is instance 1.
static GatewayedSlave* FindMappedPoint(uint32_t deviceInstance, uint16_t objectType,
                                       uint32_t objectInstance, PointKind* kind) {
    PointKind pointKind;
    if (objectType == OBJECT_TYPE_ANALOG_INPUT) {
        pointKind = PointKind::MeasuredTemperature;
    } else if (objectType == OBJECT_TYPE_ANALOG_OUTPUT) {
        pointKind = PointKind::Setpoint;
    } else if (objectType == OBJECT_TYPE_BINARY_OUTPUT) {
        pointKind = PointKind::Enable;
    } else {
        return NULL;
    }
    for (GatewayedSlave& slave : g_slaves) {
        const bool matches = (g_mode == GatewayMode::EmbeddedObjects)
            ? (deviceInstance == g_deviceInstance && objectInstance == slave.unitId)
            : (deviceInstance == slave.virtualDeviceInstance && objectInstance == 1);
        if (matches) {
            if (kind != NULL) {
                *kind = pointKind;
            }
            return &slave;
        }
    }
    return NULL;
}

static GatewayedSlave* FindVirtualDevice(uint32_t deviceInstance) {
    if (g_mode != GatewayMode::VirtualNetwork) {
        return NULL;
    }
    for (GatewayedSlave& slave : g_slaves) {
        if (slave.virtualDeviceInstance == deviceInstance) {
            return &slave;
        }
    }
    return NULL;
}

static Commandable* FindCommandable(uint32_t deviceInstance, uint16_t objectType, uint32_t objectInstance) {
    PointKind kind;
    GatewayedSlave* slave = FindMappedPoint(deviceInstance, objectType, objectInstance, &kind);
    if (slave == NULL) {
        return NULL;
    }
    if (kind == PointKind::Setpoint) {
        return &slave->setpoint;
    }
    if (kind == PointKind::Enable) {
        return &slave->enable;
    }
    return NULL;
}

static bool ReadPrioritySlot(const Commandable* command, uint32_t propertyIdentifier,
                             bool useArrayIndex, uint32_t propertyArrayIndex,
                             bool* slotIsSet, double* slotValue) {
    if (propertyIdentifier != PROPERTY_IDENTIFIER_PRIORITY_ARRAY || !useArrayIndex ||
        propertyArrayIndex < 1 || propertyArrayIndex > BACNET_PRIORITY_ARRAY_SIZE) {
        return false;
    }
    *slotIsSet = command->isSet[propertyArrayIndex - 1];
    *slotValue = command->value[propertyArrayIndex - 1];
    return true;
}

// The objects are named after colours, like every example in this series:
// instance 1 is "Bronze", instance n is "Bronze n". In --mode vn every object
// is instance 1.
static std::string MappedObjectName(PointKind kind, uint32_t objectInstance) {
    const char* colour = (kind == PointKind::MeasuredTemperature) ? "Bronze" :
                         (kind == PointKind::Setpoint) ? "Chartreuse" : "Fuchsia";
    if (objectInstance == 1) {
        return colour;
    }
    return std::string(colour) + " " + std::to_string(objectInstance);
}

// Description says where on the foreign bus the object's value lives.
static std::string MappedObjectDescription(const GatewayedSlave& slave, PointKind kind) {
    const char* what = (kind == PointKind::MeasuredTemperature) ? "input register 0 (measured temperature, C x 10)" :
                       (kind == PointKind::Setpoint) ? "holding register 0 (setpoint, C x 10)" :
                       "coil 0 (enable)";
    return std::string("SIMULATED foreign bus: ") + SimulatedForeignBus::SlaveName(slave.unitId) +
           " (unit " + std::to_string(slave.unitId) + ") " + what;
}

static std::string VirtualDeviceName(const GatewayedSlave& slave) {
    return std::string(g_deviceName) + " (" + SimulatedForeignBus::SlaveName(slave.unitId) + ")";
}

static std::string VirtualDeviceDescription(const GatewayedSlave& slave) {
    return std::string("Virtual BACnet device (GW-VN-B) for the ") + SimulatedForeignBus::SlaveName(slave.unitId) +
           " - unit " + std::to_string(slave.unitId) + " on a SIMULATED foreign bus behind Device " +
           std::to_string(g_deviceInstance) + ".";
}

// -----------------------------------------------------------------------------
// 3. The foreign bus: polling, write-through and offline detection
//
// Everything here goes through ForeignBus.h, the seam.
// -----------------------------------------------------------------------------

static void SetVirtualDeviceDiscoverable(const GatewayedSlave& slave, bool discoverable);
static void SendIAmForVirtualDevice(const GatewayedSlave& slave);

static void SlaveWentOffline(GatewayedSlave& slave) {
    slave.online = false;
    // Whatever was written may not have landed; write it again once the slave is back.
    slave.setpointLink.written = false;
    slave.enableLink.written = false;
    printf("GATEWAY: slave %u (%s) stopped answering - its objects now report Reliability "
           "COMMUNICATION_FAILURE + FAULT.\n", slave.unitId, SimulatedForeignBus::SlaveName(slave.unitId));
    if (g_mode == GatewayMode::VirtualNetwork) {
        SetVirtualDeviceDiscoverable(slave, false);
    }
}

static void SlaveCameBack(GatewayedSlave& slave) {
    slave.online = true;
    printf("GATEWAY: slave %u (%s) answers again - fault cleared.\n", slave.unitId,
           SimulatedForeignBus::SlaveName(slave.unitId));
    if (g_mode == GatewayMode::VirtualNetwork) {
        SetVirtualDeviceDiscoverable(slave, true);
        SendIAmForVirtualDevice(slave);
    }
}

static void ServicePoll(GatewayedSlave& slave, uint64_t now) {
    if (slave.pollTransactionId == 0) {
        if (now < slave.nextPollAt) {
            return;
        }
        slave.nextPollAt = now + slave.pollPeriodMilliseconds;
        slave.pollTransactionId = ForeignBus::StartRead(slave.unitId, ForeignBus::Table::InputRegister,
                                                        SimulatedForeignBus::INPUT_REGISTER_MEASURED_TEMPERATURE);
        return;
    }
    uint16_t registerValue = 0;
    const ForeignBus::Outcome outcome = ForeignBus::CheckTransaction(slave.pollTransactionId, &registerValue);
    if (outcome == ForeignBus::Outcome::Pending) {
        return;
    }
    slave.pollTransactionId = 0;
    if (outcome == ForeignBus::Outcome::Done) {
        slave.measuredTemperature = (int16_t)registerValue / 10.0; // C x 10, signed
        slave.consecutiveFailedPolls = 0;
        if (!slave.online) {
            SlaveCameBack(slave);
        }
        return;
    }
    ++slave.consecutiveFailedPolls;
    if (slave.online && slave.consecutiveFailedPolls >= OFFLINE_AFTER_FAILED_POLLS) {
        SlaveWentOffline(slave);
    }
}

// Keep one output's foreign data point equal to the BACnet winning value.
static void ServiceWriteThrough(GatewayedSlave& slave, const Commandable& command, WriteThrough& link,
                                ForeignBus::Table table, uint16_t address, double registerScale, uint64_t now) {
    if (link.transactionId != 0) {
        const ForeignBus::Outcome outcome = ForeignBus::CheckTransaction(link.transactionId, NULL);
        if (outcome == ForeignBus::Outcome::Pending) {
            return;
        }
        link.transactionId = 0;
        if (outcome == ForeignBus::Outcome::Done) {
            link.written = true;
            link.lastWrittenValue = link.inFlightValue;
            printf("GATEWAY: wrote %.1f to slave %u %s %u.\n", link.inFlightValue, slave.unitId,
                   ForeignBus::TableName(table), address);
        }
        if (outcome == ForeignBus::Outcome::Timeout) {
            // written stays false: try again, but not on every pass - a device that keeps
            // refusing a write (a real driver reports a Modbus exception the same way) would
            // otherwise be hammered. One poll cycle apart, and say so on the console.
            link.retryAt = now + slave.pollPeriodMilliseconds;
            printf("GATEWAY: write of %.1f to slave %u %s %u failed - retrying.\n", link.inFlightValue,
                   slave.unitId, ForeignBus::TableName(table), address);
        }
    }
    const double winningValue = WinningValue(command);
    if (!slave.online || now < link.retryAt || (link.written && link.lastWrittenValue == winningValue)) {
        return; // nothing to do - or nobody to tell until the slave is back
    }
    const long scaled = (long)(winningValue * registerScale + (winningValue < 0 ? -0.5 : 0.5));
    link.transactionId = ForeignBus::StartWrite(slave.unitId, table, address, (uint16_t)scaled);
    link.inFlightValue = winningValue;
}

static void ServiceForeignBus() {
    const uint64_t now = NowMilliseconds();
    ForeignBus::Service(now);
    for (GatewayedSlave& slave : g_slaves) {
        ServicePoll(slave, now);
        ServiceWriteThrough(slave, slave.setpoint, slave.setpointLink, ForeignBus::Table::HoldingRegister,
                            SimulatedForeignBus::HOLDING_REGISTER_SETPOINT, 10.0, now);
        ServiceWriteThrough(slave, slave.enable, slave.enableLink, ForeignBus::Table::Coil,
                            SimulatedForeignBus::COIL_ENABLE, 1.0, now);
    }
}

// -----------------------------------------------------------------------------
// 4. Property Get callbacks: answer a client's ReadProperty from the cache
//    https://bacnetstack.com/documentation/using-the-stack/serving-property-values/
//
// The stack calls these when a client reads a property, one callback per data
// type. Return true (and fill *value) for an (object, property) pair you serve,
// and false for anything else. Every callback dispatches on deviceInstance
// first: in --mode vn the three virtual devices all have an Analog Input 1, and
// only deviceInstance tells them apart (FindMappedPoint does it for all of them).
//
// A false return is not always an error on the wire. The stack answers an error
// only for the few properties it will not invent (Present_Value,
// Number_Of_States, Relinquish_Default, Local_Date, Local_Time). For any other
// property it substitutes a default: Object_Name "Object <type>,<instance>",
// Units no-units, otherwise a zero value. Required Device properties such as
// Max_APDU_Length_Accepted are answered that way, so do not end a callback with
// an error. The last argument, errorCode, is read only when you return false:
// set it only where this device knows the read is wrong (here, never: every
// callback below only declines).
//
// Adding a point? TUTORIAL.md "Adding a point to the register map" lists every
// edit, and why the result must be read back and compared.
// -----------------------------------------------------------------------------

bool GetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     float* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    PointKind kind;
    const GatewayedSlave* slave = FindMappedPoint(deviceInstance, objectType, objectInstance, &kind);
    if (slave == NULL) {
        return false;
    }
    if (kind == PointKind::MeasuredTemperature && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // The last value read - still served while the slave is offline (H.2.3.2:
        // "shall return values when read and not errors").
        *value = (float)slave->measuredTemperature;
        return true;
    }
    if (kind == PointKind::Setpoint) {
        bool slotIsSet = false;
        double slotValue = 0.0;
        if (ReadPrioritySlot(&slave->setpoint, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                             &slotIsSet, &slotValue)) {
            if (!slotIsSet) {
                return false; // the stack reports a relinquished slot as NULL
            }
            *value = (float)slotValue;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
            *value = (float)slave->setpoint.relinquishDefault;
            return true;
        }
    }
    return false;
}

bool GetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           uint32_t* value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    PointKind kind;
    const GatewayedSlave* slave = FindMappedPoint(deviceInstance, objectType, objectInstance, &kind);
    if (slave != NULL) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_RELIABILITY) {
            // Annex H.2.3.2: a communication error with the foreign device is shown
            // in Reliability, and through it (the stack builds Status_Flags from
            // Reliability) in the FAULT flag.
            *value = slave->online ? RELIABILITY_NO_FAULT_DETECTED : RELIABILITY_COMMUNICATION_FAILURE;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_UNITS && kind != PointKind::Enable) {
            *value = ENGINEERING_UNITS_DEGREES_CELSIUS;
            return true;
        }
        if (kind == PointKind::Enable) {
            bool slotIsSet = false;
            double slotValue = 0.0;
            if (ReadPrioritySlot(&slave->enable, propertyIdentifier, useArrayIndex, propertyArrayIndex,
                                 &slotIsSet, &slotValue)) {
                if (!slotIsSet) {
                    return false;
                }
                *value = (uint32_t)slotValue;
                return true;
            }
            if (propertyIdentifier == PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT) {
                *value = (uint32_t)slave->enable.relinquishDefault;
                return true;
            }
            if (propertyIdentifier == PROPERTY_IDENTIFIER_POLARITY) {
                *value = POLARITY_NORMAL;
                return true;
            }
        }
        return false;
    }
    if (deviceInstance == g_deviceInstance && objectType == OBJECT_TYPE_NETWORK_PORT &&
        objectInstance == NETWORK_PORT_INSTANCE && propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_MODE) {
        *value = BACNET_IP_MODE_NORMAL;
        return true;
    }
    return false;
}

bool GetPropertyUnsignedInteger(const uint32_t deviceInstance, const uint16_t objectType,
                                const uint32_t objectInstance, const uint32_t propertyIdentifier,
                                uint32_t* value, const bool useArrayIndex,
                                const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    // Vendor_Identifier: the gateway and every virtual device.
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == deviceInstance &&
        propertyIdentifier == PROPERTY_IDENTIFIER_VENDOR_IDENTIFIER &&
        (deviceInstance == g_deviceInstance || FindVirtualDevice(deviceInstance) != NULL)) {
        *value = VENDOR_IDENTIFIER;
        return true;
    }
    if (deviceInstance == g_deviceInstance && objectType == OBJECT_TYPE_NETWORK_PORT &&
        objectInstance == NETWORK_PORT_INSTANCE) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_REFERENCE_PORT) {
            *value = NETWORK_PORT_REFERENCE_PORT_NONE;
            return true;
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_BACNET_IP_UDP_PORT) {
            *value = g_bacnetIpUdpPort;
            return true;
        }
    }
    return false;
}

bool GetPropertyBool(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     bool* value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)errorCode;
    const Commandable* command = FindCommandable(deviceInstance, objectType, objectInstance);
    if (command != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRIORITY_ARRAY &&
        useArrayIndex && propertyArrayIndex >= 1 && propertyArrayIndex <= BACNET_PRIORITY_ARRAY_SIZE) {
        *value = !command->isSet[propertyArrayIndex - 1]; // true = this slot is NULL
        return true;
    }
    // Out_Of_Service: false for every mapped object and the Network Port.
    if (propertyIdentifier == PROPERTY_IDENTIFIER_OUT_OF_SERVICE &&
        (FindMappedPoint(deviceInstance, objectType, objectInstance, NULL) != NULL ||
         (deviceInstance == g_deviceInstance && objectType == OBJECT_TYPE_NETWORK_PORT))) {
        *value = false;
        return true;
    }
    return false;
}

// OCTET STRING - the gateway's Network Port addressing. The virtual network's
// Network Port (VIRTUAL_NETWORK_PORT_INSTANCE) is populated by the stack.
bool GetPropertyOctetString(const uint32_t deviceInstance, const uint16_t objectType,
                            const uint32_t objectInstance, const uint32_t propertyIdentifier,
                            uint8_t* value, uint32_t* valueElementCount,
                            const uint32_t maxElementCount, const bool useArrayIndex,
                            const uint32_t propertyArrayIndex, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    if (deviceInstance != g_deviceInstance || objectType != OBJECT_TYPE_NETWORK_PORT ||
        objectInstance != NETWORK_PORT_INSTANCE || maxElementCount < 4) {
        return false;
    }
    const uint8_t* source = NULL;
    switch (propertyIdentifier) {
        case PROPERTY_IDENTIFIER_IP_ADDRESS:         source = g_ipAddress; break;
        case PROPERTY_IDENTIFIER_IP_SUBNET_MASK:     source = g_ipSubnetMask; break;
        case PROPERTY_IDENTIFIER_IP_DEFAULT_GATEWAY: source = g_ipDefaultGateway; break;
        default: return false;
    }
    memcpy(value, source, 4);
    *valueElementCount = 4;
    return true;
}

static bool ReturnCharacterString(const std::string& text, char* value, uint32_t* valueElementCount,
                                  const uint32_t maxElementCount, uint8_t* encodingType) {
    uint32_t length = (uint32_t)text.size();
    // The stack holds at most maxElementCount - 1 octets: a string that fills the
    // whole buffer is refused, so cut it one octet shorter.
    if (maxElementCount > 0 && length >= maxElementCount) {
        length = maxElementCount - 1;
    }
    memcpy(value, text.data(), length);
    *valueElementCount = length;
    *encodingType = CHARACTER_STRING_ENCODING_UTF8;
    return true;
}

bool GetPropertyCharString(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           char* value, uint32_t* valueElementCount,
                           const uint32_t maxElementCount, uint8_t* encodingType,
                           const bool useArrayIndex, const uint32_t propertyArrayIndex,
                           uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;

    // --- The mapped objects (both modes) -------------------------------------
    PointKind kind;
    const GatewayedSlave* slave = FindMappedPoint(deviceInstance, objectType, objectInstance, &kind);
    if (slave != NULL) {
        if (propertyIdentifier == PROPERTY_IDENTIFIER_OBJECT_NAME) {
            return ReturnCharacterString(MappedObjectName(kind, objectInstance), value, valueElementCount,
                                         maxElementCount, encodingType);
        }
        if (propertyIdentifier == PROPERTY_IDENTIFIER_DESCRIPTION) {
            return ReturnCharacterString(MappedObjectDescription(*slave, kind), value, valueElementCount,
                                         maxElementCount, encodingType);
        }
        return false;
    }

    // --- Network Port names ------------------------------------------------------
    // The stack creates --mode vn's other Network Ports itself (the gateway's port
    // to virtual network 100, and one inside each virtual device), but it asks
    // this callback for their Object_Name like any other object's - unanswered,
    // they would read "Object <type>,<instance>".
    const GatewayedSlave* virtualDevice = FindVirtualDevice(deviceInstance);
    if (objectType == OBJECT_TYPE_NETWORK_PORT && propertyIdentifier == PROPERTY_IDENTIFIER_OBJECT_NAME) {
        if (deviceInstance == g_deviceInstance && objectInstance == NETWORK_PORT_INSTANCE) {
            return ReturnCharacterString("Vermilion", value, valueElementCount, maxElementCount, encodingType);
        }
        if (deviceInstance == g_deviceInstance && g_mode == GatewayMode::VirtualNetwork &&
            objectInstance == VIRTUAL_NETWORK_PORT_INSTANCE) {
            return ReturnCharacterString("Vermilion 2", value, valueElementCount, maxElementCount, encodingType);
        }
        if (virtualDevice != NULL) {
            return ReturnCharacterString("Vermilion", value, valueElementCount, maxElementCount, encodingType);
        }
        return false;
    }

    // --- A virtual device's Device object (--mode vn) ------------------------
    if (virtualDevice != NULL && objectType == OBJECT_TYPE_DEVICE && objectInstance == deviceInstance) {
        switch (propertyIdentifier) {
            case PROPERTY_IDENTIFIER_OBJECT_NAME:
                return ReturnCharacterString(VirtualDeviceName(*virtualDevice), value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_DESCRIPTION:
                return ReturnCharacterString(VirtualDeviceDescription(*virtualDevice), value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_VENDOR_NAME:
                return ReturnCharacterString(VENDOR_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_MODEL_NAME:
                return ReturnCharacterString(VIRTUAL_MODEL_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_FIRMWARE_REVISION:
                return ReturnCharacterString(g_firmwareRevision, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_APPLICATION_SOFTWARE_VERSION:
                return ReturnCharacterString(APP_VERSION, value, valueElementCount, maxElementCount, encodingType);
            default:
                return false;
        }
    }

    // --- The GATEWAY device -------------------------------------------------
    if (deviceInstance != g_deviceInstance) {
        return false;
    }
    if (objectType == OBJECT_TYPE_DEVICE && objectInstance == g_deviceInstance) {
        switch (propertyIdentifier) {
            case PROPERTY_IDENTIFIER_OBJECT_NAME:
                return ReturnCharacterString(g_deviceName, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_DESCRIPTION:
                return ReturnCharacterString(g_mode == GatewayMode::EmbeddedObjects ? DEVICE_DESCRIPTION_EO : DEVICE_DESCRIPTION_VN,
                                             value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_VENDOR_NAME:
                return ReturnCharacterString(VENDOR_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_MODEL_NAME:
                return ReturnCharacterString(MODEL_NAME, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_FIRMWARE_REVISION:
                return ReturnCharacterString(g_firmwareRevision, value, valueElementCount, maxElementCount, encodingType);
            case PROPERTY_IDENTIFIER_APPLICATION_SOFTWARE_VERSION:
                return ReturnCharacterString(APP_VERSION, value, valueElementCount, maxElementCount, encodingType);
            default:
                break;
        }
    }
    return false;
}

// -----------------------------------------------------------------------------
// 5. Property Set callbacks: accept a client's WriteProperty (DS-WP-B)
//    https://bacnetstack.com/documentation/api-reference/property-callbacks/
//    https://bacnetstack.com/documentation/bibbs/ds-wp-b/
//
// A write to an output's Present_Value fills one Priority_Array slot (NULL
// relinquishes it). On a false return, set *errorCode to the error you mean;
// left unset, the stack answers write-access-denied. The callback returns
// at once - the slave gets the new winning value on the next pass of
// ServiceForeignBus() (write caching, Annex H.2.1.1). A write while the slave
// is offline is accepted the same way and lands when it comes back.
// -----------------------------------------------------------------------------

static void CommandWrite(Commandable* command, uint8_t priority, double value) {
    const uint8_t slot = EffectivePriority(priority);
    command->isSet[slot - 1] = true;
    command->value[slot - 1] = value;
}

static const float SETPOINT_MINIMUM_DEGREES = -3276.8f;
static const float SETPOINT_MAXIMUM_DEGREES = 3276.7f;

bool SetPropertyReal(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const float value, const bool useArrayIndex,
                     const uint32_t propertyArrayIndex, const uint8_t priority,
                     uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    PointKind kind;
    GatewayedSlave* slave = FindMappedPoint(deviceInstance, objectType, objectInstance, &kind);
    if (slave != NULL && kind == PointKind::Setpoint && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        // The holding register is a signed 16-bit value in tenths of a degree, so only
        // -3276.8 .. 3276.7 can reach the slave. Refuse anything else (and NaN / infinity)
        // here, while the client can still be told, rather than acknowledge a write that
        // would wrap around in the register.
        if (!(value >= SETPOINT_MINIMUM_DEGREES && value <= SETPOINT_MAXIMUM_DEGREES)) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(&slave->setpoint, priority, (double)value);
        printf("WriteProperty: Analog Output %u (device %u) <- %.2f @ priority %u -> slave %u holding register 0\n",
               objectInstance, deviceInstance, value, EffectivePriority(priority), slave->unitId);
        return true;
    }
    return false;
}

bool SetPropertyEnumerated(const uint32_t deviceInstance, const uint16_t objectType,
                           const uint32_t objectInstance, const uint32_t propertyIdentifier,
                           const uint32_t value, const bool useArrayIndex,
                           const uint32_t propertyArrayIndex, const uint8_t priority,
                           uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    PointKind kind;
    GatewayedSlave* slave = FindMappedPoint(deviceInstance, objectType, objectInstance, &kind);
    if (slave != NULL && kind == PointKind::Enable && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        if (value > 1) {
            *errorCode = ERROR_CODE_VALUE_OUT_OF_RANGE;
            return false;
        }
        CommandWrite(&slave->enable, priority, (double)value);
        printf("WriteProperty: Binary Output %u (device %u) <- %s @ priority %u -> slave %u coil 0\n",
               objectInstance, deviceInstance, value ? "active" : "inactive", EffectivePriority(priority),
               slave->unitId);
        return true;
    }
    return false;
}

bool SetPropertyNull(const uint32_t deviceInstance, const uint16_t objectType,
                     const uint32_t objectInstance, const uint32_t propertyIdentifier,
                     const bool useArrayIndex, const uint32_t propertyArrayIndex,
                     const uint8_t priority, uint32_t* errorCode) {
    (void)useArrayIndex;
    (void)propertyArrayIndex;
    (void)errorCode;
    Commandable* command = FindCommandable(deviceInstance, objectType, objectInstance);
    if (command != NULL && propertyIdentifier == PROPERTY_IDENTIFIER_PRESENT_VALUE) {
        command->isSet[EffectivePriority(priority) - 1] = false;
        printf("WriteProperty: relinquished %s %u (device %u) @ priority %u\n",
               objectType == OBJECT_TYPE_ANALOG_OUTPUT ? "Analog Output" : "Binary Output",
               objectInstance, deviceInstance, EffectivePriority(priority));
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// 6. DeviceCommunicationControl: a management station silences and resumes the
//    gateway (DM-DCC-B)
//    https://bacnetstack.com/documentation/using-the-stack/device-communication-control/
//    https://bacnetstack.com/documentation/bibbs/dm-dcc-b/
//
// A management station sends DeviceCommunicationControl to tell a device to stop
// or resume initiating messages. The CAS BACnet Stack runs the enable/disable
// state machine (and the optional re-enable timer); this callback checks the
// optional password and tells the application what was asked. Only the GATEWAY
// answers it: the virtual devices do not enable the service.
//
// Return true to accept. On a false return, set *errorCode to the error you
// mean, on every path. If you leave it unset, the request is answered
// SECURITY / password-failure (the stack presets that code). The stack sends
// optional-functionality-not-supported and service-request-denied as SERVICES
// errors, and any other code as SECURITY / password-failure. This differs from
// the SetProperty* callbacks, which fall back to write-access-denied.
// -----------------------------------------------------------------------------

bool DeviceCommunicationControl(const uint32_t deviceInstance, const uint8_t enableDisable,
                                const char* password, const uint8_t passwordLength,
                                const bool useTimeDuration, const uint16_t timeDuration,
                                uint32_t* errorCode) {
    if (deviceInstance != g_deviceInstance) {
        // Not the gateway. Set *errorCode on every false return (section 6 header).
        *errorCode = ERROR_CODE_OPTIONAL_FUNCTIONALITY_NOT_SUPPORTED;
        return false;
    }
    // On a mismatch, password-failure: the stack pairs that code with Error Class
    // SECURITY (clause 16.1.1.3.1). The password crosses the wire in plaintext:
    // a guard against accidents, not a security boundary.
    if (!CASExampleHelper::PasswordMatches(password, passwordLength, g_dccPassword)) {
        printf("DeviceCommunicationControl: REJECTED (password failure)\n");
        *errorCode = ERROR_CODE_PASSWORD_FAILURE;
        return false;
    }
    const char* action = (enableDisable == DCC_ENABLE) ? "enable (resume communication)" :
                         (enableDisable == DCC_DISABLE) ? "disable (1) - DEPRECATED, the stack will reject this" :
                         (enableDisable == DCC_DISABLE_INITIATION) ? "disable-initiation (keep responding)" :
                         "unknown";
    if (useTimeDuration) {
        printf("DeviceCommunicationControl: %s for %u minute(s)\n", action, timeDuration);
    } else {
        printf("DeviceCommunicationControl: %s (indefinitely)\n", action);
    }
    return true;
}

// -----------------------------------------------------------------------------
// 7. Announcements: I-Am, I-Am-Router-To-Network, and hiding an offline virtual device
//    https://bacnetstack.com/documentation/api-reference/routing/
// -----------------------------------------------------------------------------

// A destination connection string for "the local subnet broadcast of the
// gateway's port" (the same address common/'s SendIAm uses internally).
static void BuildLocalBroadcastConnectionString(uint16_t port, uint8_t connectionString[6]) {
    uint8_t broadcastAddress[4] = { 255, 255, 255, 255 };
    uint8_t localAddress[4], localMask[4];
    if (CASExampleHelper::GetLocalIPv4(localAddress, localMask)) {
        for (int octetIndex = 0; octetIndex < 4; ++octetIndex) {
            broadcastAddress[octetIndex] = (uint8_t)(localAddress[octetIndex] | ~localMask[octetIndex]);
        }
    }
    memcpy(connectionString, broadcastAddress, 4);
    connectionString[4] = (uint8_t)((port >> 8) & 0xFF);
    connectionString[5] = (uint8_t)(port & 0xFF);
}

// --mode vn: the gateway is a router to the virtual network (Annex H.1.1.1),
// so it says so - I-Am-Router-To-Network(100) broadcast on its port (cl. 6.6.2
// has a router broadcast this at start-up). The stack's virtual router also
// answers Who-Is-Router-To-Network for network 100 by itself (NM-RC-B).
static void AnnounceVirtualNetwork() {
    const uint16_t reachableNetworks[] = { VIRTUAL_NETWORK_NUMBER };
    uint8_t connectionString[6];
    BuildLocalBroadcastConnectionString(g_bacnetIpUdpPort, connectionString);
    const bool sent = BACnetStack_SendIAmRouterToNetwork(reachableNetworks, 1, connectionString, 6,
                                                         NETWORK_PORT_INSTANCE, true, 0, NULL, 0);
    printf("FYI: I-Am-Router-To-Network(%u) broadcast: %s\n", (unsigned)VIRTUAL_NETWORK_NUMBER,
           sent ? "sent" : "FAILED");
}

static void SendIAmForVirtualDevice(const GatewayedSlave& slave) {
    CASExampleHelper::SendIAm(slave.virtualDeviceInstance, NETWORK_PORT_INSTANCE);
}

// Annex H.2.2.1: "When a gateway has determined that a non-BACnet device is
// offline, it shall also not send I-Am or I-Have requests on behalf of that
// device." Switching the virtual device's Who-Is and Who-Has off does exactly
// that - the stack stops answering them for that device only. The SAME clause
// also says requests directed to an offline device get no answer at all; the
// stack has no customer export to silence a virtual device's ReadProperty
// (disabling the service would answer it with a Reject - an answer). So reads
// are still answered, from the cache, with Reliability COMMUNICATION_FAILURE.
// That part is a gap in the stack, listed in TODO.md.
static void SetVirtualDeviceDiscoverable(const GatewayedSlave& slave, bool discoverable) {
    if (!BACnetStack_SetServiceEnabled(slave.virtualDeviceInstance, SERVICE_WHO_IS, discoverable) ||
        !BACnetStack_SetServiceEnabled(slave.virtualDeviceInstance, SERVICE_WHO_HAS, discoverable)) {
        printf("Error: could not %s discovery for virtual device %u.\n", discoverable ? "restore" : "stop",
               slave.virtualDeviceInstance);
    }
}

// -----------------------------------------------------------------------------
// 8. Building the devices: the mapped objects and the services each device answers
//    https://bacnetstack.com/documentation/api-reference/objects/
// -----------------------------------------------------------------------------

// One slave's three mapped objects, on deviceInstance (the gateway in --mode
// eo, the slave's virtual device in --mode vn), at objectInstance.
static bool AddMappedObjects(uint32_t deviceInstance, uint32_t objectInstance) {
    const uint16_t objectTypes[] = { OBJECT_TYPE_ANALOG_INPUT, OBJECT_TYPE_ANALOG_OUTPUT, OBJECT_TYPE_BINARY_OUTPUT };
    for (uint16_t objectType : objectTypes) {
        if (!BACnetStack_AddObject(deviceInstance, objectType, objectInstance) ||
            // Reliability is optional on these types; a gateway needs it (H.2.3.2).
            !BACnetStack_SetPropertyEnabled(deviceInstance, objectType, objectInstance,
                                            PROPERTY_IDENTIFIER_RELIABILITY, true) ||
            !BACnetStack_SetPropertyEnabled(deviceInstance, objectType, objectInstance,
                                            PROPERTY_IDENTIFIER_DESCRIPTION, true)) {
            printf("Error: failed to add object type %u instance %u to device %u.\n",
                   objectType, objectInstance, deviceInstance);
            return false;
        }
        if (objectType == OBJECT_TYPE_ANALOG_INPUT) {
            continue;
        }
        // The outputs are commandable: Priority_Array + Relinquish_Default, and a
        // writable Present_Value.
        if (!BACnetStack_SetPropertyEnabled(deviceInstance, objectType, objectInstance,
                                            PROPERTY_IDENTIFIER_PRIORITY_ARRAY, true) ||
            !BACnetStack_SetPropertyEnabled(deviceInstance, objectType, objectInstance,
                                            PROPERTY_IDENTIFIER_RELINQUISH_DEFAULT, true) ||
            !BACnetStack_SetPropertyWritable(deviceInstance, objectType, objectInstance,
                                             PROPERTY_IDENTIFIER_PRESENT_VALUE, true)) {
            printf("Error: failed to make object type %u instance %u on device %u commandable.\n",
                   objectType, objectInstance, deviceInstance);
            return false;
        }
    }
    return true;
}

static bool EnableDeviceServices(uint32_t deviceInstance, bool answersDeviceCommunicationControl) {
    // DS-RP-B, DS-WP-B, DM-DDB-B (Who-Is/I-Am), DM-DOB-B (Who-Has/I-Have).
    const uint32_t services[] = { SERVICE_READ_PROPERTY, SERVICE_WRITE_PROPERTY, SERVICE_WHO_IS,
                                  SERVICE_I_AM, SERVICE_WHO_HAS, SERVICE_I_HAVE };
    for (uint32_t service : services) {
        if (!BACnetStack_SetServiceEnabled(deviceInstance, service, true)) {
            printf("Error: failed to enable service %u on device %u.\n", service, deviceInstance);
            return false;
        }
    }
    // DM-DCC-B.
    if (answersDeviceCommunicationControl &&
        !BACnetStack_SetServiceEnabled(deviceInstance, SERVICE_DEVICE_COMMUNICATION_CONTROL, true)) {
        printf("Error: failed to enable DeviceCommunicationControl.\n");
        return false;
    }
    return true;
}

// --mode eo|vn. Anything else is an error (exit), never a silent default.
static bool ParseModeArg(int argc, char** argv) {
    for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
        if (strcmp(argv[argumentIndex], "--mode") != 0) {
            continue;
        }
        const char* modeText = (argumentIndex + 1 < argc) ? argv[argumentIndex + 1] : "";
        if (strcmp(modeText, "eo") == 0) {
            g_mode = GatewayMode::EmbeddedObjects;
        } else if (strcmp(modeText, "vn") == 0) {
            g_mode = GatewayMode::VirtualNetwork;
        } else {
            printf("Error: --mode must be 'eo' (GW-EO-B, the default) or 'vn' (GW-VN-B), not '%s'.\n", modeText);
            return false;
        }
    }
    return true;
}

// This example's own command-line option, listed by --help after the shared ones
// (CASExampleHelper::SetExampleOptionsHelp).
static void PrintExampleOptions() {
    printf("  --mode eo|vn      eo (default): GW-EO-B, the slaves' data as objects in the\n");
    printf("                    gateway. vn: GW-VN-B, each slave a virtual device on\n");
    printf("                    virtual network %u.\n", (unsigned)VIRTUAL_NETWORK_NUMBER);
}

// This example's own interactive keys, listed after the shared ones (--help and `h`).
static void PrintExampleCommands() {
    printf("This example also has:\n");
    printf("  up / down     nudge the SIMULATED Boiler's sensor by 1.1 C (Analog Input 1 follows)\n");
    printf("  k             kill / revive the SIMULATED Boiler (slave 1) - its objects go to fault\n");
    printf("  r             re-send I-Am-Router-To-Network (vn) or the gateway's I-Am (eo)\n");
}

static void NudgeSimulatedBoiler(double degrees) {
    uint16_t registerValue = 0;
    const uint8_t boiler = SimulatedForeignBus::FIRST_UNIT_ID;
    SimulatedForeignBus::GetPoint(boiler, ForeignBus::Table::InputRegister,
                                  SimulatedForeignBus::INPUT_REGISTER_MEASURED_TEMPERATURE, &registerValue);
    registerValue = (uint16_t)((int16_t)registerValue + (int16_t)(degrees * 10.0));
    SimulatedForeignBus::SetPoint(boiler, ForeignBus::Table::InputRegister,
                                  SimulatedForeignBus::INPUT_REGISTER_MEASURED_TEMPERATURE, registerValue);
    printf("Simulation: Boiler sensor = %.1f C (the gateway reads it on its next poll)\n",
           (int16_t)registerValue / 10.0);
}

// -----------------------------------------------------------------------------
// 9. main(): load the stack, create the gateway and its devices, then run it
// -----------------------------------------------------------------------------
int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IONBF, 0);

    if (!LoadBACnetFunctions()) {
        fprintf(stderr, "Error: failed to load the CAS BACnet Stack: %s\n",
                CASBACnetStackAdapter_LastError());
        return 1;
    }
    {
        char versionText[32];
        snprintf(versionText, sizeof(versionText), "%u.%u.%u.%u",
                 BACnetStack_GetAPIMajorVersion(), BACnetStack_GetAPIMinorVersion(),
                 BACnetStack_GetAPIPatchVersion(), BACnetStack_GetAPIBuildVersion());
        g_firmwareRevision = versionText;
    }

    // --help lists every option this example reads: the shared ones, then --mode
    // (PrintExampleOptions(), section 8), then this example's interactive keys.
    CASExampleHelper::SetExampleOptionsHelp(PrintExampleOptions);
    if (CASExampleHelper::HandleHelpAndVersionArgs(argc, argv, APP_NAME, APP_VERSION,
                                                   true,    // --dcc-password
                                                   true)) { // --deviceName
        for (int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
            if (strcmp(argv[argumentIndex], "--version") != 0) {
                PrintExampleCommands();
                break;
            }
        }
        return 0;
    }
    if (!ParseModeArg(argc, argv)) {
        return 1;
    }
    const uint16_t port = CASExampleHelper::ParsePortArg(argc, argv, 47808);
    g_deviceInstance = CASExampleHelper::ParseDeviceIdArg(argc, argv, g_deviceInstance);
    g_deviceName = CASExampleHelper::ParseDeviceNameArg(argc, argv, DEVICE_NAME);
    g_dccPassword = CASExampleHelper::ParseDccPasswordArg(argc, argv, DEFAULT_DCC_PASSWORD);
    CASExampleHelper::ParseXmlLogArg(argc, argv); // --xml: dump every RX/TX frame as XML instead of one line (off by default)
    if (g_mode == GatewayMode::VirtualNetwork && FindVirtualDevice(g_deviceInstance) != NULL) {
        printf("Error: --deviceID %u is one of the virtual devices' instances (%u-%u); pick another.\n",
               g_deviceInstance, FIRST_VIRTUAL_DEVICE_INSTANCE,
               FIRST_VIRTUAL_DEVICE_INSTANCE + SimulatedForeignBus::SLAVE_COUNT - 1);
        return 1;
    }
    CASExampleHelper::PrintVersion(APP_NAME, APP_VERSION);
    if (g_dccPassword[0] != '\0') {
        // Say THAT a password is set, never what it is.
        printf("FYI: DeviceCommunicationControl requires a password (--dcc-password).\n");
    }
    printf("Mode: %s\n", g_mode == GatewayMode::EmbeddedObjects
                             ? "eo - GW-EO-B, the slaves' data as objects in the gateway"
                             : "vn - GW-VN-B, each slave a virtual device on a virtual network");

    // --- Bind the BACnet/IP socket -------------------------------------------
    if (!CASExampleHelper::SetupUDP(port)) {
        return 1;
    }
    g_bacnetIpUdpPort = port;
    if (!CASExampleHelper::GetLocalIPv4(g_ipAddress, g_ipSubnetMask)) {
        printf("FYI: could not read a local IPv4 address; Network Port IP_Address will report 0.0.0.0.\n");
    }

    // --- The foreign bus (simulated in this example) -------------------------
    ForeignBus::Start();
    if (!SimulationControl::Start()) {
        return 1;
    }

    // --- Register callbacks --------------------------------------------------
    CASExampleHelper::SetNetworkPortInstance(NETWORK_PORT_INSTANCE);
    CASExampleHelper::RegisterCommonCallbacks();
    // The property callbacks are specific to this example (sections 4, 5 and 6).
    // https://bacnetstack.com/documentation/api-reference/property-callbacks/
    BACnetStack_RegisterCallbackGetPropertyReal(GetPropertyReal);
    BACnetStack_RegisterCallbackGetPropertyEnumerated(GetPropertyEnumerated);
    BACnetStack_RegisterCallbackGetPropertyUnsignedInteger(GetPropertyUnsignedInteger);
    BACnetStack_RegisterCallbackGetPropertyCharacterString(GetPropertyCharString);
    BACnetStack_RegisterCallbackGetPropertyBool(GetPropertyBool);
    BACnetStack_RegisterCallbackGetPropertyOctetString(GetPropertyOctetString);
    BACnetStack_RegisterCallbackSetPropertyReal(SetPropertyReal);
    BACnetStack_RegisterCallbackSetPropertyEnumerated(SetPropertyEnumerated);
    BACnetStack_RegisterCallbackSetPropertyNull(SetPropertyNull);
    BACnetStack_RegisterCallbackDeviceCommunicationControl(DeviceCommunicationControl);

    // --- The GATEWAY device ---------------------------------------------------
    if (!BACnetStack_AddDevice(g_deviceInstance)) {
        printf("Error: Failed to add the Device %u.\n", g_deviceInstance);
        return 1;
    }
    if (!EnableDeviceServices(g_deviceInstance, true)) {
        return 1;
    }
    // The gateway's BACnet/IP port (Network Port 1, "Vermilion").
    // https://bacnetstack.com/documentation/data-links/bacnet-ip/network-port/
    if (!BACnetStack_AddNetworkPortObject(
            g_deviceInstance, NETWORK_PORT_INSTANCE,
            NETWORK_PORT_NETWORK_TYPE_IPV4,
            NETWORK_PORT_PROTOCOL_LEVEL_BACNET_APPLICATION,
            0,  // networkNumber: not configured
            NETWORK_NUMBER_QUALITY_UNKNOWN,
            NETWORK_PORT_REFERENCE_PORT_NONE)) {
        printf("Error: Failed to add Network Port 1 (Vermilion).\n");
        return 1;
    }
    if (!BACnetStack_SetPropertyEnabled(g_deviceInstance, OBJECT_TYPE_DEVICE,
                                        g_deviceInstance, PROPERTY_IDENTIFIER_DESCRIPTION, true)) {
        printf("Error: Failed to enable Description on the Device object.\n");
        return 1;
    }

    if (g_mode == GatewayMode::EmbeddedObjects) {
        // --- GW-EO-B: every slave's points are objects in the gateway --------
        for (const GatewayedSlave& slave : g_slaves) {
            if (!AddMappedObjects(g_deviceInstance, slave.unitId)) {
                return 1;
            }
        }
    } else {
        // --- GW-VN-B: a virtual network, and a virtual device per slave ------
        // BACnetStack_AddVirtualNetwork turns the gateway into a virtual router
        // and creates the Network Port object for the virtual network.
        // https://bacnetstack.com/documentation/guides/virtual-devices/
        if (!BACnetStack_AddVirtualNetwork(g_deviceInstance, VIRTUAL_NETWORK_NUMBER, VIRTUAL_NETWORK_PORT_INSTANCE)) {
            printf("Error: Failed to add virtual network %u (built without STACK_OPTION_VIRTUAL_ROUTER?).\n",
                   (unsigned)VIRTUAL_NETWORK_NUMBER);
            return 1;
        }
        for (const GatewayedSlave& slave : g_slaves) {
            // From here on the virtual device instance is a full device: AddObject,
            // SetServiceEnabled and SetPropertyEnabled all take it directly.
            if (!BACnetStack_AddDeviceToVirtualNetwork(slave.virtualDeviceInstance, VIRTUAL_NETWORK_NUMBER) ||
                !EnableDeviceServices(slave.virtualDeviceInstance, false) ||
                !BACnetStack_SetPropertyEnabled(slave.virtualDeviceInstance, OBJECT_TYPE_DEVICE,
                                                slave.virtualDeviceInstance, PROPERTY_IDENTIFIER_DESCRIPTION, true) ||
                !AddMappedObjects(slave.virtualDeviceInstance, 1)) {
                printf("Error: Failed to set up virtual device %u.\n", slave.virtualDeviceInstance);
                return 1;
            }
        }
    }

    // --- Announce ---------------------------------------------------------------
    CASExampleHelper::SendIAm(g_deviceInstance, NETWORK_PORT_INSTANCE);
    if (g_mode == GatewayMode::VirtualNetwork) {
        AnnounceVirtualNetwork();
        for (const GatewayedSlave& slave : g_slaves) {
            SendIAmForVirtualDevice(slave);
        }
    }

    printf("FYI: Device %u (\"%s\") ready. Vendor ID %u. Gatewaying %u slaves on a SIMULATED "
           "foreign bus (%s). Press 'h' for help.\n",
           g_deviceInstance, g_deviceName, VENDOR_IDENTIFIER, (unsigned)SimulatedForeignBus::SLAVE_COUNT,
           g_mode == GatewayMode::EmbeddedObjects ? "--mode eo: objects in this device"
                                                  : "--mode vn: virtual devices 389119-389121 on network 100");

    // --- Run the stack ----------------------------------------------------------
    // Every pass: BACnetStack_Tick() lets the stack handle what has arrived and its
    // timers, then the gateway services the foreign bus. Nothing here blocks.
    // https://bacnetstack.com/documentation/using-the-stack/lifecycle/
    bool running = true;
    while (running) {
        BACnetStack_Tick();
        ServiceForeignBus();
        SimulationControl::Service();

        switch (CASExampleHelper::PollKey()) {
            case CASExampleHelper::KeyCommand::Help:
                CASExampleHelper::PrintHelp(APP_NAME, APP_VERSION);
                PrintExampleCommands();
                break;
            case CASExampleHelper::KeyCommand::Quit:
                running = false;
                break;
            case CASExampleHelper::KeyCommand::ArrowUp:
                NudgeSimulatedBoiler(1.1);
                break;
            case CASExampleHelper::KeyCommand::ArrowDown:
                NudgeSimulatedBoiler(-1.1);
                break;
            case CASExampleHelper::KeyCommand::SimulatedPeerToggle: {
                const uint8_t boiler = SimulatedForeignBus::FIRST_UNIT_ID;
                const bool online = !SimulatedForeignBus::IsSlaveOnline(boiler);
                SimulatedForeignBus::SetSlaveOnline(boiler, online);
                printf("Simulation: the Boiler (slave %u) is now %s.\n", boiler,
                       online ? "back ONLINE" : "OFFLINE - watch its objects go to fault");
                break;
            }
            case CASExampleHelper::KeyCommand::RouterAnnounce:
                if (g_mode == GatewayMode::VirtualNetwork) {
                    AnnounceVirtualNetwork();
                } else {
                    CASExampleHelper::SendIAm(g_deviceInstance, NETWORK_PORT_INSTANCE);
                    printf("FYI: --mode eo is not a router; re-sent the gateway's I-Am instead.\n");
                }
                break;
            case CASExampleHelper::KeyCommand::None:
            default:
                break;
        }

#if defined(_WIN32)
        Sleep(1);
#else
        usleep(1000);
#endif
    }

    SimulationControl::Stop();
    CASExampleHelper::RestoreInput();
    CASExampleHelper::ShutdownUDP();
    return 0;
}
