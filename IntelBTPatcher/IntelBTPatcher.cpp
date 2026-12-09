//
//  IntelBTPatcher.cpp
//  IntelBTPatcher
//
//  Created by zxystd <zxystd@foxmail.com> on 2021/2/8.
//

#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <Headers/plugin_start.hpp>

#include "IntelBTPatcher.hpp"
#include <IOKit/IODeviceTreeSupport.h>
#include <pexpert/pexpert.h>

static CIntelBTPatcher ibtPatcher;
static CIntelBTPatcher *callbackIBTPatcher = nullptr;

static const char *bootargOff[] {
    "-ibtcompatoff"
};

static const char *bootargDebug[] {
    "-ibtcompatdbg"
};

static const char *bootargBeta[] {
    "-ibtcompatbeta"
};

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal | LiluAPI::AllowInstallerRecovery | LiluAPI::AllowSafeMode,
    bootargOff,
    arrsize(bootargOff),
    bootargDebug,
    arrsize(bootargDebug),
    bootargBeta,
    arrsize(bootargBeta),
    KernelVersion::MountainLion,
    static_cast<KernelVersion>(27),
    []() {
        ibtPatcher.init();
    }
};

static const char *IntelBTPatcher_IOBluetoothFamily[] { "/System/Library/Extensions/IOBluetoothFamily.kext/Contents/MacOS/IOBluetoothFamily" };

static KernelPatcher::KextInfo IntelBTPatcher_IOBluetoothInfo {
    "com.apple.iokit.IOBluetoothFamily",
    IntelBTPatcher_IOBluetoothFamily,
    1,
    {true, true},
    {},
    KernelPatcher::KextInfo::Unloaded
};

static const char *IntelBTPatcher_IOUSBHostFamily[] {
    "/System/Library/Extensions/IOUSBHostFamily.kext/Contents/MacOS/IOUSBHostFamily" };

static KernelPatcher::KextInfo IntelBTPatcher_IOUsbHostInfo {
    "com.apple.iokit.IOUSBHostFamily",
    IntelBTPatcher_IOUSBHostFamily,
    1,
    {true, true},
    {},
    KernelPatcher::KextInfo::Unloaded
};

bool CIntelBTPatcher::_randomAddressInit = false;

// Continuity Camera / Proximity RSSI channel fix for THIRD_PARTY_DONGLE (Intel USB BT):
// Standard HCI LE Advertising Reports lack Broadcom's vendor advertising-channel field, so
// bluetoothd tags them as unknown channel 40 (0x28). nearbyd's MAX_OF_MEAN_CHAN_FILTER only
// averages channels {37, 38, 39} (leaving max_mean = -200 dBm) and ignores Ch 40 < -61 dBm,
// preventing Near/Inner region detection even at strong RSSI.
// 1) In bluetoothd, remap unknown LE advertising channel 40 (0x28) to 37 (0x25) and clear the
//    unknown-channel flag byte (0xfa).
// 2) In nearbyd's MAX_OF_MEAN_CHAN_FILTER::filter, accept channel 40 alongside {37, 38, 39}.
// Opt-out: -ibtnochanfix
static const char *kProcBluetoothd = "/usr/sbin/bluetoothd";
static const char *kProcNearbyd    = "/usr/libexec/nearbyd";

static const uint8_t kBluetoothdChanFind[] = {
    0x8a, 0x83, 0x3e, 0x17, 0x00, 0x00, 0x80, 0xbb, 0x6a, 0x17, 0x00, 0x00, 0x00, 0x75, 0x26, 0x24, 0x07, 0x04, 0x25, 0x41, 0x88, 0x86, 0xf9, 0x00, 0x00, 0x00, 0xc0, 0xe8, 0x03, 0x24, 0x01, 0x41, 0x88, 0x86, 0xfa, 0x00, 0x00, 0x00, 0x80, 0xbb, 0x66, 0x17, 0x00, 0x00, 0x01, 0x75, 0x0d, 0x8a, 0x83, 0x6e, 0x17, 0x00, 0x00, 0x41, 0x88, 0x86, 0xf9, 0x00, 0x00, 0x00
};
static const uint8_t kBluetoothdChanReplace[] = {
    0x8a, 0x83, 0x3e, 0x17, 0x00, 0x00, 0x80, 0xbb, 0x6a, 0x17, 0x00, 0x00, 0x00, 0x75, 0x1d, 0x41, 0xc6, 0x86, 0xfa, 0x00, 0x00, 0x00, 0x00, 0x80, 0xbb, 0x66, 0x17, 0x00, 0x00, 0x01, 0x75, 0x08, 0x8a, 0x83, 0x6e, 0x17, 0x00, 0x00, 0xeb, 0x04, 0x24, 0x07, 0x04, 0x25, 0x3c, 0x28, 0x75, 0x02, 0xb0, 0x25, 0x41, 0x88, 0x86, 0xf9, 0x00, 0x00, 0x00, 0x90, 0x90, 0x90
};

