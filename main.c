#include "app.h"
#include "settings.h"
#include "layout.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

enum { DONE = WM_APP + 1, TABGET = 0x130B, TBSETPOS = WM_USER + 5, TBPOS = WM_USER, TIMER_WATCH = 11, TIMER_WAKE_RETRY = 12, TIMER_HOTPLUG_RETRY = 13 };
enum Action { SCAN, OPEN_DEVICE, APPLY_CONFIG, MAPPING, WL_TOGGLE, WL_RESET, WL_REFRESH };

static void formatWide(wchar_t *out, size_t count, const wchar_t *fmt, ...) {
    va_list args;
    if (!out || !count) return;
    va_start(args, fmt);
    { int n = _vsnwprintf(out, count, fmt, args); if (n < 0 || (size_t)n >= count) out[count - 1] = 0; }
    va_end(args);
}
#define formatArray(buf, ...) formatWide((buf), sizeof(buf)/sizeof((buf)[0]), __VA_ARGS__)

static void loadProc(void *dst, size_t size, HMODULE mod, const char *name) {
    FARPROC proc = mod ? GetProcAddress(mod, name) : NULL;
    if (size == sizeof(proc)) memcpy(dst, &proc, sizeof(proc));
    else memset(dst, 0, size);
}

static int commandLineHas(const wchar_t *flag) {
    const wchar_t *start = GetCommandLineW(), *cl = start;
    size_t n = wcslen(flag);
    while (cl && *cl) {
        int leadOk = (cl == start || cl[-1] == L' ' || cl[-1] == L'\t' || cl[-1] == L'\"');
        if (leadOk && wcsncmp(cl, flag, n) == 0 && (cl[n] == 0 || cl[n] == L' ' || cl[n] == L'\t' || cl[n] == L'\"')) return 1;
        ++cl;
    }
    return 0;
}

/* --safemode: read-only diagnostics self-rescue. Never writes to the device. */
static int safeModeDiagnostics(void) {
    int i, count;
    if (!commandLineHas(L"--safemode")) return 0;
    printf("ViperConfig safemode: read-only diagnostics (no device writes)\n");
    count = discover();
    printf("Devices discovered: %d\n", count);
    for (i = 0; i < count; i++) {
        unsigned char fw[80] = {0};
        int bound = bindDevice(i);
        printf("[%d] pid=0x%02X bound=%d path=%ls\n", i, discoveredPid(i), bound, devicePaths[i]);
        if (bound) {
            if (mouseVersion(fw))
                printf("    fw=%u.%u.%02u\n", fw[0], fw[1], fw[79] ? fw[2] : 0);
            else
                printf("    fw=read failed (device may be asleep)\n");
        }
    }
    disconnectDevice();
    printf("safemode complete. Start without --safemode for the GUI.\n");
    fflush(stdout);
    return 1;
}

static int keyToId(int k) {
    if (k == 14) return 216;
    if (k == 15) return 220;
    if (k == 16) return 221;
    return k >= 11 ? 201 + k : 200 + k;
}

#define LANDING_PRESET_COUNT 4
#define DEADZONE_PRESET_COUNT 3
#define HIGHDPI_PRESET_COUNT 4

static int presetLimitForKey(int k) {
    if (k == 2) return FPS_PRESET_COUNT;
    if (k == 5) return LANDING_PRESET_COUNT;
    if (k == 15) return DEADZONE_PRESET_COUNT;
    if (k == 16) return HIGHDPI_PRESET_COUNT;
    return 0;
}

typedef struct {
    int value[KEYS], valid[KEYS], stagesOK, mapOK[2], pid, fwOK, battery, rxOK, charge, rxConn;
    int rxSlots, rxSlotVerOK, usbSpeed;
    int activeStage, activeStageOK, rateStored, rateStoredOK;
    int hook;
    AuthFingerprintInfo auth;
    WiredLateReadInfo wl;
    int threshOK[4], thresh[4], customCurveOK;
    float customCurve[CURVE_POINTS];
    unsigned char table[38], ids[2][8], records[2][8][7], fw[80], rx[80], rxSlotVer[8];
} Snapshot;

typedef struct {
    enum Action action;
    LONG gen;
    int count, selected, applied, failed, stale, copyMap, layer, targetRow, sourceRow, wlEnable;
    int changed[KEYS], desired[KEYS], wantTarget[KEYS], hasTarget[KEYS], succeeded[KEYS];
    int stagesChanged, activeOnly, stagesSucceeded, mapSucceeded, modeChanged, needReadMapping;
    int threshChanged[4], desiredThresh[4], threshSucceeded[4];
    int curveChanged, curveSucceeded;
    float desiredCurve[CURVE_POINTS];
    unsigned char desiredTable[38];
    int wirelessNoReply;
    wchar_t wanted[512], draftPath[512];
    Snapshot before, after;
} Job;

static const int rateAll[] = {125, 250, 500, 1000, 2000, 4000, 8000};
static HWND root;
static Snapshot state;
static Job job;
static wchar_t selectedPath[512], synapseConflictProc[80];
static int busy, online, zh, page, rendering, offline, closing, changePending, dialogOpen, synapseConflictTier;
/* Set once at startup. Simulating an online UI must never start a real device worker. */
static int noDeviceSession, blockedMockJob;
static LONG activeGen;
static volatile LONG doneGen;
static int ratePersistPending, ratePersistTarget;
static int marks[KEYS], stageDirty[5], activeDirty, pendingActive, deviceCount;
static int pendingCount;
static int clickCount, mapDirty, mapTarget = -1, mapDonor = -1, mapLayer;
static int threshDirty[4], pendingThresh[4], curveDirty;
static float pendingCurve[CURVE_POINTS], pendingNodes[5];
static LARGE_INTEGER lastClick, frequency;

