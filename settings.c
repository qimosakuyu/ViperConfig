/* Verified read-before-write / read-after-write settings layer. */
#include <string.h>
#include "settings.h"

typedef unsigned char Byte;
int connectedPid(void);
int command(int cls, int cmd, Byte *args, int len, Byte out[80]);
int receiverCommand(int cls, int cmd, Byte *args, int len, Byte out[80]);

static int be16(const Byte *p) { return (p[0] << 8) | p[1]; }

static int stagesValid(const Byte t[38])
{
    int i, n = t[2];
    if (t[0] != 1 || n < 1 || n > 5 || t[1] < 1 || t[1] > n) return 0;
    for (i = 0; i < n; ++i) {
        int o = 3 + 7 * i, x = be16(t + o + 1), y = be16(t + o + 3);
        if (t[o] != i + 1 || x < 100 || x > 35000 || y < 100 || y > 35000) return 0;
    }
    return 1;
}

int readStages(Byte table[38])
{
    Byte req[80] = {1}, out[80];
    if (!table || !command(4, 0x86, req, 80, out) || !stagesValid(out)) return 0;
    memset(table, 0, 38);
    memcpy(table, out, 3 + 7 * out[2]);
    return 1;
}

/* Dev2 0x27929, then four identical profile templates at stride 0xF3.
   Each slot's three factory words match. Only use the third factory word
   when the device has no existing record for this slot. */
int factoryStageCpi(int index)
{
    static const int words[] = {400, 800, 1600, 3200, 6400};
    return (index >= 0 && index < 5) ? words[index] : 0;
}

int writeStages(Byte previous[38], Byte desired[38])
{
    Byte fresh[38], req[80] = {0}, out[80];
    int i, size;
    if (!previous || !desired || !stagesValid(desired) || !readStages(fresh)) return 0;
    if (memcmp(previous, fresh, 38)) return 0;
    for (i = 0; i < desired[2]; ++i) {
        int expected = i < fresh[2] ? be16(fresh + 8 + 7 * i) : factoryStageCpi(i);
        if (be16(desired + 8 + 7 * i) != expected) return 0;
    }
    size = 3 + 7 * desired[2];
    if (!memcmp(fresh, desired, size)) return 1;
    memcpy(req, desired, size);
    if (!command(4, 6, req, 80, out)) return 0;
    for (i = 0; i < 3; ++i) {
        if (readStages(fresh) && !memcmp(fresh, desired, size)) return 1;
    }
    return 0;
}

int readActiveStage(int *stage)
{
    Byte a[1] = {0}, out[80];
    if (!stage || !command(4, 0x80, a, 1, out) || out[0] < 1 || out[0] > 5) return 0;
    *stage = out[0];
    return 1;
}

int writeActiveStage(int stage)
{
    Byte a[1], table[38], out[80];
    int cur;
    if (stage < 1 || stage > 5) return 0;
    if (!readStages(table) || stage > table[2]) return 0;
    if (!readActiveStage(&cur)) return 0;
    if (cur == stage) return 1;
    a[0] = (Byte)stage;
    if (!command(4, 0x00, a, 1, out)) return 0;
    return readActiveStage(&cur) && cur == stage;
}

int readCharging(int *charging)
{
    Byte a[2] = {0}, out[80];
    if (!charging || !command(7, 0x84, a, 2, out)) return 0;
    if (out[1] > 1) return 0;
    *charging = out[1];
    return 1;
}

int readReceiverConn(int *bitmap)
{
    Byte a[1] = {0}, out[80];
    if (!bitmap || !receiverCommand(0, 0xb8, a, 1, out)) return 0;
    *bitmap = out[0];
    return 1;
}

int readMapping(int layer, Byte ids[8], Byte records[8][7])
{
    Byte args[80] = {0}, out[80], list[8], rows[8][7];
    int i, j;
    if (!ids || !records || (layer != 0 && layer != 1)) return 0;
    if (!command(2, 0x84, args, 80, out) || out[0] != 8) return 0;
    memcpy(list, out + 1, 8);
    for (i = 0; i < 8; ++i) {
        for (j = 0; j < i; ++j) if (list[i] == list[j]) return 0;
        args[1] = list[i]; args[2] = (Byte)layer;
        if (!command(2, 0x8c, args, 80, out) || out[0] != 0 || out[1] != list[i]) return 0;
        memcpy(rows[i], out + 3, 7);
    }
    memcpy(ids, list, 8);
    memcpy(records, rows, sizeof(rows));
    return 1;
}