static const uint8_t kNearbydChanFind[] = {
    0x48, 0x8d, 0x0d, 0x7c, 0x43, 0x4c, 0x00, 0x46, 0x8b, 0x34, 0xa9, 0x45, 0x39, 0x77, 0x10, 0x75, 0x21, 0x48, 0x8b, 0x45, 0xc0, 0x49, 0x39, 0xc4, 0x73, 0x26, 0xf2, 0x41, 0x0f, 0x10, 0x4f, 0x08, 0xf2, 0x41, 0x0f, 0x11, 0x0c, 0x24, 0x49, 0x83, 0xc4, 0x08, 0x4c, 0x89, 0x65, 0xb8, 0x48, 0x8b, 0x43, 0x08, 0x49, 0x83, 0xc7, 0x18, 0x49, 0x39, 0xc7, 0x75, 0xd0
};
static const uint8_t kNearbydChanReplace[] = {
    0x45, 0x8d, 0x75, 0x25, 0x45, 0x39, 0x77, 0x10, 0x74, 0x07, 0x41, 0x83, 0x7f, 0x10, 0x28, 0x75, 0x21, 0x48, 0x8b, 0x45, 0xc0, 0x49, 0x39, 0xc4, 0x73, 0x26, 0xf2, 0x41, 0x0f, 0x10, 0x4f, 0x08, 0xf2, 0x41, 0x0f, 0x11, 0x0c, 0x24, 0x49, 0x83, 0xc4, 0x08, 0x4c, 0x89, 0x65, 0xb8, 0x48, 0x8b, 0x43, 0x08, 0x49, 0x83, 0xc7, 0x18, 0x49, 0x39, 0xc7, 0x75, 0xc9
};

static UserPatcher::ProcInfo gChanProcInfos[] {
    { kProcBluetoothd, static_cast<uint32_t>(sizeof("/usr/sbin/bluetoothd") - 1), 1 },
    { kProcNearbyd,    static_cast<uint32_t>(sizeof("/usr/libexec/nearbyd") - 1), 2 }
};

static UserPatcher::BinaryModPatch gBluetoothdChanPatches[] {
    {
        CPU_TYPE_X86_64,
        UserPatcher::BinaryModPatchFlags::LocalOnly,
        kBluetoothdChanFind,
        kBluetoothdChanReplace,
        sizeof(kBluetoothdChanFind),
        0,
        1,
        UserPatcher::FileSegment::SegmentTextText,
        1
    }
};

static UserPatcher::BinaryModPatch gNearbydChanPatches[] {
    {
        CPU_TYPE_X86_64,
        UserPatcher::BinaryModPatchFlags::LocalOnly,
        kNearbydChanFind,
        kNearbydChanReplace,
        sizeof(kNearbydChanFind),
        0,
        1,
        UserPatcher::FileSegment::SegmentTextText,
        2
    }
};

static UserPatcher::BinaryModInfo gChanBinaryMods[] {
    { kProcBluetoothd, gBluetoothdChanPatches, arrsize(gBluetoothdChanPatches) },
    { kProcNearbyd,    gNearbydChanPatches,    arrsize(gNearbydChanPatches) }
};


// Diagnostics: repeated on every relevant command so the result survives the
// small kernel log buffer (the one-shot [PATCH] lines scroll out at boot).
static uint32_t gPatchCount = 0;
static uint32_t gResetCount = 0;
// Privacy / resolving-list command counters (read-only diagnostics)
static uint32_t gRlAdd = 0, gRlRemove = 0, gRlClear = 0, gRlSize = 0, gResEnable = 0, gRpaTimeout = 0, gPrivMode = 0, gLeFeat = 0;
static uint8_t  gResEnableLast = 0xff;
static int64_t  gLastPatchRet = 0x7fffffff; // 0x7fffffff == never fired
static uint16_t gLastTrigger = 0;

bool CIntelBTPatcher::init()
{
    DBGLOG(DRV_NAME, "%s", __PRETTY_FUNCTION__);
    callbackIBTPatcher = this;
    if (getKernelVersion() < KernelVersion::Monterey) {
        lilu.onKextLoadForce(&IntelBTPatcher_IOBluetoothInfo, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            callbackIBTPatcher->processKext(patcher, index, address, size);
        }, this);
    } else {
        lilu.onKextLoadForce(&IntelBTPatcher_IOUsbHostInfo, 1,
        [](void *user, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
            callbackIBTPatcher->processKext(patcher, index, address, size);
        }, this);
    }
    if (!checkKernelArgument("-ibtnochanfix")) {
        auto err = lilu.onProcLoad(gChanProcInfos, arrsize(gChanProcInfos), nullptr, this, gChanBinaryMods, arrsize(gChanBinaryMods));
        if (err != LiluAPI::Error::NoError) {
            SYSLOG(DRV_NAME, "failed to register bluetoothd/nearbyd channel user patches (%d)", err);
        }
    }
    return true;
}