static int currentActiveStage(const Snapshot *s) {
    if (s->activeStageOK && s->activeStage >= 1 && s->activeStage <= s->table[2])
        return s->activeStage;
    return s->table[1];
}

static const wchar_t *tr(const wchar_t *en, const wchar_t *cn) { return zh ? cn : en; }
static void status(const wchar_t *s) {
    if (synapseConflictTier >= 2 && synapseConflictProc[0] && s) {
        wchar_t prefixed[320];
        formatArray(prefixed, tr(L"[Synapse: %ls] %ls", L"[雷云冲突: %ls] %ls"), synapseConflictProc, s);
        SetWindowTextW(ui(105), prefixed);
        return;
    }
    SetWindowTextW(ui(105), s);
}
static int choice(int id) { return (int)SendMessageW(ui(id), CB_GETCURSEL, 0, 0); }
static void choose(int id, int i) { SendMessageW(ui(id), CB_SETCURSEL, i, 0); }
static void item(int id, const wchar_t *s) { SendMessageW(ui(id), CB_ADDSTRING, 0, (LPARAM)s); }

static void integerText(int id, int v) {
    wchar_t s[24]; formatArray(s, L"%d", v); SetWindowTextW(ui(id), s);
}

static int number(int id, int lo, int hi, int *out) {
    wchar_t s[32], *end; long v;
    if (!GetWindowTextW(ui(id), s, 32)) return 0;
    v = wcstol(s, &end, 10);
    if (end == s || *end || v < lo || v > hi) return 0;
    *out = (int)v; return 1;
}

static int stageValue(const unsigned char t[38], int row, int axis) {
    int pos = 4 + 7 * row + 2 * axis; return (t[pos] << 8) | t[pos + 1];
}

static void putStage(unsigned char t[38], int row, int axis, int value) {
    int pos = 4 + 7 * row + 2 * axis; t[pos] = (unsigned char)(value >> 8); t[pos + 1] = (unsigned char)(value & 255);
}

static int needsSensorHook(int key) {
    return (key >= 2 && key <= 5) || key == 12 || key == 13 || key == 15 || key == 16;
}

static void readAvailableSettings(Snapshot *s, int (*reader)(int, int *)) {
    int k;
    for (k = 0; k < KEYS; k++)
        s->valid[k] = (!needsSensorHook(k) || s->hook == 1) && reader(k, &s->value[k]);
}

static void readReceiverInfo(Snapshot *s) {
    s->rxOK = receiverVersion(s->rx);
    readReceiverConn(&s->rxConn);
    readReceiverSlots(&s->rxSlots);
    s->rxSlotVerOK = readReceiverSlotVersions(s->rxSlotVer);
}

static int isUsbSpeedDegraded(const Snapshot *s) {
    return s && s->pid == 0xc1 &&
           (s->usbSpeed == USB_SPEED_LOW || s->usbSpeed == USB_SPEED_FULL);
}

static const wchar_t *usbSpeedTag(const Snapshot *s) {
    if (!s || s->usbSpeed < 0) return NULL;
    if (s->usbSpeed == USB_SPEED_LOW)
        return s->pid == 0xc1 ? tr(L"USB 1.1 Low-Speed (1K cap)", L"USB 1.1 低速 (限1K)")
                              : tr(L"USB 1.1 Low-Speed", L"USB 1.1 低速");
    if (s->usbSpeed == USB_SPEED_FULL)
        return s->pid == 0xc1 ? tr(L"USB 1.1 Full-Speed (1K cap)", L"USB 1.1 全速 (限1K)")
                              : tr(L"USB 1.1 Full-Speed", L"USB 1.1 全速");
    if (s->usbSpeed == USB_SPEED_HIGH) return tr(L"USB 2.0 High-Speed", L"USB 2.0 高速");
    if (s->usbSpeed == USB_SPEED_SUPER) return tr(L"USB 3.0 SuperSpeed", L"USB 3.0 超高速");
    return NULL;
}

static void readAll(Snapshot *s) {
    memset(s, 0, sizeof *s);
    s->pid = connectedPid();
    s->battery = -1; s->charge = -1; s->rxConn = -1; s->rxSlots = -1; s->usbSpeed = connectedUsbSpeed();
    s->fwOK = mouseVersion(s->fw);
    if (!s->fwOK) {
        if (s->pid == 0xc1) readReceiverInfo(s);
        return;
    }
    {
        unsigned char args[4] = {0}, reply[80];
        if (command(7, 0x80, args, 2, reply)) s->battery = (reply[1] * 100 + 127) / 255;
        readCharging(&s->charge);
        if (s->pid == 0xc1) {
            readReceiverInfo(s);
            s->rateStoredOK = readWirelessRateStored(&s->rateStored);
        }
    }
    s->stagesOK = readStages(s->table);
    if (s->stagesOK) s->activeStageOK = readActiveStage(&s->activeStage);
    s->hook = probeSensorHook();
    if (s->hook == 1) readAuthFingerprint(&s->auth);
    readWiredLateRead(&s->wl);
    readAvailableSettings(s, readSetting);
    {
        int m;
        for (m = 0; m < 4; m++) s->threshOK[m] = readCurveThreshold(m, &s->thresh[m]);
        s->customCurveOK = readCustomCurve(s->customCurve);
        if (!s->customCurveOK) {
            for (m = 0; m < CURVE_POINTS; m++) s->customCurve[m] = 1.0f;
        }
    }
}

static int applySingleKey(int k) {
    int current;
    if (k == 10) {
        int mode;
        if (!job.before.valid[1] || !readSetting(1, &mode) || mode != job.before.value[1]) return 0;
        if (job.before.valid[k] && (!readSetting(k, &current) || current != job.before.value[k])) return 0;
    } else if (!readSetting(k, &current)) {
        return 0;
    } else if (current == job.desired[k] && k != 0 && k != 6 && k != 7 && k != 11) {
        job.applied++; job.succeeded[k] = 1; return 1;
    } else if (current != job.before.value[k] && current != job.desired[k]) {
        job.stale = 1; return 0;
    }
    if (writeSetting(k, job.desired[k])) {
        job.applied++; job.succeeded[k] = 1; return 1;
    }
    return 0;
}