/* Copy an existing action within the current volatile mapping. Preserve the
   shared selector byte and verify the other layer after writing. */
int copyAssignment(int layer, int target, int source, const Byte *expected, const Byte *donor)
{
    Byte a[80] = {0}, dest[80], other[80], src[80], check[80];
    if ((layer != 0 && layer != 1) || target == source || !expected || !donor) return 0;
    a[1] = (Byte)source; a[2] = (Byte)layer;
    if (!command(2, 0x8c, a, 80, src) || src[0] != 0 || src[1] != source || memcmp(src + 3, donor, 7)) return 0;
    a[1] = (Byte)target; a[2] = (Byte)(1 - layer);
    if (!command(2, 0x8c, a, 80, other) || other[0] != 0 || other[1] != target) return 0;
    a[2] = (Byte)layer;
    if (!command(2, 0x8c, a, 80, dest) || dest[0] != 0 || dest[1] != target || memcmp(dest + 3, expected, 7)) return 0;
    if ((dest[2] != 0) != layer) return 0;
    if (!memcmp(expected, donor, 7)) return 1;
    a[2] = dest[2]; memcpy(a + 3, src + 3, 7);
    if (!command(2, 0x0c, a, 80, check) || !command(2, 0x8c, a, 80, check) || memcmp(check, dest, 3) || memcmp(check + 3, donor, 7)) return 0;
    a[2] = (Byte)(1 - layer);
    return command(2, 0x8c, a, 80, check) && !memcmp(other, check, 10);
}

static int spi(int op, int bank, int reg, int val, int *outVal)
{
    Byte a[4] = {(Byte)op, (Byte)bank, (Byte)reg, (Byte)val}, out[80];
    if (!command(11, 0x86, a, 4, out)) return 0;
    if (out[0] != 0xaa || out[1] != bank || out[2] != reg) return 0;
    if (outVal) *outVal = out[3];
    return 1;
}

typedef struct { Byte bank, reg, mask; } Field;
static const Field fpsFields[] = {{7, 0x42, 255}, {6, 0x53, 255}, {6, 0x62, 255}};
static const Field syncField[] = {{13, 0x48, 1}};
static const Field downField[] = {{5, 0x44, 0x40}};
static const Field landingFields[] = {{12, 0x4d, 255}, {24, 0x54, 255}};
static const Field deadzoneField[] = {{6, 0x6b, 0x3f}};
static const Field highDpiField[] = {{13, 0x4f, 0x83}};

/* First 4 indices preserve existing profile indices.
   Indices 4..7 match all 14 Dev2 runtime mode tables directly. */
static const Byte fpsValues[FPS_PRESET_COUNT][3] = {
    {0x11, 1, 1}, {0x1a, 1, 1}, {0x28, 3, 2}, {0x14, 1, 1},
    {0x14, 2, 2}, {0x25, 1, 1}, {0x28, 1, 1}, {0x28, 2, 1}
};
static const Byte syncValues[][3] = {{0, 0, 0}, {1, 0, 0}};
static const Byte downValues[][3] = {{0, 0, 0}, {0x40, 0, 0}};
static const Byte landingValues[][3] = {{0x02, 0x02, 0}, {0x04, 0x04, 0}, {0x90, 0x90, 0}, {0x10, 0x10, 0}};
static const Byte deadzoneValues[][3] = {{0x00, 0, 0}, {0x20, 0, 0}, {0x3f, 0, 0}};
static const Byte highDpiValues[][3] = {{0x00, 0, 0}, {0x80, 0, 0}, {0x81, 0, 0}, {0x82, 0, 0}};

typedef struct { const Field *fields; const Byte (*values)[3]; int n, m; } Preset;
static const Preset presets[] = {
    {fpsFields, fpsValues, 3, FPS_PRESET_COUNT}, {syncField, syncValues, 1, 2},
    {downField, downValues, 1, 2}, {landingFields, landingValues, 2, 4},
    {deadzoneField, deadzoneValues, 1, 3}, {highDpiField, highDpiValues, 1, 4}
};

static const Preset *presetForKey(int key)
{
    if (key >= 2 && key <= 5) return &presets[key - 2];
    if (key == 15) return &presets[4];
    if (key == 16) return &presets[5];
    return NULL;
}

static int readFields(const Preset *p, int raw[3])
{
    int i;
    for (i = 0; i < p->n; ++i)
        if (!spi(2, p->fields[i].bank, p->fields[i].reg, 0, &raw[i])) return 0;
    return 1;
}

