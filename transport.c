/* Win32 HID feature transport for Razer Viper V3 Pro (PID 0x00C0 / 0x00C1). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <wchar.h>

enum {
    REPORT_BYTES = 91,
    ARG_BYTES = 80,
    MOUSE_TX = 0x1f,
    RECEIVER_TX = 0xff,
    DEVICE_LIMIT = 32
};
enum { ST_IO_ERROR = -1, ST_SHORT_REPLY = -2, ST_ACCESS_DENIED = -3, ST_DISCONNECTED = -4 };

typedef struct {
    DWORD cbSize;
    GUID InterfaceClassGuid;
    DWORD Flags;
    ULONG_PTR Reserved;
} ViperInterface;

typedef struct {
    DWORD cbSize;
    GUID ClassGuid;
    DWORD DevInst;
    ULONG_PTR Reserved;
} ViperDevInfo;

typedef struct {
    ULONG size;
    USHORT vendor, product, version;
} ViperAttributes;

typedef struct {
    USHORT usage, page, inputLen, outputLen, featureLen;
    USHORT reserved[17];
    USHORT links, inBtns, inVals, inData, outBtns, outVals, outData;
    USHORT featBtns, featVals, featData;
} ViperCaps;

typedef void (WINAPI *HidGuidFn)(GUID *);
typedef BOOLEAN (WINAPI *HidAttrFn)(HANDLE, ViperAttributes *);
typedef BOOLEAN (WINAPI *HidPreparsedFn)(HANDLE, void **);
typedef BOOLEAN (WINAPI *HidFreeFn)(void *);
typedef LONG (WINAPI *HidCapsFn)(void *, ViperCaps *);
typedef BOOLEAN (WINAPI *HidReportFn)(HANDLE, void *, ULONG);
typedef HANDLE (WINAPI *SetupListFn)(const GUID *, LPCWSTR, HWND, DWORD);
typedef BOOL (WINAPI *SetupEnumFn)(HANDLE, void *, const GUID *, DWORD, ViperInterface *);
typedef BOOL (WINAPI *SetupDetailFn)(HANDLE, ViperInterface *, void *, DWORD, DWORD *, void *);
typedef BOOL (WINAPI *SetupDestroyFn)(HANDLE);
typedef HANDLE (WINAPI *SetupCreateFn)(const GUID *, HWND);
typedef BOOL (WINAPI *SetupOpenIfaceFn)(HANDLE, LPCWSTR, DWORD, ViperInterface *);
typedef DWORD (WINAPI *CmGetParentFn)(DWORD *, DWORD, ULONG);
typedef DWORD (WINAPI *CmGetDevIdFn)(DWORD, LPWSTR, ULONG, ULONG);
typedef DWORD (WINAPI *CmGetIfaceListSizeFn)(ULONG *, const GUID *, LPCWSTR, ULONG);
typedef DWORD (WINAPI *CmGetIfaceListFn)(const GUID *, LPCWSTR, LPWSTR, ULONG, ULONG);
typedef DWORD (WINAPI *CmGetDevNodeRegPropFn)(DWORD, ULONG, ULONG *, void *, ULONG *, ULONG);

static struct {
    HMODULE hid, setup, cfgmgr;
    HidGuidFn guid;
    HidAttrFn attributes;
    HidPreparsedFn preparsed;
    HidFreeFn freePreparsed;
    HidCapsFn caps;
    HidReportFn set, get;
    SetupListFn list;
    SetupEnumFn enumerate;
    SetupDetailFn detail;
    SetupDestroyFn destroy;
    SetupCreateFn createList;
    SetupOpenIfaceFn openIface;
    CmGetParentFn cmParent;
    CmGetDevIdFn cmDevId;
    CmGetIfaceListSizeFn cmIfaceSize;
    CmGetIfaceListFn cmIfaceList;
    CmGetDevNodeRegPropFn cmRegProp;
    int ready;
} api;

static CRITICAL_SECTION guard;
static volatile LONG guardState;
static HANDLE active = INVALID_HANDLE_VALUE;
static int activePid, deviceCount, activeUsbSpeed = -1;
static int discoveredPids[DEVICE_LIMIT];
static wchar_t discoveredIdentities[DEVICE_LIMIT][80];
static int discoveredProbed[DEVICE_LIMIT];
wchar_t deviceNames[DEVICE_LIMIT][128];
wchar_t devicePaths[DEVICE_LIMIT][512];

static void enterTransport(void) {
    for (;;) {
        LONG prev = InterlockedCompareExchange(&guardState, 1, 0);
        if (prev == 0) {
            InitializeCriticalSection(&guard);
            InterlockedExchange(&guardState, 2);
            break;
        }
        if (prev == 2) break;
        Sleep(0);
    }
    EnterCriticalSection(&guard);
}

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif

static int loadApi(void) {
    if (api.ready) return 1;
    api.hid = LoadLibraryExW(L"hid.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    api.setup = LoadLibraryExW(L"setupapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!api.hid || !api.setup) goto fail;
    api.guid = (HidGuidFn)(void *)GetProcAddress(api.hid, "HidD_GetHidGuid");
    api.attributes = (HidAttrFn)(void *)GetProcAddress(api.hid, "HidD_GetAttributes");
    api.preparsed = (HidPreparsedFn)(void *)GetProcAddress(api.hid, "HidD_GetPreparsedData");
    api.freePreparsed = (HidFreeFn)(void *)GetProcAddress(api.hid, "HidD_FreePreparsedData");
    api.caps = (HidCapsFn)(void *)GetProcAddress(api.hid, "HidP_GetCaps");
    api.set = (HidReportFn)(void *)GetProcAddress(api.hid, "HidD_SetFeature");
    api.get = (HidReportFn)(void *)GetProcAddress(api.hid, "HidD_GetFeature");
    api.list = (SetupListFn)(void *)GetProcAddress(api.setup, "SetupDiGetClassDevsW");
    api.enumerate = (SetupEnumFn)(void *)GetProcAddress(api.setup, "SetupDiEnumDeviceInterfaces");
    api.detail = (SetupDetailFn)(void *)GetProcAddress(api.setup, "SetupDiGetDeviceInterfaceDetailW");
    api.destroy = (SetupDestroyFn)(void *)GetProcAddress(api.setup, "SetupDiDestroyDeviceInfoList");
    api.createList = (SetupCreateFn)(void *)GetProcAddress(api.setup, "SetupDiCreateDeviceInfoList");
    api.openIface = (SetupOpenIfaceFn)(void *)GetProcAddress(api.setup, "SetupDiOpenDeviceInterfaceW");
    api.cfgmgr = LoadLibraryExW(L"cfgmgr32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (api.cfgmgr) {
        api.cmParent = (CmGetParentFn)(void *)GetProcAddress(api.cfgmgr, "CM_Get_Parent");
        api.cmDevId = (CmGetDevIdFn)(void *)GetProcAddress(api.cfgmgr, "CM_Get_Device_IDW");
        api.cmIfaceSize = (CmGetIfaceListSizeFn)(void *)GetProcAddress(api.cfgmgr, "CM_Get_Device_Interface_List_SizeW");
        api.cmIfaceList = (CmGetIfaceListFn)(void *)GetProcAddress(api.cfgmgr, "CM_Get_Device_Interface_ListW");
        api.cmRegProp = (CmGetDevNodeRegPropFn)(void *)GetProcAddress(api.cfgmgr, "CM_Get_DevNode_Registry_PropertyW");
    }
    api.ready = api.guid && api.attributes && api.preparsed && api.freePreparsed &&
                api.caps && api.set && api.get && api.list && api.enumerate &&
                api.detail && api.destroy;
    if (api.ready) return 1;
fail:
    if (api.hid) { FreeLibrary(api.hid); api.hid = NULL; }
    if (api.setup) { FreeLibrary(api.setup); api.setup = NULL; }
    return 0;
}

/* Zero desired access allows HidD_SetFeature / HidD_GetFeature without
   requiring exclusive read/write permissions on HID collections. */