static int reconcileSensorTargetsAfterModeChange(int (*reader)(int, int *)) {
    int k, cur;
    if (job.before.hook != 1) return 1;
    for (k = 0; k < KEYS; k++) {
        if (!needsSensorHook(k) || !job.before.valid[k] || !job.hasTarget[k]) continue;
        if (!reader(k, &cur)) return 0;
        job.before.value[k] = cur;
        if (cur != job.wantTarget[k]) {
            job.changed[k] = 1;
            job.desired[k] = job.wantTarget[k];
        }
    }
    return 1;
}

static DWORD WINAPI perform(void *arg) {
    int i, k;
    (void)arg;
    if (job.action == SCAN || job.action == OPEN_DEVICE) {
        disconnectDevice(); job.selected = -1;
        if (job.action == SCAN) job.count = discover();
        for (i = 0; i < job.count; i++) {
            if (job.wanted[0] && _wcsicmp(devicePaths[i], job.wanted)) continue;
            if (!job.wanted[0] && job.count != 1) break;
            if (bindDevice(i)) { job.selected = i; break; }
            if (discoveredPid(i) == 0xc1) {
                job.wirelessNoReply = 1;
                lstrcpynW(job.wanted, devicePaths[i], 512);
            }
        }
        if (job.selected >= 0) {
            readAll(&job.after);
            if (job.after.fwOK && job.needReadMapping &&
                _wcsicmp(devicePaths[job.selected], job.draftPath) == 0) {
                for (i = 0; i < 2; i++)
                    job.after.mapOK[i] = readMapping(i, job.after.ids[i], job.after.records[i]);
            }
            job.wirelessNoReply = !job.after.fwOK && discoveredPid(job.selected) == 0xc1;
        }
    } else if (job.action == MAPPING) {
        job.after = job.before;
        for (i = 0; i < 2; i++) job.after.mapOK[i] = readMapping(i, job.after.ids[i], job.after.records[i]);
    } else if (job.action == APPLY_CONFIG) {
        job.modeChanged = 0;
        /* Phase 1: DPI stages & native settings (which may reload sensor mode tables). */
        if (job.stagesChanged) {
            int ok = job.activeOnly
                ? writeActiveStage(job.desiredTable[1])
                : writeStages(job.before.table, job.desiredTable);
            job.modeChanged = 1;
            if (ok) { job.applied++; job.stagesSucceeded = 1; }
            else job.failed++;
        }
        for (k = 0; k < KEYS && !job.failed; k++) {
            if (!job.changed[k] || needsSensorHook(k)) continue;
            if (k == 0) job.modeChanged = 1;
            if (!applySingleKey(k)) job.failed++;
        }
        /* Phase 2: If DPI/polling changed and sensor hook is active, re-read tracked
           sensor-hook items and re-schedule any item reset away from the desired target. */
        if (!job.failed && job.before.hook == 1) {
            if (job.modeChanged && !reconcileSensorTargetsAfterModeChange(readSetting))
                job.failed++;
            for (k = 0; k < KEYS && !job.failed; k++) {
                if (!job.changed[k] || !needsSensorHook(k) || !job.before.valid[k]) continue;
                if (!applySingleKey(k)) job.failed++;
            }
        }
        {
            int m;
            for (m = 0; m < 4 && !job.failed; m++) {
                if (!job.threshChanged[m]) continue;
                if (writeCurveThreshold(m, job.desiredThresh[m])) {
                    job.applied++; job.threshSucceeded[m] = 1;
                } else {
                    job.failed++;
                }
            }
        }
        if (job.curveChanged && !job.failed) {
            if (writeCustomCurve(job.desiredCurve)) {
                job.applied++; job.curveSucceeded = 1;
            } else {
                job.failed++;
            }
        }
        if (job.copyMap && !job.failed) {
            int l = job.layer, t = job.targetRow, d = job.sourceRow;
            if (l >= 0 && l <= 1 && t >= 0 && t < 8 && d >= 0 && d < 8 &&
                copyAssignment(l, job.before.ids[l][t], job.before.ids[l][d],
                               job.before.records[l][t], job.before.records[l][d])) {
                job.applied++; job.mapSucceeded = 1;
            } else {
                job.failed++;
            }
        }
        readAll(&job.after);
        if (job.copyMap && job.after.fwOK)
            for (i = 0; i < 2; i++) job.after.mapOK[i] = readMapping(i, job.after.ids[i], job.after.records[i]);
    } else if (job.action == WL_TOGGLE) {
        job.after = job.before;
        job.applied = writeWiredLateReadEnable(job.wlEnable, &job.after.wl);
        job.failed = !job.applied;
        if (!job.applied) readWiredLateRead(&job.after.wl);
    } else if (job.action == WL_RESET) {
        job.after = job.before;
        job.applied = resetWiredLateReadTelemetry();
        job.failed = !job.applied;
        readWiredLateRead(&job.after.wl);
    } else if (job.action == WL_REFRESH) {
        job.after = job.before;
        job.applied = readWiredLateRead(&job.after.wl);
        job.failed = !job.applied;
    }
    InterlockedExchange(&doneGen, job.gen);
    PostMessageW(root, DONE, 0, (LPARAM)job.gen);
    return 0;
}

static void inputsChanged(void) {
    int i, dirty = activeDirty || mapDirty || curveDirty || pendingCount != state.table[2];
    for (i = 0; i < 4; i++) if (threshDirty[i]) dirty = 1;
    for (i = 0; i < KEYS; i++) dirty |= marks[i];
    for (i = 0; i < 5; i++) dirty |= stageDirty[i];
    if (state.pid == 0xc1 && state.valid[0] &&
        ratePersistPending && (!state.rateStoredOK || state.rateStored != ratePersistTarget))
        dirty = 1;
    EnableWindow(ui(106), dirty && online && !busy);
}