static int presetIndex(const Preset *p, const int *raw)
{
    int i, k;
    if (p->fields == syncField && (raw[0] & 0xfe) != 0xfc) return -1;
    for (k = 0; k < p->m; ++k) {
        for (i = 0; i < p->n; ++i)
            if ((raw[i] & p->fields[i].mask) != p->values[k][i]) break;
        if (i == p->n) return k;
    }
    return -1;
}

static int presetRollbackFailed = 0;

int lastPresetRollbackFailed(void)
{
    return presetRollbackFailed;
}

void clearPresetRollbackFailed(void)
{
    presetRollbackFailed = 0;
}

static int rollbackPresetFields(const Preset *p, int count, const int orig[3], const int written[3], const int wrote[3])
{
    int j, cur, allRestored = 1;
    for (j = count - 1; j >= 0; --j) {
        const Field *f = &p->fields[j];
        if (!wrote[j]) continue;
        /* Only revert if the register still holds the exact value we attempted to write. */
        if (!spi(2, f->bank, f->reg, 0, &cur)) { allRestored = 0; continue; }
        if (cur == orig[j]) continue;
        if (cur != written[j]) { allRestored = 0; continue; }
        /* Always read back after rollback write, even if the rollback ACK was lost. */
        spi(1, f->bank, f->reg, orig[j], &cur);
        if (!spi(2, f->bank, f->reg, 0, &cur) || cur != orig[j]) {
            allRestored = 0;
        }
    }
    return allRestored;
}

static int applyPreset(const Preset *p, int v)
{
    int raw[3], orig[3] = {0}, written[3] = {0}, wrote[3] = {0};
    int i, observed, desired;
    presetRollbackFailed = 0;
    if (v < 0 || v >= p->m || !readFields(p, raw)) return 0;
    for (i = 0; i < p->n; ++i) {
        const Field *f = &p->fields[i];
        if (!spi(2, f->bank, f->reg, 0, &observed)) {
            if (!rollbackPresetFields(p, i, orig, written, wrote)) presetRollbackFailed = 1;
            readFields(p, raw);
            return 0;
        }
        orig[i] = observed;
        /* The separate 0xCC special-state path has no confirmed on encoding. */
        if (f == syncField && (observed & 0xfe) != 0xfc) return 0;
        desired = (observed & ~f->mask) | p->values[v][i];
        if (desired == observed) continue;
        written[i] = desired;
        wrote[i] = 1;
        if (!spi(1, f->bank, f->reg, desired, &observed) ||
            !spi(2, f->bank, f->reg, 0, &observed) || observed != desired) {
            if (!rollbackPresetFields(p, i + 1, orig, written, wrote)) presetRollbackFailed = 1;
            readFields(p, raw);
            return 0;
        }
    }
    if (!readFields(p, raw) || presetIndex(p, raw) != v) {
        if (!rollbackPresetFields(p, p->n, orig, written, wrote)) presetRollbackFailed = 1;
        readFields(p, raw);
        return 0;
    }
    return 1;
}

static const int wirelessRates[7] = {8000, 4000, 2000, 1000, 500, 250, 125};

static int readWirelessRate(int selector, int *result)
{
    Byte args[2] = {(Byte)selector, 0}, out[80];
    int i, code;
    if (!command(0, 0xc0, args, 2, out) || out[0] != selector) return 0;
    code = out[1];
    for (i = 0; i < 7 && code != (1 << i); ++i) {}
    if (i == 7) return 0;
    *result = wirelessRates[i];
    return 1;
}

int readWirelessRateStored(int *rate)
{
    if (!rate || connectedPid() != 0xc1) return 0;
    return readWirelessRate(1, rate);
}