static HANDLE openFeature(const wchar_t *path) {
    return CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}
static HANDLE (*openFeatureFn)(const wchar_t *) = openFeature;
static BOOL (WINAPI *closeTransportHandle)(HANDLE);

static int compatible(HANDLE h) {
    ViperAttributes attr = { sizeof(attr), 0, 0, 0 };
    void *pp = NULL;
    ViperCaps caps;
    int pid = 0;
    if (!api.attributes(h, &attr) || attr.vendor != 0x1532 ||
        (attr.product != 0xc0 && attr.product != 0xc1)) return 0;
    if (!api.preparsed(h, &pp)) return 0;
    if (api.caps(pp, &caps) == 0x00110000 && caps.featureLen == REPORT_BYTES) pid = attr.product;
    api.freePreparsed(pp);
    return pid;
}

static void addInterface(const wchar_t *path) {
    HANDLE h;
    int pid, i;
    const wchar_t *instance, *end;
    wchar_t id[80];
    size_t n;
    if (deviceCount >= DEVICE_LIMIT || !path) return;
    if (wcslen(path) >= 512) return;
    for (i = 0; i < deviceCount; ++i)
        if (!_wcsicmp(devicePaths[i], path)) return;
    {
        wchar_t upper[512];
        lstrcpynW(upper, path, 512);
        CharUpperBuffW(upper, lstrlenW(upper));
        if (!wcsstr(upper, L"VID_1532") ||
            (!wcsstr(upper, L"PID_00C0") && !wcsstr(upper, L"PID_00C1"))) return;
    }
    h = openFeatureFn(path);
    if (h == INVALID_HANDLE_VALUE) return;
    pid = compatible(h);
    closeTransportHandle(h);
    if (!pid) return;
    /* Preserve the PnP instance fragment so equal-model choices look distinct. */
    instance = wcschr(path, L'#');
    if (instance) instance = wcschr(instance + 1, L'#');
    instance = instance ? instance + 1 : path;
    end = wcschr(instance, L'#');
    n = end ? (size_t)(end - instance) : wcslen(instance);
    if (n >= 80) n = 79;
    memcpy(id, instance, n * sizeof(wchar_t));
    id[n] = 0;
    {
        int dupIdx = -1;
        for (i = 0; i < deviceCount; ++i) {
            if (discoveredPids[i] == pid && discoveredIdentities[i][0] &&
                !_wcsicmp(discoveredIdentities[i], id)) {
                dupIdx = i;
                break;
            }
        }
        if (dupIdx >= 0) {
            int rankNew = -1;
            {
                HANDLE hNew = openFeatureFn(path);
                if (hNew != INVALID_HANDLE_VALUE) {
                    rankNew = 1;
                    closeTransportHandle(hNew);
                }
            }
            if (discoveredProbed[dupIdx] < 0) {
                HANDLE hOld = openFeatureFn(devicePaths[dupIdx]);
                if (hOld != INVALID_HANDLE_VALUE) {
                    discoveredProbed[dupIdx] = 1;
                    closeTransportHandle(hOld);
                } else {
                    discoveredProbed[dupIdx] = -1;
                }
            }
            if (rankNew > discoveredProbed[dupIdx]) {
                lstrcpynW(devicePaths[dupIdx], path, 512);
                discoveredProbed[dupIdx] = rankNew;
            }
            return;
        }
    }
    lstrcpynW(deviceNames[deviceCount], pid == 0xc0 ? L"Viper V3 Pro USB  " : L"Viper V3 Pro Wireless  ", 128);
    {
        int curLen = lstrlenW(deviceNames[deviceCount]);
        if (curLen < 127) lstrcpynW(deviceNames[deviceCount] + curLen, id, 128 - curLen);
    }
    lstrcpynW(devicePaths[deviceCount], path, 512);
    lstrcpynW(discoveredIdentities[deviceCount], id, 80);
    discoveredPids[deviceCount] = pid;
    discoveredProbed[deviceCount] = -1;
    ++deviceCount;
}