static void clearChanges(void) {
    memset(marks, 0, sizeof marks); memset(stageDirty, 0, sizeof stageDirty);
    memset(threshDirty, 0, sizeof threshDirty);
    activeDirty = mapDirty = curveDirty = 0; mapTarget = mapDonor = -1;
}

static void begin(enum Action a) {
    HANDLE thread;
    if (busy || offline) return;
    if (noDeviceSession) { blockedMockJob = 1; return; }
    activeGen = (activeGen >= 0x7ffffff0) ? 1 : (activeGen + 1);
    job.action = a; job.gen = activeGen; busy = 1;
    InterlockedExchange(&doneGen, 0);
    EnableWindow(root, FALSE);
    status(tr(L"Reading device…", L"正在与设备通信…"));
    thread = CreateThread(NULL, 0, perform, NULL, 0, NULL);
    if (thread) {
        CloseHandle(thread);
        SetTimer(root, TIMER_WATCH, 150, NULL);
        return;
    }
    busy = 0; EnableWindow(root, TRUE);
    status(tr(L"Could not start device request.", L"设备请求未能启动。"));
}

static void stopTiming(void);
static int currentCurveMode(void);
static void syncCurveControlsForMode(void);
static void curveNodesFromTable(const float tbl[CURVE_POINTS], float nodes[5]);
static void prepareReconnectDraftJob(Job *j);
static void refresh(const wchar_t *path, enum Action a) {
    stopTiming(); KillTimer(root, 10);
    wchar_t saved[512] = {0};
    if (path) lstrcpynW(saved, path, 512);
    memset(&job, 0, sizeof job);
    lstrcpynW(job.wanted, saved, (int)(sizeof(job.wanted) / sizeof(job.wanted[0])));
    job.count = deviceCount;
    prepareReconnectDraftJob(&job);
    begin(a);
}

static void options(void) {
    int i;
    const wchar_t *sym[] = {L"Low", L"Medium", L"High", L"Asymmetric"};
    const wchar_t *symZH[] = {L"低", L"中", L"高", L"非对称"};
    for (i = 0; i < 4; i++) item(201, zh ? symZH[i] : sym[i]);
    for (i = 1; i <= 5; i++) { wchar_t s[4]; formatArray(s, L"%d", i); item(215, s); }
    item(202, L"20,000 FPS");
    item(202, tr(L"13,000 FPS candidate", L"13,000 FPS 候选"));
    item(202, tr(L"Dynamic", L"动态"));
    item(202, tr(L"Factory high", L"出厂高帧"));
    item(202, tr(L"FW high-frame", L"固件高帧"));
    item(202, tr(L"FW high-CPI", L"固件高 CPI"));
    item(202, tr(L"FW mode 2", L"固件模式 2"));
    item(202, tr(L"FW low-power", L"固件低功耗"));
    item(202, tr(L"Custom / Unlisted", L"自定义配置"));
    for (i = 0; i < 2; i++) {
        item(213, i ? tr(L"On", L"开") : tr(L"Off", L"关"));
        item(214, i ? tr(L"On", L"开") : tr(L"Off", L"关"));
        item(203, i ? tr(L"On", L"开") : tr(L"Off", L"关"));
        item(206, i ? tr(L"On", L"开") : tr(L"Off", L"关"));
    }
    item(204, tr(L"Default", L"默认")); item(204, tr(L"Disabled", L"关闭"));
    item(205, tr(L"6.25 ms (Raw)", L"6.25 ms 极短"));
    item(205, tr(L"12.5 ms (Balanced)", L"12.5 ms 适中"));
    item(205, tr(L"450 ms (Stock)", L"450 ms 原厂"));
    item(205, tr(L"FW High-CPI (0x10)", L"固件高 CPI"));
    item(205, tr(L"Mode default / Auto", L"模式原值 / 自动"));
    item(220, tr(L"Off (Raw)", L"全关 (Raw)"));
    item(220, tr(L"Clean (Stock)", L"轻度 (原厂)"));
    item(220, tr(L"Steady", L"强防震"));
    item(220, tr(L"Unlisted / Keep current", L"未收录 / 保持原值"));
    item(221, tr(L"Off (Raw)", L"全关 (Raw)"));
    item(221, tr(L"Light (Stock)", L"轻度 (原厂)"));
    item(221, tr(L"Medium", L"中度"));
    item(221, tr(L"Heavy", L"重度"));
    item(221, tr(L"Unlisted / Keep current", L"未收录 / 保持原值"));
    item(212, tr(L"Classic", L"经典"));
    item(212, tr(L"Natural", L"自然"));
    item(212, tr(L"Jump", L"跳跃"));
    item(212, tr(L"Custom", L"自定义"));
    item(216, tr(L"Mode 0", L"模式 0"));
    item(216, tr(L"Connection", L"连接状态"));
    item(216, tr(L"Battery", L"电量指示"));
    item(216, tr(L"Low battery", L"低电警示"));
    item(510, tr(L"Primary", L"主层")); item(510, tr(L"Secondary", L"第二层")); choose(510, 0);
}