static int polling(int write, int value, int *result)
{
    Byte args[2] = {0}, out[80], prevCode = 0, prevStoredCode = 0, prevWiredCode = 0;
    int wireless = connectedPid() == 0xc1, i, j, code, stored, prevRate = 0, prevStored = 0, hasPrevStored = 0, hasPrevWired = 0;
    if (!wireless && connectedPid() != 0xc0) return 0;
    if (write) {
        if (wireless) {
            for (i = 0; i < 7 && wirelessRates[i] != value; ++i) {}
            if (i == 7) return 0;
            if (!readWirelessRate(0, &prevRate)) return 0;
            for (j = 0; j < 7 && wirelessRates[j] != prevRate; ++j) {}
            if (j == 7) return 0;
            prevCode = (Byte)(1 << j);
            if (readWirelessRate(1, &prevStored)) {
                for (j = 0; j < 7 && wirelessRates[j] != prevStored; ++j) {}
                if (j < 7) { prevStoredCode = (Byte)(1 << j); hasPrevStored = 1; }
            }
            args[0] = 0; args[1] = (Byte)(1 << i);
            if (!command(0, 0x40, args, 2, out)) return 0;
            args[0] = 1;
            if (!command(0, 0x40, args, 2, out)) {
                args[0] = 0; args[1] = prevCode;
                if (!command(0, 0x40, args, 2, out)) presetRollbackFailed = 1;
                return 0;
            }
        } else {
            Byte q[1] = {0};
            if (value != 125 && value != 250 && value != 500 && value != 1000) return 0;
            if (command(0, 0x85, q, 1, out) &&
                (out[0] == 1 || out[0] == 2 || out[0] == 4 || out[0] == 8)) {
                prevWiredCode = out[0];
                hasPrevWired = 1;
            }
            args[0] = (Byte)(1000 / value);
            if (!command(0, 5, args, 1, out)) {
                if (hasPrevWired) { args[0] = prevWiredCode; if (!command(0, 5, args, 1, out)) presetRollbackFailed = 1; }
                return 0;
            }
        }
    }
    if (wireless) {
        if (!readWirelessRate(0, result) ||
            (write && (*result != value || !readWirelessRate(1, &stored) || stored != value))) {
            if (write) {
                args[0] = 0; args[1] = prevCode;
                if (!command(0, 0x40, args, 2, out)) presetRollbackFailed = 1;
                if (hasPrevStored) {
                    args[0] = 1; args[1] = prevStoredCode;
                    if (!command(0, 0x40, args, 2, out)) presetRollbackFailed = 1;
                } else {
                    presetRollbackFailed = 1;
                }
            }
            return 0;
        }
        return 1;
    }
    args[0] = 0;
    if (!command(0, 0x85, args, 1, out) ||
        (out[0] != 1 && out[0] != 2 && out[0] != 4 && out[0] != 8)) {
        if (write && hasPrevWired) {
            args[0] = prevWiredCode;
            if (!command(0, 5, args, 1, out)) presetRollbackFailed = 1;
        }
        return 0;
    }
    code = out[0];
    *result = 1000 / code;
    if (write && *result != value) {
        if (hasPrevWired) {
            args[0] = prevWiredCode;
            if (!command(0, 5, args, 1, out)) presetRollbackFailed = 1;
        }
        return 0;
    }
    return 1;
}

static int lodMode(Byte out[80])
{
    Byte a[4] = {0, 4, 0, 0};
    return command(11, 0x8b, a, 4, out) && out[0] == 0 && out[1] == 4 && (out[2] == 4 || (out[2] == 1 && out[3] <= 2));
}

static int lodPair(Byte out[80])
{
    Byte a[11] = {0, 4};
    if (!command(11, 0x85, a, 11, out) || out[0] != 0 || out[1] != 4) return 0;
    if (out[2] == 4 && out[3] <= out[4] && out[4] <= 25 && out[5] <= 25 && out[4] > out[5]) {
        out[3] = out[4];
        out[4] = out[5];
        return 1;
    }
    return out[3] <= 25 && out[4] <= 25;
}

static int writeLodPair(int liftIdx, int landIdx, Byte out[80])
{
    Byte a11[11] = {0, 4, (Byte)liftIdx, (Byte)landIdx};
    Byte a4[4] = {0, 4, (Byte)liftIdx, (Byte)landIdx};
    if (command(11, 5, a11, 11, out)) return 1;
    return command(11, 5, a4, 4, out);
}

static int readLod(int key, int *v)
{
    Byte out[80];
    if (!lodMode(out)) return 0;
    if (key == 1) {
        *v = out[2] == 4 ? 3 : out[3];
        return 1;
    }
    if (!lodPair(out) || out[3] <= out[4]) return 0;
    *v = ((out[3] + 1) << 8) | (out[4] + 1);
    return 1;
}

static int lodRollbackFailed = 0;

int lastLodRollbackFailed(void)
{
    return lodRollbackFailed;
}

void clearLodRollbackFailed(void)
{
    lodRollbackFailed = 0;
}

