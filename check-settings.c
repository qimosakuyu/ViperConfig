#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"

typedef unsigned char B;
static B reg[32][128], stages[38], activeStage = 1, mode = 1, sym = 1, lift = 0, land = 0, calibration = 0;
static B curveThresh[2][4];
static B customCurveBuf[1000], customCurveActive[1000];
static int customCurveSeq, customCurveCount = 250;
static int badReg = -1, badRead = 0, dropSpiWriteAck = 0, writes = 0, badCmd = -1, mismatchMode = 0, badId = 0, pid = 0xc1;
static B mapped[7]; static int mappedId = -1, mappedLayer = -1, shared = 88;
static int profiles[2][3], angleOn[2], pct = 13, seconds = 300, rates[2] = {8, 8}, failPersistRate = 0, failCurveStart = -1, mockCurveBadCount = 0;
static int failRestoreCurve = 0, mismatchRestoreCurve = 0, dropEnterCustomAck = 0, mockAuthBadChk = 0, mockLodBadHdr = 0, allowMockInvalidStage = 0;
static int dropStageAck = 0, dropActiveStageAck = 0;
static int rxLed = 1, rxConn = 1, rxSlots = 3, charging = 1, sent = 0;
static B rxSlotVer[8] = {1, 15, 9, 0, 1, 14, 0, 0};
#define CHECK(x) do { ++sent; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(2); } } while (0)

int connectedPid(void) { return pid; }

int receiverCommand(int cls, int cmd, B *a, int n, B out[80]) {
    memset(out, 0, 80);
    if (pid != 0xc1 || cmd == badCmd || n < 1 || n > 80) return 0;
    if (cls == 7 && cmd == 0x90 && n == 1) { out[0] = (B)rxLed; return 1; }
    if (cls == 7 && cmd == 0x10 && n == 1) { if (a[0] > 3) return 0; ++writes; rxLed = a[0]; return 1; }
    if (cls == 0 && cmd == 0xb8 && n == 1) { out[0] = (B)rxConn; return 1; }
    if (cls == 0 && cmd == 0xba && n == 1) { out[0] = (B)rxSlots; return 1; }
    if (cls == 0 && cmd == 0x93 && n == 8) { memcpy(out, rxSlotVer, 8); return 1; }
    return 0;
}