static void maps(void) {
    int i, l = choice(510) == 1, j; wchar_t s[160];
    SendMessageW(ui(511), LB_RESETCONTENT, 0, 0);
    SendMessageW(ui(513), CB_RESETCONTENT, 0, 0);
    EnableWindow(ui(513), online && state.mapOK[l]);
    if (!state.mapOK[l]) {
        SendMessageW(ui(511), LB_ADDSTRING, 0, (LPARAM)tr(L"Read both layers to compare assignments.", L"读取两层后可比较各按键的配置。"));
        return;
    }
    for (i = 0; i < 8; i++) {
        const wchar_t *result = tr(L"Other layer unavailable", L"另一层未读到");
        if (state.mapOK[1 - l])
            for (j = 0; j < 8; j++)
                if (state.ids[l][i] == state.ids[1 - l][j]) {
                    result = memcmp(state.records[l][i], state.records[1 - l][j], 7)
                        ? tr(L"Different assignment", L"两层动作不同")
                        : tr(L"Same assignment", L"两层动作相同");
                    break;
                }
        formatArray(s, tr(L"Control %u       %ls", L"逻辑按键 %u       %ls"), state.ids[l][i], result);
        SendMessageW(ui(511), LB_ADDSTRING, 0, (LPARAM)s);
        formatArray(s, tr(L"Control %u", L"逻辑按键 %u"), state.ids[l][i]);
        item(513, s);
    }
}

static void setStageCount(int count) {
    int i, j, curActive = currentActiveStage(&state);
    pendingCount = count;
    choose(215, count - 1);
    if (pendingActive > count) pendingActive = count;
    activeDirty = pendingActive != curActive;
    for (i = 0; i < 5; i++) {
        int enabled = online && state.stagesOK && i < count;
        EnableWindow(ui(300 + i), enabled);
        SendMessageW(ui(300 + i), BM_SETCHECK, enabled && pendingActive == i + 1, 0);
        for (j = 0; j < 2; j++) {
            EnableWindow(ui(420 + 10 * j + i), enabled);
            EnableWindow(ui(400 + 10 * j + i), enabled);
        }
    }
}

static void formatSubtleWatermark(wchar_t *out, size_t count, int chinese, int fwOk) {
    static const unsigned short zhFree[] = {0x5A2BU, 0x5A33U, 0x5A37U, 0x5A35U, 0x5A29U, 0x5A3BU, 0x5A31U, 0x5A2FU, 0x5A23U, 0x5A2FU, 0x5A7AU, 0x5AEDU, 0x5A7AU, 0x055AU, 0x34CAU, 0};
    static const unsigned short zhFw[]   = {0x5A2BU, 0x5A33U, 0x5A37U, 0x5A35U, 0x5A29U, 0x5A3BU, 0x5A31U, 0x5A2FU, 0x5A23U, 0x5A2FU, 0x5A7AU, 0x5AEDU, 0x5A7AU, 0xD8F5U, 0x281DU, 0x07A8U, 0xC0D6U, 0};
    static const unsigned short enFree[] = {0x5A2BU, 0x5A33U, 0x5A37U, 0x5A35U, 0x5A29U, 0x5A3BU, 0x5A31U, 0x5A2FU, 0x5A23U, 0x5A2FU, 0x5A7AU, 0x5AEDU, 0x5A7AU, 0x5A15U, 0x5A09U, 0x5A09U, 0};
    static const unsigned short enFw[]   = {0x5A2BU, 0x5A33U, 0x5A37U, 0x5A35U, 0x5A29U, 0x5A3BU, 0x5A31U, 0x5A2FU, 0x5A23U, 0x5A2FU, 0x5A7AU, 0x5AEDU, 0x5A7AU, 0x5A1CU, 0x5A0DU, 0x7D49U, 0};
    const unsigned short *src = chinese ? (fwOk ? zhFw : zhFree) : (fwOk ? enFw : enFree);
    size_t i = 0;
    if (!out || !count) return;
    while (src[i] && i + 1 < count) {
        out[i] = (wchar_t)(src[i] ^ 0x5A5AU);
        ++i;
    }
    out[i] = 0;
}

static void setLodPairUI(int lift, int land);
static void clearLodPairUI(void);

static void renderWiredLateRead(void) {
    wchar_t st[160], tel[384];
    int en = (state.wl.flags & WL_FLAG_ENABLE) != 0;
    int arm = (state.wl.flags & WL_FLAG_ARMED) != 0;
    int lock = (state.wl.flags & WL_FLAG_LOCKED) != 0;
    if (!ui(620)) return;
    if (!online) {
        SetWindowTextW(ui(620), tr(L"Status: No device connected", L"状态：未连接设备"));
        SetWindowTextW(ui(621), tr(L"Enable Wired Late-Read", L"开启有线晚读"));
        SetWindowTextW(ui(624), tr(
            L"Connect the mouse via USB cable with R3.2/R3.3 wired late-read firmware.\r\n"
            L"Default is OFF on power-up (opt-in via 0B:86 op=0x13).",
            L"请用 USB 线直连已刷入 R3.2/R3.3 有线晚读固件的鼠标。\r\n"
            L"上电默认关闭（通过 0B:86 op=0x13 按需开启，不影响无线模式）。"));
        EnableWindow(ui(621), FALSE); EnableWindow(ui(622), FALSE); EnableWindow(ui(623), FALSE);
        return;
    }
    if (!state.wl.supported) {
        SetWindowTextW(ui(620), tr(L"Status: Firmware does not expose 0B:86 op=0x14", L"状态：当前固件不支持有线晚读（0B:86 op=0x14 无响应）"));
        SetWindowTextW(ui(621), tr(L"Enable Wired Late-Read", L"开启有线晚读"));
        SetWindowTextW(ui(624), tr(
            L"Requires Viper V3 Pro R3.3+ wired late-read firmware on USB wired mode (PID 0x00C0).",
            L"需要毒蝰 V3 Pro R3.3+ 有线晚读固件，且当前需处于有线直连模式（PID 0x00C0）。"));
        EnableWindow(ui(621), FALSE); EnableWindow(ui(622), FALSE); EnableWindow(ui(623), TRUE);
        return;
    }
    formatArray(st, tr(L"Status: %ls  |  ARM=%d  LOCK=%d  (flags=0x%02X)", L"状态：%ls  |  ARM=%d  LOCK=%d  (flags=0x%02X)"),
        en ? tr(L"ON", L"已开启") : tr(L"OFF", L"已关闭"), arm, lock, (unsigned)state.wl.flags);
    SetWindowTextW(ui(620), st);
    SetWindowTextW(ui(621), en ? tr(L"Disable Wired Late-Read", L"关闭有线晚读") : tr(L"Enable Wired Late-Read", L"开启有线晚读"));
    {
        unsigned long total = (unsigned long)state.wl.hitCnt + (unsigned long)state.wl.missCnt;
        double pct = total ? (100.0 * (double)state.wl.hitCnt / (double)total) : 0.0;
        formatArray(tel, tr(
            L"delay_us: %u us (range %u..%u us)\r\n"
            L"last_load_rel_us: %u us   last_wait_us: %u us\r\n"
            L"wait_us min/max: %u / %u us\r\n"
            L"on-time hits: %u   misses: %u   rate: %.2f%%\r\n"
            L"on_time_streak: %u",
            L"当前晚读延迟 (delay_us)：%u us（范围 %u..%u us）\r\n"
            L"最近装包相位 (load_rel)：%u us    最近等待 (wait)：%u us\r\n"
            L"等待极值 (min/max)：%u / %u us\r\n"
            L"准时命中 (hit)：%u    超时 (miss)：%u    准时率：%.2f%%\r\n"
            L"当前连续准时 (streak)：%u"),
            (unsigned)state.wl.delayUs, (unsigned)state.wl.minDelayUs, (unsigned)state.wl.maxDelayUs,
            (unsigned)state.wl.lastLoadRelUs, (unsigned)state.wl.lastWaitUs,
            (unsigned)state.wl.minWaitUs, (unsigned)state.wl.maxWaitUs,
            (unsigned)state.wl.hitCnt, (unsigned)state.wl.missCnt, pct,
            (unsigned)state.wl.onTimeStreak);
    }
    SetWindowTextW(ui(624), tel);
    EnableWindow(ui(621), TRUE); EnableWindow(ui(622), TRUE); EnableWindow(ui(623), TRUE);
}