static void restoreLod(int mode, int sym, int hasPair, int liftIdx, int landIdx)
{
    Byte ra[4] = {0, 4, (Byte)mode, (Byte)(mode == 1 ? sym : 0)}, rout[80];
    int ok = command(11, 11, ra, 4, rout);
    if (mode == 4 && hasPair) ok = writeLodPair(liftIdx, landIdx, rout) && ok;
    if (!ok) lodRollbackFailed = 1;
}

static int setLod(int key, int v)
{
    Byte a[4] = {0, 4, 1, 0}, out[80], pairOut[80];
    int lift = v >> 8, land = v & 255, actual, curMode, curSym;
    int beforeMode, beforeSym, hasBeforePair = 0, beforeLift = 0, beforeLand = 0;
    lodRollbackFailed = 0;
    if (key == 1 && (v < 0 || v > 2)) return 0;
    if (key == 10 && (lift < 2 || lift > 26 || land < 1 || land >= lift)) return 0;
    if (!lodMode(out)) return 0;
    curMode = out[2]; curSym = out[3];
    beforeMode = curMode; beforeSym = curSym;
    if (beforeMode == 4 && lodPair(pairOut)) {
        hasBeforePair = 1; beforeLift = pairOut[3]; beforeLand = pairOut[4];
    }
    if (key == 1 && curMode == 1 && curSym == v) return 1;
    if (key == 10 && curMode == 4 && hasBeforePair &&
        beforeLift == lift - 1 && beforeLand == land - 1) return 1;
    if (!command(11, 3, a, 3, out)) return 0;
    a[2] = (Byte)(key == 1 ? 1 : 4); a[3] = (Byte)(key == 1 ? v : 0);
    if (!command(11, 11, a, 4, out)) {
        if (!(curMode == a[2] && (key == 10 || curSym == a[3]))) {
            restoreLod(beforeMode, beforeSym, hasBeforePair, beforeLift, beforeLand);
            return 0;
        }
    }
    if (key == 10) {
        if (!writeLodPair(lift - 1, land - 1, out) || !lodMode(out) || out[2] != 4) {
            restoreLod(beforeMode, beforeSym, hasBeforePair, beforeLift, beforeLand);
            return 0;
        }
    }
    if (!readLod(key, &actual) || actual != v) {
        restoreLod(beforeMode, beforeSym, hasBeforePair, beforeLift, beforeLand);
        return 0;
    }
    return 1;
}

/* Native angle and dynamic settings support current-state selector 0
   and profile selector 1. A persistent write must agree with both. */
static int sensorNative(int key, int selector, int *v)
{
    Byte a[3] = {0}, out[80];
    int cmd = key == 6 ? 0x90 : key == 7 ? 0x94 : 0x91;
    a[0] = (Byte)selector;
    if (!command(11, cmd, a, key == 7 ? 3 : 2, out) || out[0] != selector) return 0;
    if (key == 7) {
        if (out[1] == 0) { *v = 0; return 1; }
        int angle = out[2] < 128 ? out[2] : out[2] - 256;
        if (out[1] != 1 || angle < -44 || angle > 44) return 0;
        *v = angle;
    } else {
        if (out[1] > (key == 6 ? 1 : 3)) return 0;
        *v = out[1];
    }
    return 1;
}

int readReceiverSlots(int *bitmap)
{
    Byte a[1] = {0}, out[80];
    if (!bitmap || !receiverCommand(0, 0xba, a, 1, out)) return 0;
    *bitmap = out[0];
    return 1;
}

int readReceiverSlotVersions(Byte ver[8])
{
    Byte a[8] = {0}, out[80];
    if (!ver || !receiverCommand(0, 0x93, a, 8, out)) return 0;
    memcpy(ver, out, 8);
    return 1;
}

static int readReceiverLed(int *v)
{
    Byte a[1] = {0}, out[80];
    if (!receiverCommand(7, 0x90, a, 1, out) || out[0] > 3) return 0;
    *v = out[0];
    return 1;
}

static int writeReceiverLed(int v)
{
    Byte a[1], out[80];
    int cur;
    if (v < 0 || v > 3 || !readReceiverLed(&cur)) return 0;
    if (cur == v) return 1;
    a[0] = (Byte)v;
    if (!receiverCommand(7, 0x10, a, 1, out)) return 0;
    return readReceiverLed(&cur) && cur == v;
}