void CIntelBTPatcher::free()
{
    DBGLOG(DRV_NAME, "%s", __PRETTY_FUNCTION__);
}

void CIntelBTPatcher::processKext(KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size)
{
    DBGLOG(DRV_NAME, "%s", __PRETTY_FUNCTION__);
    if (getKernelVersion() < KernelVersion::Monterey) {
        if (IntelBTPatcher_IOBluetoothInfo.loadIndex == index) {
            DBGLOG(DRV_NAME, "%s", IntelBTPatcher_IOBluetoothInfo.id);
            
            KernelPatcher::RouteRequest findQueueRequestRequest {
                "__ZN25IOBluetoothHostController17FindQueuedRequestEtP22BluetoothDeviceAddresstbPP21IOBluetoothHCIRequest",
                newFindQueueRequest,
                oldFindQueueRequest
            };
            patcher.routeMultiple(index, &findQueueRequestRequest, 1, address, size);
            if (patcher.getError() == KernelPatcher::Error::NoError) {
                DBGLOG(DRV_NAME, "routed %s", findQueueRequestRequest.symbol);
            } else {
                SYSLOG(DRV_NAME, "failed to resolve %s, error = %d", findQueueRequestRequest.symbol, patcher.getError());
                patcher.clearError();
            }
            
        }
    } else {
        if (IntelBTPatcher_IOUsbHostInfo.loadIndex == index) {
            SYSLOG(DRV_NAME, "%s", IntelBTPatcher_IOUsbHostInfo.id);
            
            KernelPatcher::RouteRequest hostDeviceRequest {
            "__ZN15IOUSBHostDevice13deviceRequestEP9IOServiceRN11StandardUSB13DeviceRequestEPvP18IOMemoryDescriptorRjP19IOUSBHostCompletionj",
                newHostDeviceRequest,
                oldHostDeviceRequest
            };
            patcher.routeMultiple(index, &hostDeviceRequest, 1, address, size);
            if (patcher.getError() == KernelPatcher::Error::NoError) {
                SYSLOG(DRV_NAME, "routed %s", hostDeviceRequest.symbol);
            } else {
                SYSLOG(DRV_NAME, "failed to resolve %s, error = %d", hostDeviceRequest.symbol, patcher.getError());
                patcher.clearError();
            }
            // USB pipe hook (io/initWithDescriptorsAndOwners) intentionally NOT routed: it panicked
            // macOS 26 at boot (IOGMD not wired). Kept compiled-out until the ABI is verified.
        }
    }
}

#pragma mark - Read-only HCI event diagnostics

#define VENDOR_USB_INTEL 0x8087

void *CIntelBTPatcher::_hookPipeInstance = nullptr;
AsyncOwnerData *CIntelBTPatcher::_interruptPipeAsyncOwner = nullptr;

// Accept-list entries the host programmed (0x2011), so matching adverts can be flagged.
struct AccEntry { uint8_t type; uint8_t addr[6]; };
static AccEntry gAcc[8];
static uint32_t gAccCount = 0;
static uint32_t gEvAdv = 0, gEvExt = 0, gEvExtConn = 0, gEvMatch = 0, gEvConnCmpl = 0;
static uint32_t gEvTypeCnt[4] = {0, 0, 0, 0};
static uint32_t gEvMatchLogged = 0;

static bool accMatches(uint8_t type, const uint8_t *addr)
{
    for (uint32_t i = 0; i < gAccCount && i < 8; i++)
        if (gAcc[i].type == type && memcmp(gAcc[i].addr, addr, 6) == 0)
            return true;
    return false;
}

static void logAddr(const char *what, uint8_t type, const uint8_t *a, int rssi, uint16_t evtType)
{
    SYSLOG(DRV_NAME, "RandomState %s type=%u addr=%02X:%02X:%02X:%02X:%02X:%02X evt=0x%04x rssi=%d",
           what, type, a[5], a[4], a[3], a[2], a[1], a[0], evtType, rssi);
}