static void render(void) {
    wchar_t s[160]; int i, j, selected = -1, n = state.pid == 0xc1 ? 7 : 4;
    int curActive = currentActiveStage(&state);
    rendering = 1;
    SendMessageW(ui(101), CB_RESETCONTENT, 0, 0);
    for (i = 0; i < deviceCount; i++) {
        item(101, deviceNames[i]);
        if (!_wcsicmp(selectedPath, devicePaths[i])) selected = i;
    }
    if (!deviceCount) { item(101, tr(L"No device connected", L"未连接设备")); selected = 0; }
    choose(101, selected);
    {
        wchar_t wm[48];
        formatSubtleWatermark(wm, sizeof(wm) / sizeof(wm[0]), zh, state.auth.verified);
        SetWindowTextW(ui(111), offline ? tr(L"qimosakuyu · Simulation",L"qimosakuyu · 模拟数据") : wm);
    }
    if (online) {
        if (state.fw[79])
            formatArray(s, L"%u.%u.%02u  •  %ls", state.fw[0], state.fw[1], state.fw[2],
                        state.pid == 0xc1 ? tr(L"Wireless", L"无线") : tr(L"Wired", L"有线"));
        else
            formatArray(s, L"%u.%u  •  %ls", state.fw[0], state.fw[1],
                        state.pid == 0xc1 ? tr(L"Wireless", L"无线") : tr(L"Wired", L"有线"));
    } else lstrcpyW(s, L"—");
    if (online) {
        const wchar_t *spdTag = usbSpeedTag(&state);
        if (spdTag) {
            int cur = lstrlenW(s), cap = (int)(sizeof(s) / sizeof(s[0]));
            if (cur < cap - 1) formatWide(s + cur, (size_t)(cap - cur), L"  •  %ls", spdTag);
        }
    }
    if (online && state.battery >= 0) {
        wchar_t detail[70];
        if (state.charge == 1)
            formatArray(detail, tr(L"  •  %d%% (Charging)", L"  •  %d%%（充电中）"), state.battery);
        else
            formatArray(detail, L"  •  %d%%", state.battery);
        {
            int cur = lstrlenW(s), cap = (int)(sizeof(s) / sizeof(s[0]));
            if (cur < cap - 1) lstrcpynW(s + cur, detail, cap - cur);
        }
    }
    if (state.pid == 0xc1 && (state.rxOK || state.rxSlots >= 0 || state.rxConn >= 0)) {
        wchar_t detail[128], rxv[24], slotTxt[48];
        if (state.rxOK) {
            if (state.rx[79]) formatArray(rxv, L"%u.%u.%02u", state.rx[0], state.rx[1], state.rx[2]);
            else formatArray(rxv, L"%u.%u", state.rx[0], state.rx[1]);
        } else {
            lstrcpyW(rxv, L"—");
        }
        if (state.rxSlots >= 0)
            formatArray(slotTxt, tr(L"Slots 0x%02X", L"双槽 0x%02X"), state.rxSlots);
        else if (state.rxConn >= 0)
            formatArray(slotTxt, tr(L"Conn 0x%02X", L"连接 0x%02X"), state.rxConn);
        else
            slotTxt[0] = 0;
        if (slotTxt[0] && state.rxSlotVerOK && (state.rxSlotVer[0] || state.rxSlotVer[1] || state.rxSlotVer[4] || state.rxSlotVer[5]))
            formatArray(detail, tr(L"%lsRx %ls (%ls S1:%u.%u S2:%u.%u)", L"%ls接收器 %ls (%ls 槽1:%u.%u 槽2:%u.%u)"),
                        online ? L"  •  " : L"", rxv, slotTxt,
                        state.rxSlotVer[0], state.rxSlotVer[1], state.rxSlotVer[4], state.rxSlotVer[5]);
        else if (slotTxt[0])
            formatArray(detail, tr(L"%lsRx %ls (%ls)", L"%ls接收器 %ls (%ls)"), online ? L"  •  " : L"", rxv, slotTxt);
        else
            formatArray(detail, tr(L"%lsRx %ls", L"%ls接收器 %ls"), online ? L"  •  " : L"", rxv);
        if (online) {
            int cur = lstrlenW(s), cap = (int)(sizeof(s) / sizeof(s[0]));
            if (cur < cap - 1) lstrcpynW(s + cur, detail, cap - cur);
        } else lstrcpynW(s, detail, (int)(sizeof(s) / sizeof(s[0])));
    }
    SetWindowTextW(ui(104), s);
    SendMessageW(ui(200), CB_RESETCONTENT, 0, 0);
    for (i = 0; i < n; i++) {
        /* Wired 0x00C0 supports 250 Hz per settings.c */
        formatArray(s, L"%d Hz", rateAll[i]);
        item(200, s);
        j = (int)SendMessageW(ui(200), CB_GETCOUNT, 0, 0) - 1;
        SendMessageW(ui(200), CB_SETITEMDATA, j, rateAll[i]);
        if (state.valid[0] && rateAll[i] == state.value[0]) choose(200, j);
    }
    for (i = 0; i < KEYS; i++) {
        int id = keyToId(i);
        EnableWindow(ui(id), online && state.valid[i]);
        if (!i) continue;
        if (i == 7 || i == 8 || i == 9) {
            if (state.valid[i]) integerText(id, state.value[i]);
            else SetWindowTextW(ui(id), L"");
        } else if (i == 10) {
            EnableWindow(ui(211), online && state.valid[i]);
            if (state.valid[i]) { setLodPairUI(state.value[i] >> 8, state.value[i] & 255); }
            else { clearLodPairUI(); }
        } else if (presetLimitForKey(i)) {
            choose(id, state.valid[i] ? (state.value[i] >= 0 ? state.value[i] : presetLimitForKey(i)) : -1);
        } else {
            choose(id, state.valid[i] ? state.value[i] : -1);
        }
    }
    if (online && state.valid[1] && choice(201) == 3) { EnableWindow(ui(210), 1); EnableWindow(ui(211), 1); }
    else { EnableWindow(ui(210), 0); EnableWindow(ui(211), 0); }
    pendingActive = curActive;
    EnableWindow(ui(215), online && state.stagesOK);
    setStageCount(state.stagesOK ? state.table[2] : 0);
    for (i = 0; i < 5; i++) {
        int enabled = online && state.stagesOK && i < state.table[2];
        EnableWindow(ui(300 + i), enabled);
        SendMessageW(ui(300 + i), BM_SETCHECK, enabled && curActive == i + 1, 0);
        for (j = 0; j < 2; j++) {
            int edit = 420 + 10 * j + i, slider = 400 + 10 * j + i;
            EnableWindow(ui(edit), enabled); EnableWindow(ui(slider), enabled);
            SendMessageW(ui(slider), WM_USER + 7, 0, 100);
            SendMessageW(ui(slider), WM_USER + 8, 1, 35000);
            if (online && state.stagesOK) {
                int v = i < state.table[2] ? stageValue(state.table, i, j) : factoryStageCpi(i);
                integerText(edit, v); SendMessageW(ui(slider), TBSETPOS, 1, v);
            } else SetWindowTextW(ui(edit), L"");
        }
    }
    {
        int m;
        for (m = 0; m < 4; m++) pendingThresh[m] = state.threshOK[m] ? state.thresh[m] : 0;
        memcpy(pendingCurve, state.customCurve, sizeof pendingCurve);
        if (!online) for (m = 0; m < CURVE_POINTS; m++) pendingCurve[m] = 1.0f;
        curveNodesFromTable(pendingCurve, pendingNodes);
    }
    maps();
    renderWiredLateRead();
    EnableWindow(ui(512), online); EnableWindow(ui(108), online); EnableWindow(ui(109), online);
    rendering = 0;
    syncCurveControlsForMode();
    inputsChanged();
}