int command(int cls, int cmd, B *a, int n, B out[80]) {
    int i, k, p;
    memset(out, 0, 80);
    if (cmd == badCmd) return 0;
    if (n < 1 || n > 80) return 0;
    if (cls == 11 && cmd == 0x86 && n == 17 && a[0] == 0x1F) {
        static const B payload[14] = {'S','Y',1,0x33,'q','i','m','o','s','a','k','u','y','u'};
        B x = 0xA5U, s = 0;
        out[0] = 0xAA;
        for (k = 0; k < 14; k++) { out[1 + k] = payload[k]; x ^= payload[k]; s = (B)(s + payload[k]); }
        out[15] = mockAuthBadChk ? (B)(x ^ 1) : x; out[16] = s;
        return 1;
    }
    if (cls == 11 && cmd == 0x86 && n == 4) {
        if (a[1] >= 32 || a[2] >= 128) return 0;
        if (a[0] == 1) {
            ++writes;
            if (a[2] == badReg) {
                if (dropSpiWriteAck > 0) { --dropSpiWriteAck; reg[a[1]][a[2]] = a[3]; }
                return 0;
            }
            reg[a[1]][a[2]] = a[3];
        }
        if (a[0] == 2 && badRead) return 0;
        out[0] = 0xaa; out[1] = a[1]; out[2] = a[2]; out[3] = reg[a[1]][a[2]];
        return 1;
    }
    if (cls == 4 && n == 1) {
        if (cmd == 0x80) { out[0] = activeStage; return 1; }
        if (cmd == 0x00) { if (!allowMockInvalidStage && (a[0] < 1 || a[0] > stages[2])) return 0; ++writes; activeStage = a[0]; if (dropActiveStageAck) { dropActiveStageAck = 0; return 0; } return 1; }
    }
    if (cls == 4 && n == 80) {
        if (a[0] != 1) return 0;
        if (cmd == 6) { ++writes; memcpy(stages, a, 38); if (dropStageAck) { dropStageAck = 0; return 0; } }
        else if (cmd != 0x86) return 0;
        memcpy(out, stages, 38);
        return 1;
    }
    if (cls == 2 && n == 80) {
        if (cmd == 0x84) { out[0] = 8; for (i = 0; i < 8; i++) out[1 + i] = (B)(2 + i); return 1; }
        if (cmd == 12) { mappedId = a[1]; mappedLayer = !!a[2]; memcpy(mapped, a + 3, 7); return 1; }
        if (cmd == 0x8c) {
            out[1] = (B)(a[1] + badId); out[2] = (B)shared;
            for (i = 0; i < 7; i++) out[3 + i] = (B)(a[1] + i + 10 * !!a[2]);
            if (a[1] == mappedId && !!a[2] == mappedLayer) memcpy(out + 3, mapped, 7);
            return 1;
        }
    }
    if (cls == 11) {
        switch (cmd) {
        case 3: ++writes; calibration = a[2]; return n == 3;
        case 11: ++writes; mode = a[2]; sym = a[3]; return n == 4;
        case 5: ++writes; if (n != 4 || !calibration || mode != 4) return 0; lift = a[2]; land = a[3]; if (mismatchMode) mode = 1; return 1;
        case 0x8b: out[0] = 0; out[1] = (B)(mockLodBadHdr ? 0 : 4); out[2] = mode; out[3] = sym; return n == 4;
        case 0x85: out[0] = 0; out[1] = (B)(mockLodBadHdr ? 0 : 4); out[3] = lift; out[4] = land; return n == 11;
        }
        if ((cmd == 0x92 || cmd == 0x12) && n == 3) {
            int p2 = a[0], m = a[1];
            if (p2 > 1 || m > 3) return 0;
            if (cmd == 0x92) { out[0] = (B)p2; out[1] = (B)m; out[2] = curveThresh[p2][m]; return 1; }
            if (a[2] > 250) return 0;
            ++writes; curveThresh[p2][m] = a[2];
            return 1;
        }
        if (cmd == 0x93 && n >= 5) {
            int total = a[2], start = a[3], cnt = a[4];
            if (a[1] != 3 || total > 250 || total > customCurveCount || start + cnt > total || n < 5 + cnt * 4) return 0;
            out[0] = a[0]; out[1] = a[1]; out[2] = (B)(mockCurveBadCount ? 100 : a[2]); out[3] = a[3]; out[4] = a[4];
            memcpy(out + 5, customCurveBuf + start * 4, cnt * 4);
            return 1;
        }
        if (cmd == 0x13 && n >= 5) {
            int total = a[2], start = a[3], cnt = a[4];
            if (a[1] != 3 || total > 250 || start + cnt > total || n < 5 + cnt * 4) return 0;
            if (start == failCurveStart) { failCurveStart = -1; return 0; }
            if (start != customCurveSeq) return 0;
            ++writes;
            customCurveCount = total;
            memcpy(customCurveBuf + start * 4, a + 5, cnt * 4);
            customCurveSeq += cnt;
            if (customCurveSeq >= total) {
                memcpy(customCurveActive, customCurveBuf, 1000);
                customCurveSeq = 0;
            }
            return 1;
        }
        k = (cmd & 127) == 0x10 ? 0 : (cmd & 127) == 0x11 ? 1 : 2;
        p = a[0]; if (p > 1) return 0;
        if (cmd >= 128) { out[0] = (B)p; out[1] = (B)(k == 2 ? angleOn[p] : profiles[p][k]); out[2] = (B)profiles[p][k]; return 1; }
        if (k == 1 && p == 0 && a[1] == 3 && dropEnterCustomAck) {
            ++writes; profiles[0][1] = 3; customCurveSeq = 0; dropEnterCustomAck = 0; return 0;
        }
        if (k == 1 && p == 0 && a[1] != 3) {
            if (failRestoreCurve) return 0;
            if (mismatchRestoreCurve) { ++writes; customCurveSeq = 0; return 1; }
        }
        ++writes; profiles[0][k] = profiles[p][k] = (k == 2 ? a[2] : a[1]); angleOn[0] = angleOn[p] = a[1];
        if (k == 1) customCurveSeq = 0;
        return 1;
    }
    if (cls == 7) {
        if (cmd == 0x84 && n == 2) { out[1] = (B)charging; return 1; }
        if (cmd == 1) { ++writes; pct = a[0]; }
        if (cmd == 3) { ++writes; seconds = a[0] * 256 + a[1]; }
        if ((cmd & 127) == 1) { out[0] = (B)pct; return n == 1; }
        out[0] = (B)(seconds >> 8); out[1] = (B)seconds; return n == 2;
    }
    if (cls == 0) {
        if (pid == 0xc1) {
            int sel = a[0] ? 1 : 0;
            if (cmd == 0x40) {
                ++writes;
                if (sel == 1 && failPersistRate) return 0;
                rates[sel] = a[1];
            }
            out[0] = (B)sel;
            out[1] = (B)rates[sel];
            return 1;
        }
        if (cmd == 5) { ++writes; rates[0] = a[0]; }
        out[0] = (B)rates[0];
        return 1;
    }
    return 0;
}