int readSetting(int key, int *v)
{
    Byte a[2] = {0}, out[80];
    int raw[3];
    if (!v) return 0;
    if (key == 14) return readReceiverLed(v);
    if (key == 12 || key == 13) {
        int val;
        if (!spi(2, 0, key == 12 ? 0x56 : 0x40, 0, &val)) return 0;
        *v = key == 13 ? ((val >> 7) & 1) : (val == 0 ? 0 : val == 13 ? 1 : -1);
        return 1;
    }
    if (key == 0) return polling(0, 0, v);
    if (key == 1 || key == 10) return readLod(key, v);
    {
        const Preset *p = presetForKey(key);
        if (p) {
            if (!readFields(p, raw)) return 0;
            *v = presetIndex(p, raw);
            return 1;
        }
    }
    if (key == 6 || key == 7 || key == 11) return sensorNative(key, 0, v);
    if (key != 8 && key != 9) return 0;
    if (!command(7, key == 8 ? 0x83 : 0x81, a, key == 8 ? 2 : 1, out)) return 0;
    if (key == 8) {
        *v = be16(out);
    } else {
        int pctVal = (out[0] * 100 + 127) / 255;
        if (pctVal < 5 || pctVal > 100) return 0;
        *v = pctVal;
    }
    return 1;
}

int writeSetting(int key, int v)
{
    Byte a[3] = {0}, out[80];
    int old, stored, actual;
    if (key == 14) return writeReceiverLed(v);
    if (key == 12 || key == 13) {
        int cur, next, check, reg = key == 12 ? 0x56 : 0x40;
        if ((v != 0 && v != 1) || !spi(2, 0, reg, 0, &cur)) return 0;
        if (key == 12 && cur != 0 && cur != 13) return 0;
        next = key == 12 ? (v ? 13 : 0) : ((cur & 127) | (v << 7));
        return (next == cur || spi(1, 0, reg, next, &check)) &&
               spi(2, 0, reg, 0, &check) && check == next;
    }
    if (key == 1 || key == 10) return setLod(key, v);
    { const Preset *p = presetForKey(key); if (p) return applyPreset(p, v); }
    if (!readSetting(key, &old)) return 0;
    if (key == 6 || key == 7 || key == 11) {
        if ((key == 6 && (v < 0 || v > 1)) || (key == 7 && (v < -44 || v > 44)) ||
            (key == 11 && (v < 0 || v > 3))) return 0;
        if (!sensorNative(key, 1, &stored)) return 0;
        if (old == v && stored == v) return 1;
        a[0] = 1; a[1] = (Byte)(key == 7 ? (v != 0) : v); a[2] = (Byte)v;
        if (!command(11, key == 6 ? 0x10 : key == 7 ? 0x14 : 0x11, a, key == 7 ? 3 : 2, out)) return 0;
        return sensorNative(key, 1, &stored) && stored == v &&
               sensorNative(key, 0, &actual) && actual == v;
    }
    if (key == 0) {
        if (old == v && (connectedPid() != 0xc1 || (readWirelessRate(1, &stored) && stored == v)))
            return 1;
        return polling(1, v, &actual);
    }
    if (key == 8 && (v < 0 || v > SLEEP_MAX_SECONDS)) return 0;
    if (key == 9 && (v < 5 || v > 100)) return 0;
    if (old == v) return 1;
    if (key == 8) { a[0] = (Byte)(v >> 8); a[1] = (Byte)v; }
    else if (key == 9) a[0] = (Byte)((v * 255 + 50) / 100);
    else return 0;
    if (!command(7, key == 8 ? 3 : 1, a, key == 8 ? 2 : 1, out)) return 0;
    return readSetting(key, &actual) && actual == v;
}

static int validCurveFloat(float v)
{
    return (v == v) && v >= 0.10f && v <= 5.00f;
}

static int curveThresholdSelector(int selector, int mode, int *v)
{
    Byte a[3], out[80];
    if (mode < 0 || mode > 3 || !v) return 0;
    a[0] = (Byte)selector; a[1] = (Byte)mode; a[2] = 0;
    if (!command(11, 0x92, a, 3, out) || out[0] != (Byte)selector ||
        out[1] != (Byte)mode || out[2] > CURVE_MAX_THRESHOLD) return 0;
    *v = out[2];
    return 1;
}

int readCurveThreshold(int mode, int *v)
{
    return curveThresholdSelector(0, mode, v);
}