// Parse only; never modifies the event.
static void parseHciEvent(const uint8_t *p, uint32_t n)
{
    if (n < 4 || p[0] != 0x3e) // LE Meta Event
        return;
    uint8_t sub = p[2];
    const uint8_t *d = p + 3;
    uint32_t left = n - 3;
    if (sub == 0x02 && left >= 2) { // LE Advertising Report (legacy)
        uint8_t num = d[0];
        const uint8_t *r = d + 1;
        uint32_t l = left - 1;
        for (uint8_t i = 0; i < num && l >= 10; i++) {
            uint8_t evtType = r[0], type = r[1], dl = r[8];
            if (l < (uint32_t)9 + dl + 1) break;
            gEvAdv++;
            if (type < 4) gEvTypeCnt[type]++;
            if (accMatches(type, r + 2) && gEvMatchLogged < 60) {
                gEvMatch++; gEvMatchLogged++;
                logAddr("ADV MATCH", type, r + 2, (int8_t)r[9 + dl], evtType);
            }
            r += 9 + dl + 1; l -= 9 + dl + 1;
        }
    } else if (sub == 0x0d && left >= 2) { // LE Extended Advertising Report
        uint8_t num = d[0];
        const uint8_t *r = d + 1;
        uint32_t l = left - 1;
        for (uint8_t i = 0; i < num && l >= 24; i++) {
            uint16_t evtType = r[0] | (r[1] << 8);
            uint8_t type = r[2], dl = r[23];
            if (l < (uint32_t)24 + dl) break;
            gEvExt++;
            if (evtType & 1) gEvExtConn++;
            if (type < 4) gEvTypeCnt[type]++;
            if (accMatches(type, r + 3) && gEvMatchLogged < 60) {
                gEvMatch++; gEvMatchLogged++;
                logAddr("EXTADV MATCH", type, r + 3, (int8_t)r[13], evtType);
            }
            r += 24 + dl; l -= 24 + dl;
        }
    } else if ((sub == 0x01 || sub == 0x0a) && left >= 11) { // (Enhanced) Connection Complete
        gEvConnCmpl++;
        SYSLOG(DRV_NAME, "RandomState CONN COMPLETE sub=0x%02x status=0x%02x", sub, d[0]);
        logAddr("CONN PEER", d[4], d + 5, 0, 0);
    }
}

static void asyncIOCompletion(void *owner, void *parameter, IOReturn status, uint32_t bytesTransferred)
{
    AsyncOwnerData *asyncOwner = (AsyncOwnerData *)owner;
    IOMemoryDescriptor *dataBuffer = asyncOwner->dataBuffer;
    if (status == kIOReturnSuccess && dataBuffer && bytesTransferred) {
        uint8_t buf[256];
        uint32_t n = bytesTransferred < sizeof(buf) ? bytesTransferred : sizeof(buf);
        if (dataBuffer->readBytes(0, buf, n) == n)
            parseHciEvent(buf, n);
    }
    if (asyncOwner->action)
        asyncOwner->action(asyncOwner->owner, parameter, status, bytesTransferred);
}

IOReturn CIntelBTPatcher::
newAsyncIO(void *that, IOMemoryDescriptor* dataBuffer, uint32_t dataBufferLength, IOUSBHostCompletion* completion, uint32_t completionTimeoutMs)
{
    if (that == _hookPipeInstance && completion && _interruptPipeAsyncOwner) {
        _interruptPipeAsyncOwner->action = completion->action;
        _interruptPipeAsyncOwner->owner = completion->owner;
        _interruptPipeAsyncOwner->dataBuffer = dataBuffer;
        completion->action = asyncIOCompletion;
        completion->owner = _interruptPipeAsyncOwner;
    }
    return FunctionCast(newAsyncIO, callbackIBTPatcher->oldAsyncIO)(that, dataBuffer, dataBufferLength, completion, completionTimeoutMs);
}

int CIntelBTPatcher::
newInitPipe(void *that, StandardUSB::EndpointDescriptor const *descriptor, StandardUSB::SuperSpeedEndpointCompanionDescriptor const *superDescriptor, AppleUSBHostController *controller, IOUSBHostDevice *device, IOUSBHostInterface *interface, unsigned char a7, unsigned short a8)
{
    int ret = FunctionCast(newInitPipe, callbackIBTPatcher->oldInitPipe)(that, descriptor, superDescriptor, controller, device, interface, a7, a8);
    if (device) {
        const StandardUSB::DeviceDescriptor *dd = device->getDeviceDescriptor();
        if (dd && dd->idVendor == VENDOR_USB_INTEL &&
            StandardUSB::getEndpointType(descriptor) == kIOUSBEndpointTypeInterrupt) {
            SYSLOG(DRV_NAME, "GOT YOU Interrupt PIPE (event diagnostics)");
            _hookPipeInstance = that;
            if (!_interruptPipeAsyncOwner)
                _interruptPipeAsyncOwner = new AsyncOwnerData;
        }
    }
    return ret;
}