int main(void) {
    int v, w, i; B prev[38], d[38], ids[8], rows[8][7];

    /* 14 runtime mode table FPS tuples + 14 01 01 + unlisted (-1) */
    reg[7][0x42] = 0x14; reg[6][0x53] = 2; reg[6][0x62] = 2;
    CHECK(readSetting(2, &v) && v == 4);
    reg[7][0x42] = 0x25; reg[6][0x53] = 1; reg[6][0x62] = 1;
    CHECK(readSetting(2, &v) && v == 5);
    reg[7][0x42] = 0x28; reg[6][0x53] = 1; reg[6][0x62] = 1;
    CHECK(readSetting(2, &v) && v == 6);
    reg[7][0x42] = 0x28; reg[6][0x53] = 2; reg[6][0x62] = 1;
    CHECK(readSetting(2, &v) && v == 7);
    reg[7][0x42] = 0x19; reg[6][0x53] = 9; reg[6][0x62] = 9;
    CHECK(readSetting(2, &v) && v == -1);

    reg[7][0x42] = 0x14; reg[6][0x53] = 1; reg[6][0x62] = 1; w = writes;
    CHECK(readSetting(2, &v) && v == 3 && writes == w);
    CHECK(writeSetting(2, 0) && reg[7][0x42] == 0x11 && reg[6][0x53] == 1 && reg[6][0x62] == 1);
    CHECK(writes == w + 1 && readSetting(2, &v) && v == 0);
    CHECK(writeSetting(2, 3) && readSetting(2, &v) && v == 3);
    CHECK(writeSetting(2, 0));
    w = writes; CHECK(writeSetting(2, 0) && writes == w);
    /* P1-3: Partial multi-field failure rolls back already-written field (07:42 -> 0x11) */
    badReg = 0x53; CHECK(!writeSetting(2, 2) && reg[7][0x42] == 0x11 && reg[6][0x62] == 1); badReg = -1;
    CHECK(readSetting(2, &v) && v == 0);
    CHECK(writeSetting(2, 2)); CHECK(readSetting(2, &v) && v == 2);
    badRead = 1; v = 91; CHECK(!readSetting(2, &v) && v == 91); badRead = 0;

    reg[13][0x48] = 0xcc; w = writes; CHECK(readSetting(3, &v) && v == -1);
    CHECK(!writeSetting(3, 1) && reg[13][0x48] == 0xcc && writes == w);
    reg[13][0x48] = 0xfc; CHECK(writeSetting(3, 1) && reg[13][0x48] == 0xfd);
    /* CPI downshift (key 4: 05:44 bit 6 only; 06:6B untouched) & Rest deadzone (key 15: 06:6B mask 0x3F) */
    reg[5][0x44] = 0x85; reg[6][0x6b] = 0xa0;
    CHECK(readSetting(4, &v) && v == 0 && readSetting(15, &v) && v == 1);
    CHECK(writeSetting(4, 1) && reg[5][0x44] == 0xc5 && reg[6][0x6b] == 0xa0);
    CHECK(writeSetting(4, 0) && reg[5][0x44] == 0x85 && reg[6][0x6b] == 0xa0);
    CHECK(!writeSetting(4, 2));
    CHECK(writeSetting(15, 0) && reg[6][0x6b] == 0x80 && readSetting(15, &v) && v == 0);
    CHECK(writeSetting(15, 2) && reg[6][0x6b] == 0xbf && readSetting(15, &v) && v == 2);
    CHECK(writeSetting(15, 1) && reg[6][0x6b] == 0xa0 && readSetting(15, &v) && v == 1);
    reg[6][0x6b] = 0x95; CHECK(readSetting(15, &v) && v == -1);
    reg[6][0x6b] = 0xa0;
    CHECK(!writeSetting(15, 3));

    /* Paired Landing Smoothing (key 5: 0C:4D + 18:54) & High-DPI Smoothing (key 16: 0D:4F mask 0x83) */
    reg[12][0x4d] = 0x02; reg[24][0x54] = 0x90;
    CHECK(readSetting(5, &v) && v == -1);
    CHECK(writeSetting(5, 0) && reg[12][0x4d] == 0x02 && reg[24][0x54] == 0x02 && readSetting(5, &v) && v == 0);
    /* P1-3: Second register (18:54) failure rolls back first register (0C:4D) cleanly */
    badReg = 0x54; CHECK(!writeSetting(5, 1) && !lastPresetRollbackFailed() && reg[12][0x4d] == 0x02 && reg[24][0x54] == 0x02); badReg = -1;
    CHECK(readSetting(5, &v) && v == 0);
    /* P1-3: Forward write takes effect on 18:54 (drops ACK once); rollback write also drops ACK once -> readback still verifies restored */
    badReg = 0x54; dropSpiWriteAck = 2;
    CHECK(!writeSetting(5, 1) && !lastPresetRollbackFailed() && reg[12][0x4d] == 0x02 && reg[24][0x54] == 0x02);
    badReg = -1; dropSpiWriteAck = 0;
    CHECK(readSetting(5, &v) && v == 0);
    /* P1-3: Forward write takes effect on 18:54 (drops ACK once), rollback write truly fails -> lastPresetRollbackFailed() reports 1, clear resets it */
    badReg = 0x54; dropSpiWriteAck = 1;
    CHECK(!writeSetting(5, 1) && lastPresetRollbackFailed() && reg[12][0x4d] == 0x02 && reg[24][0x54] == 0x04);
    clearPresetRollbackFailed();
    CHECK(!lastPresetRollbackFailed());
    badReg = -1; dropSpiWriteAck = 0;
    reg[24][0x54] = 0x02;
    CHECK(writeSetting(5, 1) && reg[12][0x4d] == 0x04 && reg[24][0x54] == 0x04 && readSetting(5, &v) && v == 1);
    CHECK(writeSetting(5, 2) && reg[12][0x4d] == 0x90 && reg[24][0x54] == 0x90 && readSetting(5, &v) && v == 2);
    CHECK(writeSetting(5, 3) && reg[12][0x4d] == 0x10 && reg[24][0x54] == 0x10 && readSetting(5, &v) && v == 3);
    CHECK(!writeSetting(5, 4));

    reg[13][0x4f] = 0x18;
    CHECK(readSetting(16, &v) && v == 0);
    CHECK(writeSetting(16, 1) && reg[13][0x4f] == 0x98 && readSetting(16, &v) && v == 1);
    CHECK(writeSetting(16, 2) && reg[13][0x4f] == 0x99 && readSetting(16, &v) && v == 2);
    CHECK(writeSetting(16, 3) && reg[13][0x4f] == 0x9a && readSetting(16, &v) && v == 3);
    CHECK(writeSetting(16, 0) && reg[13][0x4f] == 0x18 && readSetting(16, &v) && v == 0);
    reg[13][0x4f] = 0x1b; CHECK(readSetting(16, &v) && v == -1);
    reg[13][0x4f] = 0x9b; CHECK(readSetting(16, &v) && v == -1);
    reg[13][0x4f] = 0x18;
    CHECK(!writeSetting(16, 4));

    CHECK(readSetting(1, &v) && v == 1);
    CHECK(!readSetting(10, &v)); CHECK(writeSetting(10, (26 << 8) | 25)); CHECK(readSetting(1, &v) && v == 3);
    CHECK(readSetting(10, &v) && v == ((26 << 8) | 25)); w = writes; CHECK(writeSetting(10, v) && writes == w);
    CHECK(!writeSetting(1, 3) && writes == w); CHECK(!writeSetting(10, (2 << 8) | 2) && writes == w);
    CHECK(writeSetting(1, 0)); CHECK(readSetting(10, &v) && v == ((26 << 8) | 25));
    mismatchMode = 1; CHECK(!writeSetting(10, (2 << 8) | 1)); mismatchMode = 0;
    CHECK(readSetting(1, &v) && v == 0);
    CHECK(writeSetting(10, (2 << 8) | 1)); CHECK(writeSetting(1, 2)); badCmd = 3; CHECK(!writeSetting(10, (2 << 8) | 1)); badCmd = -1;

    CHECK(writeSetting(6, 1) && readSetting(6, &v) && v == 1);
    profiles[0][2] = 0x80; angleOn[0] = 0;
    CHECK(readSetting(7, &v) && v == 0);
    angleOn[0] = 1; CHECK(!readSetting(7, &v)); angleOn[0] = 0;
    CHECK(writeSetting(7, -44) && readSetting(7, &v) && v == -44); CHECK(!writeSetting(7, 45));
    CHECK(writeSetting(11, 3) && readSetting(11, &v) && v == 3); CHECK(!writeSetting(11, 4));
    CHECK(writeSetting(8, 1800) && seconds == 1800); CHECK(writeSetting(8, 901) && seconds == 901);
    CHECK(writeSetting(8, 0) && seconds == 0); CHECK(writeSetting(8, 65535) && seconds == 65535);
    w = writes; CHECK(!writeSetting(8, -1) && !writeSetting(8, 65536) && writes == w);
    CHECK(writeSetting(9, 50) && pct == 128); CHECK(!writeSetting(9, 1));

    /* P1-04: Wireless dual-selector polling rate persistence & stored readback */
    failPersistRate = 1;
    CHECK(!writeSetting(0, 4000) && rates[0] == 8 && rates[1] == 8);
    CHECK(readSetting(0, &v) && v == 1000 && readWirelessRateStored(&v) && v == 1000);
    failPersistRate = 0;
    CHECK(writeSetting(0, 4000) && rates[0] == 2 && rates[1] == 2 && readWirelessRateStored(&v) && v == 4000);
    w = writes; CHECK(writeSetting(0, 4000) && writes == w);

    /* Receiver LED (key 14), charging (07:84), receiver conn (00:B8) */
    CHECK(readSetting(14, &v) && v == 1);
    CHECK(writeSetting(14, 3) && rxLed == 3 && readSetting(14, &v) && v == 3);
    CHECK(!writeSetting(14, 4));
    CHECK(readCharging(&v) && v == 1);
    CHECK(!readCharging(NULL));
    badCmd = 0x84; CHECK(!readCharging(&v)); badCmd = -1;
    CHECK(readReceiverConn(&v) && v == 1);
    CHECK(readReceiverSlots(&v) && v == 3);
    {
        B sv[8] = {0};
        CHECK(readReceiverSlotVersions(sv) && sv[0] == 1 && sv[1] == 15 && sv[4] == 1 && sv[5] == 14);
    }

    pid = 0xc0;
    CHECK(!readSetting(14, &v) && !readWirelessRateStored(&v) && !readReceiverSlots(&v));
    {
        B sv[8] = {0};
        CHECK(!readReceiverSlotVersions(sv));
    }
    CHECK(!writeSetting(0, 8000)); CHECK(writeSetting(0, 125) && rates[0] == 8);

    /* Stages & standalone active stage (04:80 / 04:00) */
    stages[0] = stages[1] = 1; stages[2] = 5;
    for (i = 0; i < 5; i++) {
        int o = 3 + 7 * i;
        stages[o] = (B)(i + 1); stages[o + 1] = stages[o + 3] = 6; stages[o + 2] = stages[o + 4] = 64;
        stages[o + 5] = 123; stages[o + 6] = 213;
    }
    activeStage = 2; stages[1] = 5;
    CHECK(readActiveStage(&v) && v == 2 && readStages(prev) && prev[1] == 5);
    CHECK(writeActiveStage(3) && activeStage == 3 && stages[1] == 5 && readActiveStage(&v) && v == 3);
    dropActiveStageAck = 1; CHECK(writeActiveStage(4) && activeStage == 4); CHECK(writeActiveStage(3));
    CHECK(!writeActiveStage(6));
    /* P1-09: writeActiveStage must refuse blind write if baseline read fails */
    badCmd = 0x80; w = writes; CHECK(!writeActiveStage(2) && writes == w); badCmd = -1;
    activeStage = 1; stages[1] = 1;
    /* P2-4: stagesValid rejects DPI < 100 */
    {
        B badTbl[38];
        memcpy(badTbl, stages, 38);
        badTbl[4] = 0; badTbl[5] = 50;
        CHECK(!writeStages(stages, badTbl));
    }

    CHECK(readStages(prev)); memcpy(d, prev, 38); d[1] = 3; dropStageAck = 1; CHECK(writeStages(prev, d) && stages[1] == 3);
    CHECK(readStages(prev)); memcpy(d, prev, 38); d[1] = 2; CHECK(writeStages(prev, d) && stages[1] == 2); CHECK(!writeStages(prev, d));
    CHECK(readStages(prev)); memcpy(d, prev, 38); ++d[8]; CHECK(!writeStages(prev, d)); d[8]--; d[1] = 6; CHECK(!writeStages(prev, d));
    memcpy(d, prev, 38); d[1] = d[2] = 1;
    CHECK(writeStages(prev, d) && stages[2] == 1);
    CHECK(readStages(prev) && prev[2] == 1); memcpy(d, prev, 38); d[1] = d[2] = 5;
    for (i = 1; i < 5; ++i) {
        int j, o = 3 + 7 * i, fv = factoryStageCpi(i);
        d[o] = (B)(i + 1);
        for (j = 0; j < 3; ++j) { d[o + 1 + j * 2] = (B)(fv >> 8); d[o + 2 + j * 2] = (B)fv; }
    }
    d[9 + 7 * 4] ^= 1; w = writes; CHECK(!writeStages(prev, d) && writes == w); d[9 + 7 * 4] ^= 1;
    d[4 + 7 * 4] = 0x17; d[5 + 7 * 4] = 0x70;
    CHECK(writeStages(prev, d) && stages[1] == 5 && stages[2] == 5);
    CHECK(stages[8] == 123 && stages[9] == 213 && stages[8 + 28] == 25 && stages[9 + 28] == 0);

    CHECK(readMapping(0, ids, rows) && ids[0] == 2 && rows[7][6] == 15);
    CHECK(readMapping(1, ids, rows) && rows[7][6] == 25);
    rows[0][0] = 77; badId = 1; CHECK(!readMapping(1, ids, rows) && rows[0][0] == 77);
    badId = 0; CHECK(readMapping(1, ids, rows)); CHECK(copyAssignment(1, ids[1], ids[0], rows[1], rows[0]));
    CHECK(!copyAssignment(1, ids[1], ids[0], rows[1], rows[0])); CHECK(readMapping(1, ids, rows) && !memcmp(rows[1], rows[0], 7));
    CHECK(readMapping(0, ids, rows) && memcmp(rows[1], rows[0], 7)); CHECK(!copyAssignment(0, ids[1], ids[0], rows[1], rows[0]));

    reg[0][0x40] = 3; CHECK(writeSetting(13, 1) && reg[0][0x40] == 0x83); CHECK(writeSetting(13, 0) && reg[0][0x40] == 3);
    CHECK(writeSetting(12, 1) && reg[0][0x56] == 13); reg[0][0x56] = 3; CHECK(!writeSetting(12, 0));

    /* 0B:92/12 Curve threshold & 0B:93/13 Custom 250-point float curve tests */
    {
        float curveIn[CURVE_POINTS], curveOut[CURVE_POINTS];
        int ci;
        for (ci = 0; ci < CURVE_POINTS; ci++) {
            float one = 1.0f;
            memcpy(customCurveBuf + ci * 4, &one, 4);
            curveIn[ci] = 1.00f + (float)ci * 0.004f;
        }
        CHECK(readCurveThreshold(2, &v) && v == 0);
        CHECK(writeCurveThreshold(2, 18) && curveThresh[0][2] == 18 && curveThresh[1][2] == 18);
        CHECK(readCurveThreshold(2, &v) && v == 18);
        CHECK(!writeCurveThreshold(2, 251) && !writeCurveThreshold(4, 10));
        CHECK(readCustomCurve(curveOut) && curveOut[0] == 1.0f && curveOut[249] == 1.0f);
        customCurveSeq = 7; /* simulate leftover counter; writeCustomCurve must reset via 0B:11 */
        CHECK(writeCustomCurve(curveIn));
        CHECK(readCustomCurve(curveOut) && memcmp(curveOut, curveIn, sizeof curveIn) == 0);
        CHECK(memcmp(customCurveActive, curveIn, sizeof curveIn) == 0);

        /* P1-02: prevMode read failure, non-custom mode restoration, mid-write failure, and restore failure/mismatch */
        badCmd = 0x91; w = writes; CHECK(!writeCustomCurve(curveIn) && writes == w); badCmd = -1;
        profiles[0][1] = 1; profiles[1][1] = 1; customCurveSeq = 7;
        CHECK(writeCustomCurve(curveIn));
        CHECK(readSetting(11, &v) && v == 1);
        profiles[0][1] = 1; profiles[1][1] = 1; dropEnterCustomAck = 1;
        CHECK(!writeCustomCurve(curveIn));
        CHECK(readSetting(11, &v) && v == 1);
        profiles[0][1] = 1; badCmd = 0x13;
        CHECK(!writeCustomCurve(curveIn));
        badCmd = -1; CHECK(readSetting(11, &v) && v == 1);
        profiles[0][1] = 2; failRestoreCurve = 1;
        CHECK(!writeCustomCurve(curveIn));
        failRestoreCurve = 0;
        profiles[0][1] = 2; mismatchRestoreCurve = 1;
        CHECK(!writeCustomCurve(curveIn));
        mismatchRestoreCurve = 0;
        profiles[0][1] = 3;
        mockCurveBadCount = 1;
        CHECK(!readCustomCurve(curveOut));
        mockCurveBadCount = 0;
        {
            float saved[CURVE_POINTS], attempt[CURVE_POINTS];
            CHECK(readCustomCurve(saved));
            for (ci = 0; ci < CURVE_POINTS; ci++) attempt[ci] = 2.0f;
            failCurveStart = 16;
            CHECK(!writeCustomCurve(attempt));
            failCurveStart = -1;
            CHECK(readCustomCurve(curveOut) && memcmp(curveOut, saved, sizeof saved) == 0);
        }

        /* P2-01: protocol range [0.10, 5.00] allowed cleanly; out-of-range and NaN rejected */
        curveIn[0] = 0.15f; curveIn[1] = 4.50f;
        CHECK(writeCustomCurve(curveIn) && readCustomCurve(curveOut) &&
              curveOut[0] == 0.15f && curveOut[1] == 4.50f);
        curveIn[10] = 5.5f;
        CHECK(!writeCustomCurve(curveIn));
        curveIn[10] = 1.0f; curveIn[0] = 0.05f;
        CHECK(!writeCustomCurve(curveIn));
        {
            unsigned nanBits = 0x7fc00000u;
            float nanVal;
            memcpy(&nanVal, &nanBits, 4);
            curveIn[0] = nanVal;
            CHECK(!writeCustomCurve(curveIn));
        }
    }

    {
        AuthFingerprintInfo af;
        mockAuthBadChk = 0;
        CHECK(readAuthFingerprint(&af) && af.verified == 1 && af.protoVer == 1 && af.modelId == 0x33 && strcmp(af.author, "qimosakuyu") == 0);
        mockAuthBadChk = 1; CHECK(!readAuthFingerprint(&af) && af.verified == 0); mockAuthBadChk = 0;
        mockLodBadHdr = 1; CHECK(!readSetting(1, &v) && !readSetting(10, &v)); mockLodBadHdr = 0;
    }
    /* R3_WIRED_POLLING_ROLLBACK: wired polling() writes & restores cleanly */
    {
        int savedPid = pid;
        pid = 0x00C0;
        rates[0] = 1; /* 1000 Hz */
        CHECK(readSetting(0, &v) && v == 1000);
        CHECK(writeSetting(0, 500) && rates[0] == 2);
        CHECK(writeSetting(0, 1000) && rates[0] == 1);
        pid = savedPid;
    }
    printf("PASS %d offline checks; transport is a mock, no HID.\n", sent);
    return 0;
}