int writeCurveThreshold(int mode, int v)
{
    Byte a[3], out[80];
    int cur, stored, checkCur, checkStored;
    if (mode < 0 || mode > 3 || v < 0 || v > CURVE_MAX_THRESHOLD) return 0;
    if (!curveThresholdSelector(0, mode, &cur) || !curveThresholdSelector(1, mode, &stored)) return 0;
    if (cur == v && stored == v) return 1;
    a[0] = 1; a[1] = (Byte)mode; a[2] = (Byte)v;
    if (!command(11, 0x12, a, 3, out)) {
        if (!curveThresholdSelector(1, mode, &checkStored) || checkStored != stored) {
            a[0] = 1; a[1] = (Byte)mode; a[2] = (Byte)stored;
            if (!command(11, 0x12, a, 3, out)) presetRollbackFailed = 1;
        }
        return 0;
    }
    a[0] = 0; a[1] = (Byte)mode; a[2] = (Byte)v;
    if (!command(11, 0x12, a, 3, out) ||
        !curveThresholdSelector(1, mode, &checkStored) || checkStored != v ||
        !curveThresholdSelector(0, mode, &checkCur) || checkCur != v) {
        a[0] = 1; a[1] = (Byte)mode; a[2] = (Byte)stored;
        if (!command(11, 0x12, a, 3, out)) presetRollbackFailed = 1;
        a[0] = 0; a[1] = (Byte)mode; a[2] = (Byte)cur;
        if (!command(11, 0x12, a, 3, out)) presetRollbackFailed = 1;
        return 0;
    }
    return 1;
}

int readCustomCurve(float pts[CURVE_POINTS])
{
    Byte a[69], out[80];
    int start, chunk, i;
    if (!pts) return 0;
    for (start = 0; start < CURVE_POINTS; start += 16) {
        chunk = CURVE_POINTS - start;
        if (chunk > 16) chunk = 16;
        memset(a, 0, sizeof a);
        a[0] = 0; a[1] = 3; a[2] = CURVE_POINTS; a[3] = (Byte)start; a[4] = (Byte)chunk;
        if (!command(11, 0x93, a, 5 + chunk * 4, out)) return 0;
        if (out[1] != 3 || out[2] != CURVE_POINTS || out[3] != (Byte)start || out[4] != (Byte)chunk) return 0;
        for (i = 0; i < chunk; i++) {
            float fv;
            memcpy(&fv, out + 5 + i * 4, 4);
            if (!validCurveFloat(fv)) return 0;
            pts[start + i] = fv;
        }
    }
    return 1;
}

static int restoreCurveMode(int prevMode)
{
    Byte a[2], out[80];
    int actual = -1;
    if (prevMode == 3) return 1;
    a[0] = 0; a[1] = (Byte)prevMode;
    if (!command(11, 0x11, a, 2, out)) return 0;
    return sensorNative(11, 0, &actual) && actual == prevMode;
}

static int writeCurveChunks(const float pts[CURVE_POINTS])
{
    Byte a[69], out[80];
    int start, chunk, i;
    a[0] = 0; a[1] = 3;
    if (!command(11, 0x11, a, 2, out)) return 0;
    for (start = 0; start < CURVE_POINTS; start += 16) {
        chunk = CURVE_POINTS - start;
        if (chunk > 16) chunk = 16;
        a[0] = 1; a[1] = 3; a[2] = CURVE_POINTS; a[3] = (Byte)start; a[4] = (Byte)chunk;
        for (i = 0; i < chunk; i++) memcpy(a + 5 + i * 4, &pts[start + i], 4);
        if (!command(11, 0x13, a, 5 + chunk * 4, out)) return 0;
    }
    return 1;
}

static int curveRestoreFailed = 0;

int lastCurveRestoreFailed(void)
{
    return curveRestoreFailed;
}

void clearCurveRestoreFailed(void)
{
    curveRestoreFailed = 0;
}