#pragma mark - For Bigsur-, patch unhandled 0x2019 opcode

#define HCI_OP_LE_START_ENCRYPTION 0x2019

IOReturn CIntelBTPatcher::newFindQueueRequest(void *that, unsigned short arg1, void *addr, unsigned short arg2, bool arg3, void **hciRequestPtr)
{
    IOReturn ret = FunctionCast(newFindQueueRequest, callbackIBTPatcher->oldFindQueueRequest)(that, arg1, addr, arg2, arg3, hciRequestPtr);
    if (ret != 0 && arg1 == HCI_OP_LE_START_ENCRYPTION) {
        ret = FunctionCast(newFindQueueRequest, callbackIBTPatcher->oldFindQueueRequest)(that, arg1, addr, 0xffff, arg3, hciRequestPtr);
        DBGLOG(DRV_NAME, "%s ret: %d arg1: 0x%04x arg2: 0x%04x arg3: %d ptr: %p", __FUNCTION__, ret, arg1, arg2, arg3, *hciRequestPtr);
    }
    return ret;
}

#pragma mark - For Monterey+ patch for intercept HCI REQ and RESP

StandardUSB::DeviceRequest randomAddressRequest;
// Hardcoded Random Address HCI Command
const uint8_t randomAddressHci[9] = {0x05, 0x20, 0x06, 0x94, 0x50, 0x64, 0xD0, 0x78, 0x6B}; 
IOBufferMemoryDescriptor *writeHCIDescriptor = nullptr;

#define MAX_HCI_BUF_LEN             255
#define HCI_OP_RESET                0x0c03
#define HCI_OP_LE_SET_SCAN_PARAM    0x200B
// macOS on newer releases only sends the extended LE commands, so the legacy
// 0x200B trigger never fires and the random address is never programmed.
#define HCI_OP_LE_SET_EXT_SCAN_PARAM 0x2041
#define HCI_OP_LE_SET_SCAN_ENABLE   0x200C
#define HCI_OP_LE_SET_EVENT_MASK    0x2001
#define HCI_OP_LE_SET_RANDOM_ADDR   0x2005
#define HCI_OP_LE_ADD_RESOLV_LIST   0x2027
#define HCI_OP_LE_SET_ADDR_RES_EN   0x202D

// Instant Hotspot / LL privacy: bluetoothd resolves peer RPAs in software and puts only the
// identity address in the controller accept list (Apple chips get the IRK through an Apple-only
// vendor command). On this controller Mac-initiated LE connections to an RPA-advertising peer
// (iPhone) therefore never complete. Program the controller resolving list with user-supplied
// peer IRKs so the controller maps the RPA to the identity in the accept list.
// Opt-in: boot-arg ibtirk=... or NVRAM ibt-irk=..., entries "[P|R]AABBCCDDEEFF:<32 hex IRK>"
// separated by ','. Address in display order, IRK in keychain ("Remote IRK") byte order, which is
// already the HCI (little-endian) order. Key bytes are never logged.
struct RpaPeer { uint8_t type; uint8_t addr[6]; uint8_t irk[16]; };
#define RPA_MAX_PEERS 4
static RpaPeer  gRpaPeers[RPA_MAX_PEERS];
static uint32_t gRpaPeerCount = 0;
static const char *gRpaSource = "none";
static uint32_t gOwnRandomAddr = 0;    // resets where the host set its own random address
static bool     gRpaPending = false;   // set on HCI reset, consumed by the next LE Set Event Mask
static uint32_t gRpaInjects = 0, gRpaAddOk = 0;
static int64_t  gRpaLastAddRet = 0x7fffffff, gRpaLastEnRet = 0x7fffffff;

static int hexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hexBytes(const char *&p, uint8_t *out, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        int hi = hexNibble(p[0]), lo = hi < 0 ? -1 : hexNibble(p[1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)(hi << 4 | lo);
        p += 2;
    }
    return true;
}

static uint32_t rpaParse(const char *s, RpaPeer *peers)
{
    uint32_t n = 0;
    const char *p = s;
    while (*p && n < RPA_MAX_PEERS) {
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        RpaPeer e {};
        if (*p == 'R' || *p == 'r') { e.type = 1; p++; }
        else if (*p == 'P' || *p == 'p') { e.type = 0; p++; }
        uint8_t a[6];
        bool ok = hexBytes(p, a, 6) && (*p == ':' || *p == '=') && (++p, hexBytes(p, e.irk, 16)) && (*p == 0 || *p == ',' || *p == ' ');
        if (!ok) {
            SYSLOG(DRV_NAME, "RpaRL: ignoring malformed entry %u", n + 1);
            while (*p && *p != ',') p++;
            continue;
        }
        for (int i = 0; i < 6; i++) e.addr[i] = a[5 - i]; // HCI order is LSB first
        peers[n++] = e;
    }
    return n;
}