static int lodComboValue(int id, int *v) {
    int sel = choice(id);
    if (sel < 0) return 0;
    *v = (int)SendMessageW(ui(id), CB_GETITEMDATA, sel, 0);
    return *v > 0;
}

static void fillLodLandCombo(int lift, int selLand) {
    int lv, idx, pick = -1;
    wchar_t buf[16];
    SendMessageW(ui(211), CB_RESETCONTENT, 0, 0);
    if (lift < 2 || lift > 26) return;
    if (selLand >= lift) selLand = lift - 1;
    if (selLand < 1) selLand = 1;
    for (lv = 1; lv < lift; lv++) {
        formatArray(buf, L"%d", lv);
        item(211, buf);
        idx = (int)SendMessageW(ui(211), CB_GETCOUNT, 0, 0) - 1;
        SendMessageW(ui(211), CB_SETITEMDATA, idx, lv);
        if (lv == selLand) pick = idx;
    }
    choose(211, pick);
}

static void setLodPairUI(int lift, int land) {
    int lv, idx, pick = -1;
    wchar_t buf[16];
    SendMessageW(ui(210), CB_RESETCONTENT, 0, 0);
    if (lift < 2 || lift > 26) {
        SendMessageW(ui(211), CB_RESETCONTENT, 0, 0);
        return;
    }
    for (lv = 2; lv <= 26; lv++) {
        formatArray(buf, L"%d", lv);
        item(210, buf);
        idx = (int)SendMessageW(ui(210), CB_GETCOUNT, 0, 0) - 1;
        SendMessageW(ui(210), CB_SETITEMDATA, idx, lv);
        if (lv == lift) pick = idx;
    }
    choose(210, pick);
    fillLodLandCombo(lift, land);
}

