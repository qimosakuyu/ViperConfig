/* Compile this file alone. Its in-memory feature-report peer never opens
   a device, loads hid.dll, or calls SetupAPI. */
#include "transport.c"
#include <stdio.h>

static BYTE sent[REPORT_BYTES];
static int reply, packets, failGetOnPkt = 0;

static BOOLEAN WINAPI simulatedSet(HANDLE h, void *data, ULONG size) {
    if (h != (HANDLE)(ULONG_PTR)1 || size != sizeof sent) return FALSE;
    if (reply >= 6 && reply <= 7) {
        BYTE *report = (BYTE *)data;
        if (report[7] != 0 || report[8] != (packets < 3 ? 0x81 : 0x87) ||
            report[6] != (packets < 3 ? 2 : 4)) return FALSE;
    }
    memcpy(sent, data, size);
    ++packets;
    return TRUE;
}

static BOOLEAN WINAPI simulatedGet(HANDLE h, void *data, ULONG size) {
    BYTE *r = (BYTE *)data;
    if (h != (HANDLE)(ULONG_PTR)1 || size != sizeof sent) return FALSE;
    if (failGetOnPkt && packets == failGetOnPkt) return FALSE;
    memcpy(r, sent, size);
    if (reply == 8) {
        /* v1.15.09 persistent BUSY: status=3, out[0]=0xBB */
        r[1] = 3; r[9] = 0xbb;
    } else if (reply == 9) {
        /* v1.15.09 transient BUSY on first attempt, then ACK on second */
        if (packets == 1) { r[1] = 3; r[9] = 0xbb; }
        else { r[1] = 2; r[9] = 0xaa; r[12] = 0xfc; }
    } else if (reply == 10) {
        /* P1-03: Write gets BUSY on attempt 1, then TIMEOUT (4) on attempt 2 -> must NOT send attempt 3 */
        if (packets == 1) { r[1] = 3; r[9] = 0xbb; }
        else { r[1] = 4; }
    } else if (reply == 11) {
        /* P0-01: Version check replies distinct bytes per TXID */
        r[1] = 2;
        r[9] = 1; r[10] = (sent[2] == RECEIVER_TX) ? 14 : 15; r[11] = (sent[2] == RECEIVER_TX) ? 0 : 9;
    } else if (reply == 12) {
        /* P0-01: Cross-TXID reply must be rejected */
        r[1] = 2;
        r[2] = (sent[2] == MOUSE_TX) ? RECEIVER_TX : MOUSE_TX;
    } else if (reply == 13) {
        r[1] = 2; r[6] = 17; r[9] = 0xaa; r[10] = 'S'; r[11] = 'Y';
    } else if (reply == 14) {
        r[1] = 2; r[6] = 17; r[9] = 0x55; r[10] = 'S'; r[11] = 'Y';
    } else if (reply == 15) {
        r[1] = 2; r[6] = 4; r[9] = 0xaa;
    } else if (reply == 16) {
        static int zpoll = 0;
        if ((zpoll++ % 2) == 0) { r[1] = 0; }
        else { r[1] = 2; r[6] = 4; r[9] = 0xaa; r[12] = 0xfc; }
    } else if (reply == 17) {
        r[1] = 2; r[6] = ARG_BYTES + 1; r[9] = 0xaa;
    } else if (reply == 18) {
        /* Valid 2-byte 00:81 reply (when 00:87 fails) */
        if (sent[8] == 0x87) { r[1] = 5; }
        else { r[1] = 2; r[6] = 2; r[9] = 1; r[10] = 15; }
    } else if (reply == 19) {
        /* Truncated replies: 0B:94(2B), 02:8C(9B), 0B:93(1B) */
        r[1] = 2;
        r[6] = (sent[7] == 0x0b && sent[8] == 0x94) ? 2 : (sent[7] == 0x02 && sent[8] == 0x8c) ? 9 : 1;
    } else if (reply == 20) {
        /* Attempt 1 TIMEOUT(4), attempt 2 GetFeature I/O fail -> status must be -1 */
        r[1] = 4;
    } else {
        r[1] = reply == 4 ? 4 : reply == 5 ? 5 : 2;
        if (reply == 0) { r[9] = 0xaa; r[12] = 0xfc; }
        if (reply == 3) { r[9] = 0xaa; r[11] ^= 1; }
        if (reply == 6 || (reply == 7 && sent[8] == 0x81)) r[2] ^= 1;
    }
    r[89] = packetXor(r);
    return TRUE;
}