// Re-read on every controller reset, so a key set after boot applies after a Bluetooth restart.
static void rpaLoadPeers()
{
    char buf[256] = {0};
    gRpaPeerCount = 0;
    gRpaSource = "none";
    if (PE_parse_boot_argn("ibtirk", buf, sizeof(buf) - 1) && buf[0]) {
        gRpaSource = "boot-arg";
    } else {
        IORegistryEntry *options = IORegistryEntry::fromPath("/options", gIODTPlane);
        if (options) {
            OSObject *obj = options->copyProperty("ibt-irk");
            if (OSData *d = OSDynamicCast(OSData, obj)) {
                if (d->getLength() > 0 && d->getLength() < sizeof(buf)) {
                    memcpy(buf, d->getBytesNoCopy(), d->getLength());
                    gRpaSource = "nvram";
                }
            } else if (OSString *str = OSDynamicCast(OSString, obj)) {
                if (str->getLength() > 0 && str->getLength() < sizeof(buf)) {
                    strlcpy(buf, str->getCStringNoCopy(), sizeof(buf));
                    gRpaSource = "nvram";
                }
            }
            OSSafeReleaseNULL(obj);
            options->release();
        }
    }
    if (buf[0])
        gRpaPeerCount = rpaParse(buf, gRpaPeers);
    memset(buf, 0, sizeof(buf));
}

// Synchronous injected HCI command on the control pipe (same path as the random address patch).
static IOReturn rpaSendHci(void *that, IOService *provider, const uint8_t *cmd, uint16_t cmdLen, unsigned int timeout)
{
    StandardUSB::DeviceRequest req;
    req.bmRequestType = makeDeviceRequestbmRequestType(kRequestDirectionOut, kRequestTypeClass, kRequestRecipientInterface);
    req.bRequest = 0xE0;
    req.wIndex = 0;
    req.wValue = 0;
    req.wLength = cmdLen;
    unsigned int len = cmdLen;
    IOBufferMemoryDescriptor *desc = IOBufferMemoryDescriptor::withBytes(cmd, cmdLen, kIODirectionOut);
    if (!desc)
        return kIOReturnNoMemory;
    desc->prepare(kIODirectionOut);
    IOReturn ret = FunctionCast(CIntelBTPatcher::newHostDeviceRequest, callbackIBTPatcher->oldHostDeviceRequest)(that, provider, req, nullptr, desc, len, nullptr, timeout);
    desc->complete();
    bzero(desc->getBytesNoCopy(), cmdLen); // don't leave the IRK in freed memory
    desc->release();
    return ret;
}

// Runs right after HCI reset (before bluetoothd enables scanning/advertising), when the
// controller accepts resolving-list changes and the address-resolution enable.
static void rpaProgramResolvingList(void *that, IOService *provider, unsigned int timeout)
{
    uint8_t cmd[3 + 39];
    gRpaInjects++;
    gRpaAddOk = 0;
    for (uint32_t i = 0; i < gRpaPeerCount; i++) {
        cmd[0] = HCI_OP_LE_ADD_RESOLV_LIST & 0xff;
        cmd[1] = HCI_OP_LE_ADD_RESOLV_LIST >> 8;
        cmd[2] = 39;
        cmd[3] = gRpaPeers[i].type;
        memcpy(cmd + 4, gRpaPeers[i].addr, 6);
        memcpy(cmd + 10, gRpaPeers[i].irk, 16);
        memset(cmd + 26, 0, 16); // local IRK: bluetoothd sets its own random address itself
        IOReturn ret = rpaSendHci(that, provider, cmd, sizeof(cmd), timeout);
        gRpaLastAddRet = ret;
        if (ret == kIOReturnSuccess) gRpaAddOk++;
        IOSleep(10); // let the controller complete it before the next command
    }
    memset(cmd, 0, sizeof(cmd));
    const uint8_t enable[4] = {HCI_OP_LE_SET_ADDR_RES_EN & 0xff, HCI_OP_LE_SET_ADDR_RES_EN >> 8, 1, 1};
    gRpaLastEnRet = rpaSendHci(that, provider, enable, sizeof(enable), timeout);
    IOSleep(10);
    SYSLOG(DRV_NAME, "RpaRL: programmed resolving list peers=%u sent=%u lastAddRet=%lld enableRet=%lld injects=%u source=%s",
           gRpaPeerCount, gRpaAddOk, (long long)gRpaLastAddRet, (long long)gRpaLastEnRet, gRpaInjects, gRpaSource);
}