int discover(void) {
    GUID guid;
    HANDLE list;
    DWORD i;
    int count;
    enterTransport();
    deviceCount = 0;
    if (!loadApi()) goto done;
    api.guid(&guid);
    list = api.list(&guid, NULL, NULL, 0x12); /* PRESENT | DEVICEINTERFACE */
    if (list == INVALID_HANDLE_VALUE) goto done;
    for (i = 0; deviceCount < DEVICE_LIMIT; ++i) {
        ViperInterface iface = { 0 };
        BYTE *detail;
        DWORD size = 0;
        iface.cbSize = sizeof(iface);
        if (!api.enumerate(list, NULL, &guid, i, &iface)) break;
        api.detail(list, &iface, NULL, 0, &size, NULL);
        if (size < 6 || size > 65536) continue;
        detail = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
        if (!detail) break;
        *(DWORD *)detail = sizeof(void *) == 8 ? 8 : 6;
        if (api.detail(list, &iface, detail, size, NULL, NULL))
            addInterface((const wchar_t *)(detail + sizeof(DWORD)));
        HeapFree(GetProcessHeap(), 0, detail);
    }
    api.destroy(list);
done:
    count = deviceCount;
    LeaveCriticalSection(&guard);
    return count;
}

static BYTE packetXor(const BYTE *p) {
    int j;
    BYTE v = 0;
    for (j = 3; j <= 88; ++j) v ^= p[j];
    return v;
}