static DWORD mockFailErr = 0;
static int mockClosedHandles = 0;
static BOOL WINAPI mockCloseTransportHandle(HANDLE h) { (void)h; ++mockClosedHandles; return TRUE; }
static int mockDead2Seen;
static HANDLE mockOpenFeature(const wchar_t *path) {
    if (!path) return INVALID_HANDLE_VALUE;
    if (wcsstr(path, L"GOOD3")) return (HANDLE)(ULONG_PTR)0x303;
    if (wcsstr(path, L"DEAD2")) {
        /* Opens once for compatible(), then fails on rankNew probe (TOCTOU dead interface) */
        return (++mockDead2Seen == 1) ? (HANDLE)(ULONG_PTR)0x202 : INVALID_HANDLE_VALUE;
    }
    return INVALID_HANDLE_VALUE;
}
static BOOLEAN WINAPI mockHidAttr(HANDLE h, ViperAttributes *a) {
    (void)h; a->vendor = 0x1532; a->product = 0x00C1; return TRUE;
}
static BOOLEAN WINAPI mockHidPreparsed(HANDLE h, void **pp) { (void)h; *pp = (void *)1; return TRUE; }
static BOOLEAN WINAPI mockHidFree(void *pp) { (void)pp; return TRUE; }
static LONG WINAPI mockHidCaps(void *pp, ViperCaps *c) {
    (void)pp; memset(c, 0, sizeof *c); c->featureLen = 91; return 0x00110000L;
}
static BOOLEAN WINAPI failSetWithErr(HANDLE h, PVOID buf, ULONG len) {
    (void)h; (void)buf; (void)len;
    ++packets;
    SetLastError(mockFailErr);
    return FALSE;
}