int writeCustomCurve(const float pts[CURVE_POINTS])
{
    Byte a[69], out[80];
    float orig[CURVE_POINTS], verify[CURVE_POINTS];
    int start, chunk, i, prevMode = -1, hasOrig = 0, wroteAny = 0, ok = 0;
    curveRestoreFailed = 0;
    if (!pts) return 0;
    for (i = 0; i < CURVE_POINTS; i++) {
        if (!validCurveFloat(pts[i])) return 0;
    }
    if (!sensorNative(11, 0, &prevMode) || prevMode < 0 || prevMode > 3) return 0;
    hasOrig = readCustomCurve(orig);
    if (!hasOrig) return 0;
    a[0] = 0; a[1] = 3;
    if (!command(11, 0x11, a, 2, out)) {
        if (!restoreCurveMode(prevMode)) curveRestoreFailed = 1;
        return 0;
    }
    for (start = 0; start < CURVE_POINTS; start += 16) {
        chunk = CURVE_POINTS - start;
        if (chunk > 16) chunk = 16;
        a[0] = 1; a[1] = 3; a[2] = CURVE_POINTS; a[3] = (Byte)start; a[4] = (Byte)chunk;
        for (i = 0; i < chunk; i++) memcpy(a + 5 + i * 4, &pts[start + i], 4);
        wroteAny = 1;
        if (!command(11, 0x13, a, 5 + chunk * 4, out)) goto cleanup;
    }
    if (!readCustomCurve(verify) || memcmp(verify, pts, CURVE_POINTS * sizeof(float)) != 0) goto cleanup;
    ok = 1;
cleanup:
    if (!ok && hasOrig && wroteAny) {
        if (!writeCurveChunks(orig) || !readCustomCurve(verify) ||
            memcmp(verify, orig, CURVE_POINTS * sizeof(float)) != 0) {
            curveRestoreFailed = 1;
        }
    }
    if (!restoreCurveMode(prevMode)) {
        curveRestoreFailed = 1;
        return 0;
    }
    return ok;
}

int readAuthFingerprint(AuthFingerprintInfo *info)
{
    Byte a[17], out[80] = {0};
    int i;
    Byte x = 0xA5U, sum = 0U;
    if (!info) return 0;
    memset(info, 0, sizeof *info);
    memset(a, 0, sizeof a);
    a[0] = 0x1F;
    if (!command(11, 0x86, a, 17, out) || out[0] != 0xAA) return 0;
    if (out[1] != 'S' || out[2] != 'Y' || out[3] == 0) return 0;
    for (i = 1; i <= 14; ++i) {
        x ^= out[i];
        sum = (Byte)(sum + out[i]);
    }
    if (out[15] != x || out[16] != sum) return 0;
    info->verified = 1;
    info->protoVer = out[3];
    info->modelId  = out[4];
    memcpy(info->author, out + 5, 10);
    info->author[10] = 0;
    return 1;
}

static unsigned short wlU16Le(const Byte *p)
{
    return (unsigned short)((unsigned short)p[0] | ((unsigned short)p[1] << 8));
}

static unsigned int wlU32Le(const Byte *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int parseWiredLateReadReply(const Byte *out, WiredLateReadInfo *info)
{
    if (!out || !info) return 0;
    memset(info, 0, sizeof *info);
    if (out[0] != 0xAA) return 0;
    info->supported     = 1;
    info->flags         = out[1];
    info->delayUs       = wlU16Le(out + 2);
    info->lastLoadRelUs = wlU16Le(out + 4);
    info->lastWaitUs    = wlU16Le(out + 6);
    info->minWaitUs     = wlU16Le(out + 8);
    info->maxWaitUs     = wlU16Le(out + 10);
    info->missCnt       = wlU16Le(out + 12);
    info->hitCnt        = wlU32Le(out + 14);
    info->onTimeStreak  = wlU16Le(out + 18);
    info->minDelayUs    = wlU16Le(out + 20);
    info->maxDelayUs    = wlU16Le(out + 22);
    return 1;
}

int readWiredLateRead(WiredLateReadInfo *info)
{
    Byte a[24], out[80] = {0};
    if (!info) return 0;
    memset(info, 0, sizeof *info);
    memset(a, 0, sizeof a);
    a[0] = 0x14;
    if (!command(11, 0x86, a, 24, out)) return 0;
    return parseWiredLateReadReply(out, info);
}

int writeWiredLateReadEnable(int enable, WiredLateReadInfo *after)
{
    Byte a[24], out[80] = {0};
    WiredLateReadInfo tmp;
    memset(a, 0, sizeof a);
    a[0] = 0x13;
    a[1] = enable ? 1 : 0;
    if (!command(11, 0x86, a, 24, out) || out[0] != 0xAA) return 0;
    if (((out[1] & WL_FLAG_ENABLE) != 0) != (enable != 0)) return 0;
    if (readWiredLateRead(&tmp)) {
        if (after) *after = tmp;
        return ((tmp.flags & WL_FLAG_ENABLE) != 0) == (enable != 0);
    }
    return 0;
}

int resetWiredLateReadTelemetry(void)
{
    Byte a[4], out[80] = {0};
    memset(a, 0, sizeof a);
    a[0] = 0x15;
    return command(11, 0x86, a, 4, out) && out[0] == 0xAA;
}