static int matches(const BYTE *r, const BYTE *t) {
    return r[0] == 0 && r[2] == t[2] && r[7] == t[7] &&
           r[8] == t[8] && r[89] == packetXor(r);
}

static BOOL WINAPI defaultCloseTransportHandle(HANDLE h) { return CloseHandle(h); }
static BOOL (WINAPI *closeTransportHandle)(HANDLE) = defaultCloseTransportHandle;

static int classifyIoError(HANDLE h) {
    DWORD err = GetLastError();
    if (err == ERROR_ACCESS_DENIED) return ST_ACCESS_DENIED;
    if (err == ERROR_DEVICE_NOT_CONNECTED || err == ERROR_GEN_FAILURE || err == ERROR_INVALID_HANDLE) {
        if (h != INVALID_HANDLE_VALUE && h == active) {
            active = INVALID_HANDLE_VALUE;
            activePid = 0;
            if (err != ERROR_INVALID_HANDLE && closeTransportHandle) closeTransportHandle(h);
        }
        return ST_DISCONNECTED;
    }
    return ST_IO_ERROR;
}

static int exchangeStatus(HANDLE h, int txid, int cls, int cmd, const BYTE *args,
                          int len, BYTE *out, int *replyStatus) {
    BYTE t[REPORT_BYTES] = {0}, r[REPORT_BYTES];
    int attempt, poll, matched, readOnly;
    if (replyStatus) *replyStatus = -1;
    /* Snapshot the payload first: a caller may reuse its reply buffer. */
    if (len > 0 && len <= ARG_BYTES && args) memcpy(t + 9, args, len);
    if (out) memset(out, 0, ARG_BYTES);
    if (h == INVALID_HANDLE_VALUE || len < 0 || len > ARG_BYTES ||
        (len && !args) || (unsigned)cls > 255 || (unsigned)cmd > 255) return 0;
    readOnly = (cmd & 0x80) != 0;
    if (cls == 0x0b && cmd == 0x86) {
        if (!((len == 4 && (t[9] == 1 || t[9] == 2 || t[9] == 0x15)) ||
              (len == 17 && t[9] == 0x1f) ||
              (len == 24 && (t[9] == 0x13 || t[9] == 0x14)))) return 0;
        readOnly = (t[9] == 2 || t[9] == 0x1f || t[9] == 0x14);
    }
    t[2] = (BYTE)txid; t[6] = (BYTE)len; t[7] = (BYTE)cls; t[8] = (BYTE)cmd;
    t[89] = packetXor(t);
    for (attempt = 0; attempt < 3; ++attempt) {
        int busyReply = 0;
        if (replyStatus) *replyStatus = -1;
        if (!api.set(h, t, REPORT_BYTES)) { if (replyStatus) *replyStatus = classifyIoError(h); return 0; }
        Sleep(attempt ? 65 : 30);
        matched = 0;
        for (poll = 0; poll < 5; ++poll) {
            memset(r, 0, sizeof(r));
            if (!api.get(h, r, REPORT_BYTES)) { if (replyStatus) *replyStatus = classifyIoError(h); return 0; }
            matched = matches(r, t);
            if (matched && replyStatus) *replyStatus = r[1];
            if (matched && cls == 0x0b && cmd == 0x86 &&
                r[1] == 3 && r[6] >= 4 && r[6] <= ARG_BYTES && r[9] == 0xbb) {
                /* v1.15.09 explicit SPI BUSY: lock was not acquired, safe to retry this attempt. */
                if (replyStatus) *replyStatus = 1;
                busyReply = 1;
                break;
            }
            if (matched && r[1] == 2) {
                int rlen = r[6];
                int need = 0;
                if (rlen > ARG_BYTES) {
                    if (replyStatus) *replyStatus = -1;
                    return 0;
                }
                if (cls == 0x0b && cmd == 0x86) need = (t[9] == 0x1f ? 17 : ((t[9] == 0x13 || t[9] == 0x14) ? 24 : 4));
                else if (cls == 0x00 && cmd == 0x81) need = 2;
                else if (cls == 0x00 && cmd == 0x87) need = 4;
                else if (cls == 0x00 && cmd == 0xc0) need = len == 1 ? 1 : 2;
                else if (cls == 0x00 && cmd == 0x93) need = 8;
                else if (cls == 0x02 && cmd == 0x84) need = 9;
                else if (cls == 0x02 && cmd == 0x8c) need = 10;
                else if (cls == 0x04 && cmd == 0x86) need = 10;
                else if (cls == 0x07 && (cmd == 0x80 || cmd == 0x83 || cmd == 0x84)) need = 2;
                else if (cls == 0x0b && cmd == 0x85) need = 5;
                else if (cls == 0x0b && cmd == 0x8b) need = 4;
                else if (cls == 0x0b && (cmd == 0x92 || cmd == 0x94)) need = 3;
                else if (cls == 0x0b && cmd == 0x93) need = len >= 5 ? len : 5;
                else if (cls == 0x0b && (cmd == 0x90 || cmd == 0x91)) need = 2;
                else if ((cmd & 0x80) && len > 0) need = 1;
                if (rlen < need || rlen > ARG_BYTES) {
                    if (replyStatus) *replyStatus = -1;
                    return 0;
                }
                if (cls == 0x0b && cmd == 0x85 && rlen == 5 && r[11] == 4 && r[12] <= r[13]) {
                    if (replyStatus) *replyStatus = -2;
                    return 0;
                }
                if (cls == 0x0b && cmd == 0x86 &&
                    (r[9] != 0xaa || (t[9] != 0x1f && t[9] != 0x13 && t[9] != 0x14 && t[9] != 0x15 &&
                                      (r[10] != t[10] || r[11] != t[11])))) {
                    /* Stock dispatchers echo unchanged arguments as success. */
                    if (replyStatus && (t[9] == 0x1f || t[9] == 0x13 || t[9] == 0x14 || t[9] == 0x15 || !memcmp(r + 9, t + 9, 4))) *replyStatus = 5;
                    return 0;
                }
                if (out) {
                    memset(out, 0, ARG_BYTES);
                    if (rlen > 0 && rlen <= ARG_BYTES) memcpy(out, r + 9, rlen);
                }
                return 1;
            }
            if (matched && r[1] == 1 && r[6] > ARG_BYTES) {
                if (replyStatus) *replyStatus = -1;
                return 0;
            }
            if (matched && r[1] != 0 && r[1] != 1) break;
            if (matched && r[1] == 1 && cls == 0x0b && cmd == 0x86) break;
            if (poll + 1 < 5) Sleep(15);
        }
        /* For writes, ONLY retry when this exact attempt returned explicit BUSY
           (proving the write did not execute). Any timeout/unknown stops immediately. */
        if (busyReply) continue;
        if (!readOnly) break;
        if (matched && r[1] != 0 && r[1] != 1 && r[1] != 4) break;
    }
    return 0;
}