static void clearLodPairUI(void) {
    SendMessageW(ui(210), CB_RESETCONTENT, 0, 0);
    SendMessageW(ui(211), CB_RESETCONTENT, 0, 0);
}

static int valueFromUI(int k, int *v) {
    int n, land;
    if (k == 7) return number(207, -44, 44, v);
    if (k == 8) return number(208, 0, SLEEP_MAX_SECONDS, v);
    if (k == 9) return number(209, 5, 100, v);
    if (k == 10) {
        if (!lodComboValue(210, &n) || !lodComboValue(211, &land) || n < 2 || n > 26 || land < 1 || land >= n) return 0;
        *v = n * 256 + land; return 1;
    }
    n = choice(keyToId(k));
    if (n < 0) return 0;
    { int lim = presetLimitForKey(k); if (lim && n >= lim) return 0; }
    *v = k == 0 ? (int)SendMessageW(ui(200), CB_GETITEMDATA, n, 0) : n;
    return 1;
}

static int collectDraft(Job *dst, int inspect) {
    int k, j, v, cpiDiff = 0, curActive = currentActiveStage(&state);
    memset(dst, 0, sizeof *dst);
    dst->before = state;
    if (mapDirty && state.mapOK[0] && state.mapOK[1]) {
        dst->copyMap = 1; dst->layer = mapLayer; dst->targetRow = mapTarget; dst->sourceRow = mapDonor;
    }
    if (pendingCount < 0 || pendingCount > 5) return 0;
    memcpy(dst->desiredTable, state.table, 38);
    dst->desiredTable[2] = (unsigned char)pendingCount;
    for (k = 0; k < pendingCount; k++) {
        if (k >= state.table[2]) {
            dst->desiredTable[3 + 7 * k] = (unsigned char)(k + 1);
            putStage(dst->desiredTable, k, 2, factoryStageCpi(k));
        }
        if (stageDirty[k] || k >= state.table[2]) {
            for (j = 0; j < 2; j++) {
                if (!number(420 + 10 * j + k, 100, 35000, &v)) return 0;
                putStage(dst->desiredTable, k, j, v);
            }
        }
    }
    memset(dst->desiredTable + 3 + 7 * pendingCount, 0, 7 * (5 - pendingCount));
    {
        int clampedActive = pendingActive;
        if (pendingCount > 0) {
            if (clampedActive < 1) clampedActive = 1;
            if (clampedActive > pendingCount) clampedActive = pendingCount;
        }
        cpiDiff = (dst->desiredTable[2] != state.table[2]) ||
                  (memcmp(dst->desiredTable + 3, state.table + 3, 7 * pendingCount) != 0);
        if (cpiDiff) {
            dst->desiredTable[1] = (unsigned char)clampedActive;
            dst->stagesChanged = 1;
            dst->activeOnly = 0;
        } else if (activeDirty && clampedActive != curActive) {
            dst->desiredTable[1] = (unsigned char)clampedActive;
            dst->stagesChanged = 1;
            dst->activeOnly = 1;
        } else if (pendingCount > 0) {
            /* Keep snapshot active stage valid for profile export even when unchanged. */
            dst->desiredTable[1] = (unsigned char)clampedActive;
        }
    }

    /* Record known sensor-hook targets only when hook is confirmed active. */
    for (k = 0; k < KEYS; k++) {
        if (needsSensorHook(k) && state.hook == 1 && state.valid[k] && state.value[k] >= 0) {
            dst->hasTarget[k] = 1;
            dst->wantTarget[k] = state.value[k];
        }
    }

    for (k = 0; k < KEYS; k++) {
        int rateNeedsPersist = (k == 0 && state.pid == 0xc1 && state.valid[0] &&
                                ratePersistPending && (!state.rateStoredOK || state.rateStored != ratePersistTarget));
        if (!marks[k] && !rateNeedsPersist) continue;
        if (needsSensorHook(k) && (state.hook != 1 || !state.valid[k])) continue;
        if (k == 10 && choice(201) != 3) continue;
        {
            int lim = presetLimitForKey(k);
            /* Custom/Unlisted placeholder is read-only; do not block other edits or export. */
            if (lim && choice(keyToId(k)) >= lim) continue;
        }
        if (k == 0 && !marks[0] && rateNeedsPersist) {
            v = ratePersistTarget;
        } else if (!valueFromUI(k, &v)) return 0;
        dst->desired[k] = v;
        dst->hasTarget[k] = 1;
        dst->wantTarget[k] = v;
        dst->changed[k] = state.valid[k] && (v != state.value[k] || rateNeedsPersist);
        if (k == 1 && v == 3) dst->changed[k] = 0;
        if (k == 10 && choice(201) == 3)
            dst->changed[k] = !state.valid[k] || v != state.value[k] || state.value[1] != 3;
    }
    {
        int m = currentCurveMode(), tv, localTh[4];
        memcpy(localTh,pendingThresh,sizeof localTh);
        if (online && m>=0 && m<4 && state.threshOK[m] && threshDirty[m]) {
            if (!number(218, 0, CURVE_MAX_THRESHOLD, &tv)) return 0;
            localTh[m] = tv;
            if (!inspect) pendingThresh[m] = tv;
        }
        for (m = 0; m < 4; m++) {
            if (threshDirty[m] && state.threshOK[m] && localTh[m] != state.thresh[m]) {
                dst->threshChanged[m] = 1;
                dst->desiredThresh[m] = localTh[m];
            }
        }
        if (curveDirty && state.customCurveOK) {
            dst->curveChanged = 1;
            memcpy(dst->desiredCurve, pendingCurve, sizeof dst->desiredCurve);
        }
    }
    return 1;
}

static int collectInto(Job *dst) { return collectDraft(dst,0); }
static int collect(void) { return collectInto(&job); }

#include "curve.c"
#include "diagnostics.c"
#include "window.c"