IOReturn CIntelBTPatcher::newHostDeviceRequest(void *that, IOService *provider, StandardUSB::DeviceRequest &request, void *data, IOMemoryDescriptor *descriptor, unsigned int &length, IOUSBHostCompletion *completion, unsigned int timeout)
{
    HciCommandHdr *hdr = nullptr;
    uint32_t hdrLen = 0;
    char hciBuf[MAX_HCI_BUF_LEN] = {0};
    
    if (data == nullptr) {
        if (descriptor != nullptr &&
            (getKernelVersion() < KernelVersion::Sequoia || !descriptor->prepare(kIODirectionOut))) {
            if (descriptor->getLength() > 0) {
                descriptor->readBytes(0, hciBuf, min(descriptor->getLength(), MAX_HCI_BUF_LEN));
                hdrLen = (uint32_t)min(descriptor->getLength(), MAX_HCI_BUF_LEN);
            }
            if (getKernelVersion() >= KernelVersion::Sequoia)
                descriptor->complete(kIODirectionOut);
        }
        hdr = (HciCommandHdr *)hciBuf;
        if (hdr->opcode == HCI_OP_LE_SET_SCAN_PARAM || hdr->opcode == HCI_OP_LE_SET_EXT_SCAN_PARAM) {
            if (!_randomAddressInit) {
                const unsigned int origLength = length;
                const uint16_t trigger = hdr->opcode;
                randomAddressRequest.bmRequestType = makeDeviceRequestbmRequestType(kRequestDirectionOut, kRequestTypeClass, kRequestRecipientInterface);
                randomAddressRequest.bRequest = 0xE0;
                randomAddressRequest.wIndex = 0;
                randomAddressRequest.wValue = 0;
                randomAddressRequest.wLength = 9;
                length = 9;
                if (writeHCIDescriptor == nullptr)
                    writeHCIDescriptor = IOBufferMemoryDescriptor::withBytes(randomAddressHci, 9, kIODirectionOut);
                writeHCIDescriptor->prepare(kIODirectionOut);
                IOReturn ret = FunctionCast(newHostDeviceRequest, callbackIBTPatcher->oldHostDeviceRequest)(that, provider, randomAddressRequest, nullptr, writeHCIDescriptor, length, nullptr, timeout);
                writeHCIDescriptor->complete();
                const char *randAddressDump = _hexDumpHCIData((uint8_t *)randomAddressHci, 9);
                if (randAddressDump) {
                    SYSLOG(DRV_NAME, "[PATCH] Sending Random Address HCI %lld %s", ret, randAddressDump);
                    IOFree((void *)randAddressDump, 9 * 3 + 1);
                }
                _randomAddressInit = true;
                gPatchCount++;
                gLastPatchRet = ret;
                gLastTrigger = trigger;
                // The injected request overwrote the in/out length; for the new extended
                // trigger restore it (legacy 0x200B path is left exactly as upstream).
                if (trigger == HCI_OP_LE_SET_EXT_SCAN_PARAM)
                    length = origLength;
                SYSLOG(DRV_NAME, "[PATCH] Resend LE SCAN PARAM HCI %lld (trigger 0x%04x)", ret, trigger);
            }
        }
    } else {
        hdr = (HciCommandHdr *)data;
        hdrLen = request.wLength - 3;
    }
    if (hdr) {
        // HCI reset, we need to send Random address again
        if (hdr->opcode == HCI_OP_RESET) {
            _randomAddressInit = false;
            gResetCount++;
            SYSLOG(DRV_NAME, "RandomState HCI reset seen resets=%u", gResetCount);
            rpaLoadPeers();
            gRpaPending = gRpaPeerCount > 0;
            SYSLOG(DRV_NAME, "RpaRL: reset, peers=%u source=%s", gRpaPeerCount, gRpaSource);
        } else if (hdr->opcode == HCI_OP_LE_SET_EVENT_MASK && gRpaPending) {
            gRpaPending = false;
            rpaProgramResolvingList(that, provider, timeout);
        } else if (hdr->opcode == HCI_OP_LE_SET_RANDOM_ADDR && !_randomAddressInit) {
            // bluetoothd set its own resolvable random address (Tahoe does this before the scan
            // parameters). Keep it: the fixed fallback would replace it, and a bonded peer then
            // can't resolve us when we initiate (LE encryption fails with PIN or Key Missing).
            _randomAddressInit = true;
            gOwnRandomAddr++;
            SYSLOG(DRV_NAME, "RandomState host set its own random address, fallback skipped (count=%u)", gOwnRandomAddr);
        }
        switch (hdr->opcode) {
            case 0x2003: gLeFeat++; break;
            case 0x2027: gRlAdd++;
                SYSLOG(DRV_NAME, "RandomState RL add len=%u idType=%u", hdr->len, hdr->len ? hdr->data[0] : 0xff); break;
            case 0x2028: gRlRemove++; break;
            case 0x2029: gRlClear++; break;
            case 0x202a: gRlSize++; break;
            case 0x202d: gResEnable++; gResEnableLast = hdr->len ? hdr->data[0] : 0xff;
                SYSLOG(DRV_NAME, "RandomState address resolution enable=%u", gResEnableLast); break;
            case 0x202e: gRpaTimeout++; break;
            case 0x204e: gPrivMode++; break;
            case 0x2010: gAccCount = 0; break; // clear accept list
            case 0x2012: // remove from accept list: type, addr[6]
                if (hdr->len >= 7) {
                    for (uint32_t i = 0; i < gAccCount && i < 8; i++) {
                        if (gAcc[i].type == hdr->data[0] && memcmp(gAcc[i].addr, hdr->data + 1, 6) == 0) {
                            gAcc[i] = gAcc[gAccCount - 1];
                            gAccCount--;
                            break;
                        }
                    }
                }
                break;
            case 0x2011: // add to accept list: type, addr[6]
                if (hdr->len >= 7) {
                    uint32_t i = gAccCount < 8 ? gAccCount : 7;
                    gAcc[i].type = hdr->data[0];
                    memcpy(gAcc[i].addr, hdr->data + 1, 6);
                    if (gAccCount < 8) gAccCount++;
                }
                break;
            default: break;
        }
        if (hdr->opcode == 0x2043 || hdr->opcode == 0x2041)
            SYSLOG(DRV_NAME, "RandomState events: adv=%u ext=%u extConnectable=%u types[pub,rnd,rpaPub,rpaRnd]=%u,%u,%u,%u match=%u connCmpl=%u accCount=%u pipe=%d",
                   gEvAdv, gEvExt, gEvExtConn, gEvTypeCnt[0], gEvTypeCnt[1], gEvTypeCnt[2], gEvTypeCnt[3], gEvMatch, gEvConnCmpl, gAccCount,
                   CIntelBTPatcher::_hookPipeInstance != nullptr);
        if (hdr->opcode == 0x2043 || hdr->opcode == 0x2041)
            SYSLOG(DRV_NAME, "RandomState privacy: rpaPeers=%u rpaInjects=%u rpaAddOk=%u rpaEnRet=%lld leFeat=%u rlAdd=%u rlRemove=%u rlClear=%u rlSize=%u resEnableCmds=%u lastEnable=%d rpaTimeout=%u privMode=%u",
                   gRpaPeerCount, gRpaInjects, gRpaAddOk, (long long)gRpaLastEnRet, gLeFeat, gRlAdd, gRlRemove, gRlClear, gRlSize, gResEnable, gResEnableLast == 0xff ? -1 : (int)gResEnableLast, gRpaTimeout, gPrivMode);
        if (hdr->opcode == 0x200B || hdr->opcode == 0x2036 || hdr->opcode == 0x2041 || hdr->opcode == 0x2043)
            SYSLOG(DRV_NAME, "RandomState op=0x%04x init=%d patches=%u lastRet=%lld lastTrigger=0x%04x resets=%u",
                   hdr->opcode, _randomAddressInit, gPatchCount, (long long)gLastPatchRet, gLastTrigger, gResetCount);
#if DEBUG
        DBGLOG(DRV_NAME, "[%s] bRequest: 0x%x direction: %s type: %s recipient: %s wValue: 0x%02x wIndex: 0x%02x opcode: 0x%04x len: %d length: %d async: %d", provider->getName(), request.bRequest, requestDirectionNames[(request.bmRequestType & kDeviceRequestDirectionMask) >> kDeviceRequestDirectionPhase], requestRecipientNames[(request.bmRequestType & kDeviceRequestRecipientMask) >> kDeviceRequestRecipientPhase], requestTypeNames[(request.bmRequestType & kDeviceRequestTypeMask) >> kDeviceRequestTypePhase], request.wValue, request.wIndex, hdr->opcode, hdr->len, request.wLength, completion != nullptr);
        if (hdrLen) {
            const char *dump = _hexDumpHCIData((uint8_t *)hdr, hdrLen);
            if (dump) {
                DBGLOG(DRV_NAME, "[Request]: %s", dump);
                IOFree((void *)dump, hdrLen * 3 + 1);
            }
        }
#endif
    }
    return FunctionCast(newHostDeviceRequest, callbackIBTPatcher->oldHostDeviceRequest)(that, provider, request, data, descriptor, length, completion, timeout);
}