static int exchange(HANDLE h, int txid, int cls, int cmd, const BYTE *args,
                    int len, BYTE *out) {
    return exchangeStatus(h, txid, cls, cmd, args, len, out, NULL);
}

/* One read-only probe. Only a matching ACK proves register access.
   BUSY (status 1), timeout (4), or malformed reply stay inconclusive (-1). */
int probeSensorHook(void) {
    BYTE args[4] = {2, 13, 0x48, 0};
    int status, ok;
    enterTransport();
    ok = exchangeStatus(active, MOUSE_TX, 11, 0x86, args, 4, NULL, &status);
    LeaveCriticalSection(&guard);
    if (ok) return 1;
    return status == 5 ? 0 : -1;
}

int discoveredPid(int index) {
    int p;
    enterTransport();
    p = (index >= 0 && index < deviceCount) ? discoveredPids[index] : 0;
    LeaveCriticalSection(&guard);
    return p;
}

/* Query Windows negotiated USB link speed via parent USB hub IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX.
   Returns 0=Low, 1=Full, 2=High, 3=Super, or -1=Unknown. No admin privileges required. */
static int queryUsbSpeedForPath(const wchar_t *path) {
    static const GUID hubGuid = {0xf18a0e88U, 0xc30cU, 0x11d0U, {0x88, 0x15, 0x00, 0xa0, 0xc9, 0x06, 0xbe, 0xd8}};
    HANDLE set;
    ViperInterface iface;
    ViperDevInfo node;
    DWORD needed = 0, devInst = 0;
    int step;
    if (!path || !path[0] || !api.createList || !api.openIface || !api.detail || !api.destroy ||
        !api.cmParent || !api.cmDevId || !api.cmIfaceSize || !api.cmIfaceList || !api.cmRegProp)
        return -1;
    set = api.createList(NULL, NULL);
    if (set == INVALID_HANDLE_VALUE) return -1;
    memset(&iface, 0, sizeof(iface));
    memset(&node, 0, sizeof(node));
    iface.cbSize = sizeof(iface);
    node.cbSize = sizeof(node);
    if (!api.openIface(set, path, 0, &iface)) {
        api.destroy(set);
        return -1;
    }
    (void)api.detail(set, &iface, NULL, 0, &needed, &node);
    devInst = node.DevInst;
    api.destroy(set);
    if (!devInst) return -1;
    for (step = 0; step < 8; ++step) {
        DWORD parent = 0;
        wchar_t hubId[260];
        ULONG hubLen = 0;
        if (api.cmParent(&parent, devInst, 0) != 0 || !parent) break;
        if (api.cmDevId(parent, hubId, 260, 0) == 0 &&
            api.cmIfaceSize(&hubLen, &hubGuid, hubId, 0) == 0 &&
            hubLen > 2 && hubLen <= 512) {
            wchar_t hubPath[512];
            if (api.cmIfaceList(&hubGuid, hubId, hubPath, hubLen, 0) == 0 && hubPath[0]) {
                DWORD portNum = 0;
                ULONG regType = 0, portLen = sizeof(portNum);
                if (api.cmRegProp(devInst, 0x1DU, &regType, &portNum, &portLen, 0) == 0 && portNum > 0) {
                    HANDLE hHub = CreateFileW(hubPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                              NULL, OPEN_EXISTING, 0, NULL);
                    if (hHub == INVALID_HANDLE_VALUE)
                        hHub = CreateFileW(hubPath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                           NULL, OPEN_EXISTING, 0, NULL);
                    if (hHub != INVALID_HANDLE_VALUE) {
                        BYTE ioBuf[512];
                        DWORD retBytes = 0;
                        BOOL ok;
                        memset(ioBuf, 0, sizeof(ioBuf));
                        ioBuf[0] = (BYTE)(portNum & 0xFFU);
                        ioBuf[1] = (BYTE)((portNum >> 8) & 0xFFU);
                        ioBuf[2] = (BYTE)((portNum >> 16) & 0xFFU);
                        ioBuf[3] = (BYTE)((portNum >> 24) & 0xFFU);
                        ok = DeviceIoControl(hHub, 0x00220448U, ioBuf, (DWORD)sizeof(ioBuf),
                                             ioBuf, (DWORD)sizeof(ioBuf), &retBytes, NULL);
                        CloseHandle(hHub);
                        if (ok && retBytes >= 35) {
                            DWORD connStatus = (DWORD)ioBuf[31] | ((DWORD)ioBuf[32] << 8) |
                                               ((DWORD)ioBuf[33] << 16) | ((DWORD)ioBuf[34] << 24);
                            if (connStatus == 1U && ioBuf[23] <= 3U)
                                return (int)ioBuf[23];
                        }
                    }
                    return -1;
                }
            }
        }
        devInst = parent;
    }
    return -1;
}