int main(void) {
    int i;
    BYTE out[80];
    static const int responses[] = {0, 5, 2, 4, 3, 8, 9};
    static const int expected[]  = {1, 0, 0, -1, -1, -1, 1};
    static const int expPkts[]   = {1, 1, 1, 3, 1, 3, 2};
    active = (HANDLE)(ULONG_PTR)1;
    api.set = simulatedSet;
    api.get = simulatedGet;

    /* P0-01: MOUSE_TX and RECEIVER_TX must be distinct */
    {
        int mouseTx = MOUSE_TX, rxTx = RECEIVER_TX;
        if (mouseTx == rxTx || mouseTx != 0x1f || rxTx != 0xff) {
            puts("FAIL: TXID constants collided");
            return 10;
        }
    }
    /* P0-01: Wired 00C0 mouseVersion() must actually send and succeed; receiverVersion() must fail */
    activePid = 0xc0; packets = 0; reply = 11;
    if (!mouseVersion(out) || packets != 1 || sent[2] != MOUSE_TX || out[1] != 15 || out[2] != 9) {
        puts("FAIL: wired mouseVersion failed");
        return 11;
    }
    packets = 0;
    if (receiverVersion(out) || packets != 0) {
        puts("FAIL: wired receiverVersion should not send");
        return 12;
    }
    /* P0-01: Wireless 00C1 uses distinct TXIDs for mouse vs receiver, and rejects cross-TXID replies */
    activePid = 0xc1; packets = 0; reply = 11;
    if (!mouseVersion(out) || sent[2] != MOUSE_TX || out[1] != 15) return 13;
    packets = 0;
    if (!receiverVersion(out) || sent[2] != RECEIVER_TX || out[1] != 14) return 14;
    packets = 0; reply = 12;
    if (mouseVersion(out)) return 15;

    for (i = 0; i < 7; i++) {
        packets = 0; reply = responses[i];
        if (probeSensorHook() != expected[i] || packets != expPkts[i] ||
            sent[7] != 11 || sent[8] != 0x86 || sent[9] != 2) {
            printf("FAIL: probe response %d (pkts=%d)\n", reply, packets);
            return 1;
        }
    }
    /* R4 P1: BUSY retry is protocol-exempt only for the explicitly supported wireless PID. */
    {
        BYTE a[4] = {1, 13, 0x48, 0xfc};
        activePid = 0x00C0; packets = 0; reply = 9;
        if (command(11, 0x86, a, 4, out) || packets != 1) {
            printf("FAIL: wired 00C0 must not retry SPI BUSY (pkts=%d)\\n", packets);
            return 28;
        }
        activePid = 0x00C1; packets = 0; reply = 9;
    }
    /* Verify write retry on v1.15.09 transient BUSY */
    {
        BYTE a[4] = {1, 13, 0x48, 0xfc};
        packets = 0; reply = 9;
        if (!command(11, 0x86, a, 4, out) || packets != 2 || out[0] != 0xaa) {
            printf("FAIL: write transient BUSY retry (pkts=%d)\n", packets);
            return 5;
        }
        /* P1-03: Write gets BUSY then timeout -> MUST stop at 2 packets, never send 3rd write */
        packets = 0; reply = 10;
        if (command(11, 0x86, a, 4, out) || packets != 2) {
            printf("FAIL: write BUSY->timeout sent %d packets (expected 2)\n", packets);
            return 6;
        }
    }
    { BYTE a17[17]={0x1f},a4[4]={0x1f},a16[16]={0x1f}; packets=0; reply=13; if(!command(11,0x86,a17,17,out)||packets!=1||out[0]!=0xaa||out[1]!='S'||out[2]!='Y') return 7; packets=0; reply=13; if(command(11,0x86,a4,4,out)||packets!=0) return 8; packets=0; reply=13; if(command(11,0x86,a16,16,out)||packets!=0) return 9; packets=0; reply=14; if(command(11,0x86,a17,17,out)||packets!=1) return 16; packets=0; reply=15; if(command(11,0x86,a17,17,out)||packets!=1) return 17; }
    packets = 0; reply = 16;
    if (probeSensorHook() != 1 || packets != 1) return 18;
    packets = 0; reply = 17;
    if (probeSensorHook() != -1 || packets != 1) return 19;
    /* P1-1: r[6] > 80 必须被 exchangeStatus 拒绝，不复制越界数据 */
    {
        BYTE a4[4] = {2, 13, 0x48, 0};
        int st = 99;
        packets = 0; reply = 17;
        if (exchangeStatus(active, MOUSE_TX, 11, 0x86, a4, 4, out, &st) || st != -1 || packets != 1) return 25;
    }
    /* P1-2: active/activePid 失效句柄入口保护，不发送任何 HID 报文 */
    {
        BYTE a4[4] = {0};
        HANDLE savedActive = active;
        int savedPid = activePid;
        active = INVALID_HANDLE_VALUE;
        activePid = 0xc1;
        packets = 0;
        if (command(0, 0x81, a4, 2, out) || packets != 0) return 26;
        active = savedActive;
        activePid = 0;
        packets = 0;
        if (command(0, 0x81, a4, 2, out) || packets != 0) return 27;
        activePid = savedPid;
    }
    deviceCount = 2; discoveredPids[0] = 0xc1; discoveredPids[1] = 0xc0;
    if (discoveredPid(-1) || discoveredPid(2) || discoveredPid(0) != 0xc1 || discoveredPid(1) != 0xc0) return 2;
    puts("PASS 14 mock transport, TXID isolation & v1.15.09 BUSY checks; no device access.");

    packets = 0; reply = 6;
    if (mouseResponds(active) || packets != 6) return 3;
    packets = 0; reply = 7;
    if (!mouseResponds(active) || packets != 4) return 4;
    puts("PASS 2 mock handshake checks: dual timeout and 00:87 fallback.");
    /* L3-seal regressions: 00:81 2B accept, 0B:94/02:8C/0B:93 short-reply reject, retry I/O status reset */
    {
        BYTE a94[3] = {0}, a8c[80] = {0}, a93[69] = {0};
        int st = 99;
        activePid = 0xc1;
        packets = 0; reply = 18;
        if (!mouseVersion(out) || out[0] != 1 || out[1] != 15) return 20;
        packets = 0; reply = 19;
        if (exchangeStatus(active, MOUSE_TX, 11, 0x94, a94, 3, out, &st) || st != -1) return 21;
        packets = 0; reply = 19;
        if (exchangeStatus(active, MOUSE_TX, 2, 0x8c, a8c, 80, out, &st) || st != -1) return 22;
        packets = 0; reply = 19;
        if (exchangeStatus(active, MOUSE_TX, 11, 0x93, a93, 69, out, &st) || st != -1) return 23;
        packets = 0; reply = 20; failGetOnPkt = 2; st = 99;
        if (exchangeStatus(active, MOUSE_TX, 11, 0x94, a94, 3, out, &st) || st != -1) return 24;
        failGetOnPkt = 0;
    }
    puts("PASS 5 L3-seal regressions: 00:81 2B, 0B:94/02:8C/0B:93 reply guards & retry status reset.");
    /* R3_IO_ERR_CLASSIFY + R4_HANDLE_CLOSE + R4_PROBE_BEFORE_BIND */
    {
        BOOLEAN (WINAPI *savedSet)(HANDLE, PVOID, ULONG) = api.set;
        BOOL (WINAPI *savedClose)(HANDLE) = closeTransportHandle;
        HANDLE savedActive = active;
        int savedPid = activePid, st = 0;
        BYTE req[1] = {0};
        /* Probe before bindDevice sets active/activePid must succeed */
        active = INVALID_HANDLE_VALUE; activePid = 0; packets = 0; reply = 11;
        if (!mouseResponds((HANDLE)(ULONG_PTR)1)) return 24;
        api.set = failSetWithErr;
        closeTransportHandle = mockCloseTransportHandle;
        activePid = 0x00C1; active = (HANDLE)(ULONG_PTR)1;
        mockFailErr = ERROR_ACCESS_DENIED; mockClosedHandles = 0;
        packets = 0; st = 0;
        if (exchangeStatus(active, MOUSE_TX, 0, 0x81, req, 1, out, &st) || st != ST_ACCESS_DENIED || packets != 1 || active == INVALID_HANDLE_VALUE || mockClosedHandles != 0) return 25;
        mockFailErr = ERROR_DEVICE_NOT_CONNECTED; mockClosedHandles = 0;
        packets = 0; st = 0;
        if (exchangeStatus(active, MOUSE_TX, 0, 0x81, req, 1, out, &st) || st != ST_DISCONNECTED || packets != 1 || active != INVALID_HANDLE_VALUE || activePid != 0 || mockClosedHandles != 1) return 26;
        activePid = 0x00C1; active = (HANDLE)(ULONG_PTR)1;
        mockFailErr = ERROR_INVALID_HANDLE; mockClosedHandles = 0;
        packets = 0; st = 0;
        if (exchangeStatus(active, MOUSE_TX, 0, 0x81, req, 1, out, &st) || st != ST_DISCONNECTED || packets != 1 || active != INVALID_HANDLE_VALUE || activePid != 0 || mockClosedHandles != 0) return 27;
        api.set = savedSet; closeTransportHandle = savedClose; active = savedActive; activePid = savedPid;
    }
    puts("PASS R3_IO_ERR_CLASSIFY + R4_HANDLE_CLOSE + R4_PROBE_BEFORE_BIND.");
    /* R5_ADDINTERFACE_PROBE_NEW: two consecutive dead paths must NOT block a 3rd good path */
    {
        HANDLE (*savedOpen)(const wchar_t *) = openFeatureFn;
        BOOL (WINAPI *savedClose)(HANDLE) = closeTransportHandle;
        HidAttrFn savedAttr = api.attributes;
        HidPreparsedFn savedPp = api.preparsed;
        HidFreeFn savedFree = api.freePreparsed;
        HidCapsFn savedCaps = api.caps;
        deviceCount = 1;
        lstrcpynW(devicePaths[0], L"\\\\?\\HID#VID_1532&PID_00C1#INST99#DEAD1", 512);
        lstrcpynW(discoveredIdentities[0], L"INST99", 80);
        discoveredPids[0] = 0x00C1;
        discoveredProbed[0] = -1;
        openFeatureFn = mockOpenFeature;
        closeTransportHandle = mockCloseTransportHandle;
        api.attributes = mockHidAttr;
        api.preparsed = mockHidPreparsed;
        api.freePreparsed = mockHidFree;
        api.caps = mockHidCaps;
        mockDead2Seen = 0;
        addInterface(L"\\\\?\\HID#VID_1532&PID_00C1#INST99#DEAD2");
        if (discoveredProbed[0] != -1 || !wcsstr(devicePaths[0], L"DEAD1")) return 28;
        addInterface(L"\\\\?\\HID#VID_1532&PID_00C1#INST99#GOOD3");
        if (discoveredProbed[0] != 1 || !wcsstr(devicePaths[0], L"GOOD3")) return 29;
        openFeatureFn = savedOpen; closeTransportHandle = savedClose;
        api.attributes = savedAttr; api.preparsed = savedPp; api.freePreparsed = savedFree; api.caps = savedCaps;
    }
    puts("PASS R5_ADDINTERFACE_PROBE_NEW (dead1 -> dead2 -> good3).");
    return 0;
}