static void closeActive(void) {
    activeUsbSpeed = -1;
    if (active != INVALID_HANDLE_VALUE) CloseHandle(active);
    active = INVALID_HANDLE_VALUE;
    activePid = 0;
}

static int mouseResponds(HANDLE h) {
    BYTE zeros[4] = {0};
    return exchange(h, MOUSE_TX, 0, 0x81, zeros, 2, NULL) ||
           exchange(h, MOUSE_TX, 0, 0x87, zeros, 4, NULL);
}

static int receiverResponds(HANDLE h) {
    BYTE zeros[4] = {0};
    return exchange(h, RECEIVER_TX, 0, 0x87, zeros, 4, NULL) ||
           exchange(h, RECEIVER_TX, 0, 0x81, zeros, 2, NULL);
}

int bindDevice(int index) {
    HANDLE h;
    int pid, result = 0;
    enterTransport();
    closeActive();
    if (index < 0 || index >= deviceCount) goto done;
    h = openFeature(devicePaths[index]);
    if (h == INVALID_HANDLE_VALUE) goto done;
    pid = compatible(h);
    if (pid && (mouseResponds(h) || (pid == 0xc1 && receiverResponds(h)))) {
        active = h;
        activePid = pid;
        activeUsbSpeed = queryUsbSpeedForPath(devicePaths[index]);
        result = 1;
    } else CloseHandle(h);
done:
    LeaveCriticalSection(&guard);
    return result;
}

int connectedUsbSpeed(void) {
    int spd;
    enterTransport();
    spd = activeUsbSpeed;
    LeaveCriticalSection(&guard);
    return spd;
}

int connectedPid(void) {
    int pid;
    enterTransport();
    pid = activePid;
    LeaveCriticalSection(&guard);
    return pid;
}

void disconnectDevice(void) {
    enterTransport();
    closeActive();
    LeaveCriticalSection(&guard);
}

int command(int cls, int cmd, unsigned char *args, int len, unsigned char out[80]) {
    int ok;
    enterTransport();
    ok = activePid != 0 && exchange(active, MOUSE_TX, cls, cmd, args, len, out);
    LeaveCriticalSection(&guard);
    return ok;
}

int receiverCommand(int cls, int cmd, unsigned char *args, int len, unsigned char out[80]) {
    int ok;
    enterTransport();
    ok = activePid == 0xc1 && exchange(active, RECEIVER_TX, cls, cmd, args, len, out);
    LeaveCriticalSection(&guard);
    return ok;
}

static int version(int isReceiver, BYTE *out) {
    BYTE zeros[4] = {0};
    int txid = isReceiver ? RECEIVER_TX : MOUSE_TX;
    int ok = 0;
    enterTransport();
    if (out) memset(out, 0, ARG_BYTES);
    if (!isReceiver || activePid == 0xc1) {
        if (exchange(active, txid, 0, 0x87, zeros, 4, out)) {
            if (out) out[79] = 1;
            ok = 1;
        } else if (exchange(active, txid, 0, 0x81, zeros, 2, out)) {
            if (out) { out[2] = 0; out[79] = 0; }
            ok = 1;
        }
    }
    LeaveCriticalSection(&guard);
    return ok;
}

int mouseVersion(unsigned char out[80]) { return version(0, out); }
int receiverVersion(unsigned char out[80]) { return version(1, out); }
