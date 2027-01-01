#include <stddef.h>
#include <tlhelp32.h>
#define V3_ONLY 1
#define SUITE_PRODUCT 2
#include "edition.h"
#define SUITE_EXT L"v3p"
#include "review.h"
#include "profile.c"
#include "history.h"

typedef struct {
    DWORD dbch_size;
    DWORD dbch_devicetype;
    DWORD dbch_reserved;
} RAZER_DEV_BROADCAST_HDR;

typedef struct {
    DWORD dbcc_size;
    DWORD dbcc_devicetype;
    DWORD dbcc_reserved;
    GUID dbcc_classguid;
    wchar_t dbcc_name[1];
} RAZER_DEV_BROADCAST_DEVICEINTERFACE_W;

static const GUID RAZER_GUID_HID = {0x4D1E55B2, 0xF16F, 0x11CF, {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};
static const GUID RAZER_GUID_USB = {0xA5DCBF10, 0x6530, 0x11D2, {0x90, 0x1F, 0x00, 0xC0, 0x4F, 0xB9, 0x51, 0xED}};
static HDEVNOTIFY devNotifyHid = NULL, devNotifyUsb = NULL;
static int synapseWarnAccepted = 0;
static int lastWirelessNoReply = 0, hotplugFastPending = 0, hotplugScanActive = 0;

static int isRazerDeviceInterfaceNameN(const wchar_t *name, size_t maxChars) {
    size_t i;
    if (!name || maxChars < 8 || !name[0]) return 0;
    for (i = 0; i < maxChars && name[i]; ++i) {
        if (i + 8 <= maxChars &&
            (name[i] == L'V' || name[i] == L'v') && (name[i + 1] == L'I' || name[i + 1] == L'i') &&
            (name[i + 2] == L'D' || name[i + 2] == L'd') && name[i + 3] == L'_' &&
            name[i + 4] == L'1' && name[i + 5] == L'5' && name[i + 6] == L'3' && name[i + 7] == L'2')
            return 1;
        if (i + 12 <= maxChars &&
            (name[i] == L'V' || name[i] == L'v') && (name[i + 1] == L'I' || name[i + 1] == L'i') &&
            (name[i + 2] == L'D' || name[i + 2] == L'd') && name[i + 3] == L'&' &&
            name[i + 4] == L'0' && name[i + 5] == L'0' && name[i + 6] == L'0' && name[i + 7] == L'2' &&
            name[i + 8] == L'1' && name[i + 9] == L'5' && name[i + 10] == L'3' && name[i + 11] == L'2')
            return 1;
    }
    return 0;
}

static int isRazerConflictProcessTier(const wchar_t *exeName) {
    static const wchar_t *const primaryProcs[] = {
        L"RazerAppEngine.exe",
        L"Razer Synapse 3.exe",
        L"Razer Synapse Service.exe",
        L"Razer Synapse Service Process.exe",
        L"RzSynapse.exe",
        L"razer_elevation_service.exe",
        L"RzActionSvc.exe"
    };
    static const wchar_t *const companionProcs[] = {
        L"Razer Central.exe",
        L"RazerCentralService.exe",
        L"GameManagerService.exe",
        L"GameManagerService3.exe",
        L"RzSDKServer.exe",
        L"RzChromaStreamServer.exe"
    };
    const wchar_t *base, *s;
    size_t i;
    if (!exeName || !exeName[0]) return 0;
    base = exeName;
    for (s = exeName; *s; ++s)
        if (*s == L'\\' || *s == L'/') base = s + 1;
    for (i = 0; i < sizeof(primaryProcs) / sizeof(primaryProcs[0]); ++i)
        if (_wcsicmp(base, primaryProcs[i]) == 0) return 2;
    for (i = 0; i < sizeof(companionProcs) / sizeof(companionProcs[0]); ++i)
        if (_wcsicmp(base, companionProcs[i]) == 0) return 1;
    return 0;
}

static int isRazerConflictProcessName(const wchar_t *exeName) {
    return isRazerConflictProcessTier(exeName) > 0;
}

static int shouldConfirmSynapseWrite(const wchar_t *procName, int tier, int accepted) {
    return procName && procName[0] && tier >= 2 && !accepted;
}

static int refreshSynapseConflict(void) {
    HANDLE snap;
    PROCESSENTRY32W pe;
    int bestTier = 0;
    wchar_t bestName[80];
    if (offline) return synapseConflictTier;
    bestName[0] = 0;
    synapseConflictProc[0] = 0;
    synapseConflictTier = 0;
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            int tier = isRazerConflictProcessTier(pe.szExeFile);
            if (tier > bestTier) {
                bestTier = tier;
                lstrcpynW(bestName, pe.szExeFile, (int)(sizeof(bestName) / sizeof(bestName[0])));
                if (bestTier >= 2) break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    if (bestTier > 0) {
        lstrcpynW(synapseConflictProc, bestName, (int)(sizeof(synapseConflictProc) / sizeof(synapseConflictProc[0])));
        synapseConflictTier = bestTier;
    }
    if (bestTier < 2) synapseWarnAccepted = 0;
    return synapseConflictTier;
}

static void registerRazerDeviceNotifications(HWND w) {
    RAZER_DEV_BROADCAST_DEVICEINTERFACE_W flt;
    memset(&flt, 0, sizeof(flt));
    flt.dbcc_size = sizeof(flt);
    flt.dbcc_devicetype = 5;
    flt.dbcc_classguid = RAZER_GUID_HID;
    devNotifyHid = RegisterDeviceNotificationW(w, &flt, 0);
    flt.dbcc_classguid = RAZER_GUID_USB;
    devNotifyUsb = RegisterDeviceNotificationW(w, &flt, 0);
}

static void unregisterRazerDeviceNotifications(void) {
    if (devNotifyHid) { UnregisterDeviceNotification(devNotifyHid); devNotifyHid = NULL; }
    if (devNotifyUsb) { UnregisterDeviceNotification(devNotifyUsb); devNotifyUsb = NULL; }
}

static HANDLE acquireSingleInstanceMutex(const wchar_t *name, int *alreadyRunning) {
    HANDLE h;
    DWORD err;
    if (alreadyRunning) *alreadyRunning = 0;
    SetLastError(0);
    h = CreateMutexW(NULL, FALSE, name);
    err = GetLastError();
    if (((h && err == ERROR_ALREADY_EXISTS) || (!h && err == ERROR_ACCESS_DENIED)) && alreadyRunning)
        *alreadyRunning = 1;
    return h;
}

static void activateExistingInstance(void) {
    int attempt;
    HWND existing = NULL;
    typedef BOOL (WINAPI *QueryFullNameFn)(HANDLE, DWORD, LPWSTR, PDWORD);
    QueryFullNameFn queryName = NULL;
    FARPROC qp = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "QueryFullProcessImageNameW");
    if (qp) memcpy(&queryName, &qp, sizeof(queryName));
    for (attempt = 0; attempt < 10; ++attempt) {
        existing = FindWindowW(L"ViperOP1Config", NULL);
        if (existing) break;
        Sleep(25);
    }
    if (!existing) return;
    if (queryName) {
        DWORD pid = 0;
        wchar_t selfPath[512], targetPath[512];
        DWORD selfLen = GetModuleFileNameW(NULL, selfPath, 512);
        GetWindowThreadProcessId(existing, &pid);
        if (pid && selfLen > 0 && selfLen < 512) {
            HANDLE proc = OpenProcess(0x1000, FALSE, pid);
            if (proc) {
                DWORD tLen = 512;
                int same = queryName(proc, 0, targetPath, &tLen) && _wcsicmp(selfPath, targetPath) == 0;
                CloseHandle(proc);
                if (!same) return;
            } else if (GetLastError() != ERROR_ACCESS_DENIED) {
                return;
            }
        }
    }
    ShowWindow(existing, SW_SHOW);
    if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
    SetForegroundWindow(existing);
}

typedef struct {
    int active;
    wchar_t devicePath[512];
    int hasStageDraft, keepActive, keepCount, keepActiveDirty;
    int keepStageDirty[5];
    wchar_t stageEdits[10][32];
    int keepMarks[KEYS];
    int keyVal[KEYS];
    wchar_t editText[5][32];
    int hasMapDraft, keepMapLayer;
    unsigned char keepMapTargetId, keepMapDonorId;
    int keepThreshDirty[4], keepThresh[4];
    int hasCurveDraft;
    float keepCurve[CURVE_POINTS];
} SavedDraft;

static SavedDraft savedDraft;

static int retainDormantDraftFields(const SavedDraft *prev, const Snapshot *snap) {
    int i, any = 0;
    if (!savedDraft.hasStageDraft && prev->hasStageDraft && !snap->stagesOK) {
        savedDraft.hasStageDraft = 1;
        savedDraft.keepActive = prev->keepActive;
        savedDraft.keepCount = prev->keepCount;
        savedDraft.keepActiveDirty = prev->keepActiveDirty;
        memcpy(savedDraft.keepStageDirty, prev->keepStageDirty, sizeof savedDraft.keepStageDirty);
        memcpy(savedDraft.stageEdits, prev->stageEdits, sizeof savedDraft.stageEdits);
        any = 1;
    }
    for (i = 0; i < KEYS; i++) {
        if (!savedDraft.keepMarks[i] && prev->keepMarks[i] && needsSensorHook(i) &&
            (snap->hook != 1 || !snap->valid[i])) {
            savedDraft.keepMarks[i] = 1;
            savedDraft.keyVal[i] = prev->keyVal[i];
            any = 1;
        }
    }
    for (i = 0; i < 4; i++) {
        if (!savedDraft.keepThreshDirty[i] && prev->keepThreshDirty[i] && !snap->threshOK[i]) {
            savedDraft.keepThreshDirty[i] = 1;
            savedDraft.keepThresh[i] = prev->keepThresh[i];
            any = 1;
        }
    }
    if (!savedDraft.hasCurveDraft && prev->hasCurveDraft && !snap->customCurveOK) {
        savedDraft.hasCurveDraft = 1;
        memcpy(savedDraft.keepCurve, prev->keepCurve, sizeof savedDraft.keepCurve);
        any = 1;
    }
    if (!savedDraft.hasMapDraft && prev->hasMapDraft && (!snap->mapOK[0] || !snap->mapOK[1])) {
        savedDraft.hasMapDraft = 1;
        savedDraft.keepMapLayer = prev->keepMapLayer;
        savedDraft.keepMapTargetId = prev->keepMapTargetId;
        savedDraft.keepMapDonorId = prev->keepMapDonorId;
        any = 1;
    }
    return any;
}

static void reconcileSavedDraftAfterImport(void) {
    SavedDraft prev = savedDraft;
    if (!prev.active || wcscmp(prev.devicePath, selectedPath) != 0) return;
    memset(&savedDraft, 0, sizeof savedDraft);
    lstrcpynW(savedDraft.devicePath, selectedPath, 512);
    savedDraft.active = retainDormantDraftFields(&prev, &state);
}

static void prepareReconnectDraftJob(Job *j) {
    if (savedDraft.active && savedDraft.hasMapDraft && savedDraft.devicePath[0]) {
        j->needReadMapping = 1;
        lstrcpynW(j->draftPath, savedDraft.devicePath, 512);
    }
}

static int awaitingChange(void) {
    int i;
    if (activeDirty || mapDirty || curveDirty || pendingCount != state.table[2]) return 1;
    for (i = 0; i < 4; i++) if (threshDirty[i]) return 1;
    for (i = 0; i < KEYS; i++) if (marks[i]) return 1;
    for (i = 0; i < 5; i++) if (stageDirty[i]) return 1;
    return 0;
}

static int rebuilding = 0;

static void rebuild(void) {
    if (rebuilding) return;
    rebuilding = 1;
    registerCurveCanvas();
    rendering = 1; buildLayout(root, zh); options(); render(); showPage(page);
    rebuilding = 0;
}

static void fakeDevice(void) {
    int k;
    int demoValues[KEYS] = {1000, 1, 4, 0, 1, 0, 0, 0, 300, 10, 0x0603, 0, 0, 1, 1, 1, 0};
    unsigned char sample[] = {1, 15, 9};
    memcpy(state.fw, sample, 3); state.fw[79] = 1;
    state.battery = 100; state.charge = 1; state.rxConn = 1; state.rxSlots = 1;
    for (k = 0; k < 4; k++) { state.threshOK[k] = 1; state.thresh[k] = k == 2 ? 10 : 0; }
    state.customCurveOK = 1;
    for (k = 0; k < CURVE_POINTS; k++) state.customCurve[k] = 1.0f;
    state.rxOK = 1; state.rx[0] = 1; state.rx[1] = 14; state.rx[2] = 0; state.rx[79] = 1;
    state.rxSlotVerOK = 1; state.rxSlotVer[0] = 1; state.rxSlotVer[1] = 15; state.rxSlotVer[2] = 9;
    state.pid = 0xc1; state.hook = 1; state.stagesOK = state.fwOK = online = 1;
    state.usbSpeed = USB_SPEED_HIGH;
    state.activeStage = 2; state.activeStageOK = 1;
    state.rateStored = 1000; state.rateStoredOK = 1;
    state.table[0] = 1; state.table[1] = 2; state.table[2] = 5;
    for (k = 0; k < 5; k++) {
        state.table[3 + 7 * k] = (unsigned char)(k + 1);
        putStage(state.table, k, 0, 400 << k);
        putStage(state.table, k, 1, 400 << k);
        putStage(state.table, k, 2, factoryStageCpi(k));
    }
    for (k = 0; k < KEYS; k++) { state.valid[k] = 1; state.value[k] = demoValues[k]; }
    deviceCount = 1;
    lstrcpyW(deviceNames[0], L"Viper V3 Pro  •  Preview");
    lstrcpyW(devicePaths[0], L"preview");
    lstrcpyW(selectedPath, L"preview");
    for (k = 0; k < 8; k++) { state.ids[0][k] = state.ids[1][k] = (unsigned char)(k + 1); state.records[1][k][0] = (unsigned char)(k % 3 == 0); }
    state.mapOK[0] = state.mapOK[1] = 1;
    state.auth.verified = 1; state.auth.protoVer = 1; state.auth.modelId = 0x33;
}

static const wchar_t *connectionStatus(int wirelessNoReply) {
    if (online) {
        if (isUsbSpeedDegraded(&state))
            return tr(L"USB 1.1 Full-Speed detected on 8K dongle (max 1000 Hz). Replug into a rear motherboard USB port.",
                      L"8K 接收器当前处于 USB 1.1 降速模式（最高仅支持 1000 Hz），请改插主板背面原生 USB 口重插。");
        if (state.hook == 0)
            return tr(L"Stock-compatible mode. Native settings available; sensor extension unavailable.",
                      L"原厂兼容模式：原生设置可用，高级寄存器项已停用。");
        if (state.hook < 0)
            return tr(L"Native settings available. Sensor extension unconfirmed; refresh to retry.",
                      L"原生设置可用。高级传感器扩展未确认，可刷新重试。");
        return tr(L"Device settings read.", L"已读取设备设置。");
    }
    if (wirelessNoReply)
        return tr(L"Wireless receiver detected. Mouse may be asleep. Move it, then refresh.",
                  L"检测到无线接收器，鼠标可能正在休眠。请晃动鼠标后点刷新。");
    if (deviceCount > 1) return tr(L"Select the device to configure.", L"请选择要配置的设备。");
    return tr(L"Waiting for device. Reconnect or refresh.", L"等待设备。可重新连接或刷新。");
}

static void setConnectionStatus(int wirelessNoReply) {
    lastWirelessNoReply = wirelessNoReply;
    if (!offline) refreshSynapseConflict();
    status(connectionStatus(wirelessNoReply));
}

static int confirmSynapseWriteSafe(void) {
    wchar_t msg[320];
    int choiceBtn, hadChange;
    if (offline) return 1;
    if (dialogOpen || busy || closing) return 0;
    refreshSynapseConflict();
    if (!shouldConfirmSynapseWrite(synapseConflictProc, synapseConflictTier, synapseWarnAccepted)) return 1;
    formatArray(msg, tr(L"Razer background process (%ls) is currently running.\n\nWriting settings while Razer Synapse is active can cause HID contention or partial writes. Exit Razer Synapse first, or click Yes to continue (muted until Synapse exits or device changes).",
                        L"检测到雷云后台进程（%ls）正在运行。\n\n与雷云并发写入可能导致 HID 通道抢占或写入不完整。建议先退出雷云，或点击“是”继续（在雷云退出或切换设备前不再重复提示）。"),
                synapseConflictProc);
    dialogOpen = 1;
    choiceBtn = MessageBoxW(root, msg, L"ViperConfig", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
    hadChange = changePending;
    dialogOpen = 0;
    if (closing) { DestroyWindow(root); return 0; }
    flushPendingDeviceChange();
    if (choiceBtn == IDYES) {
        if (busy || !IsWindow(root)) return 0;
        if (hadChange) {
            status(tr(L"Device changed during confirmation. Refresh before applying.",
                      L"确认期间设备状态已变化，请先刷新后再应用。"));
            return 0;
        }
        synapseWarnAccepted = 1;
        return 1;
    }
    setConnectionStatus(lastWirelessNoReply);
    return 0;
}

static void retainDormantSensorDrafts(const Job *doneJob) {
    SavedDraft prev = savedDraft;
    if (!prev.active || !doneJob || wcscmp(prev.devicePath, selectedPath) != 0) {
        savedDraft.active = 0;
        return;
    }
    memset(&savedDraft, 0, sizeof savedDraft);
    lstrcpynW(savedDraft.devicePath, selectedPath, 512);
    savedDraft.active = retainDormantDraftFields(&prev, &doneJob->before);
}

static void captureUnconfirmedDraft(const Job *doneJob) {
    SavedDraft prev = savedDraft;
    int keepPrev = prev.active && wcscmp(prev.devicePath, selectedPath) == 0;
    int i, any = 0;
    int editIDs[3] = {207, 208, 209};
    memset(&savedDraft, 0, sizeof savedDraft);
    lstrcpynW(savedDraft.devicePath, selectedPath, 512);

    if (doneJob->stagesChanged && !doneJob->stagesSucceeded) {
        savedDraft.hasStageDraft = 1;
        savedDraft.keepActive = pendingActive;
        savedDraft.keepCount = pendingCount;
        savedDraft.keepActiveDirty = activeDirty;
        memcpy(savedDraft.keepStageDirty, stageDirty, sizeof stageDirty);
        for (i = 0; i < 5; i++) {
            GetWindowTextW(ui(420 + i), savedDraft.stageEdits[i], 32);
            GetWindowTextW(ui(430 + i), savedDraft.stageEdits[5 + i], 32);
        }
        any = 1;
    }
    for (i = 0; i < 3; i++) GetWindowTextW(ui(editIDs[i]), savedDraft.editText[i], 32);
    for (i = 0; i < KEYS; i++) {
        int driftedSensor = doneJob->before.hook == 1 && doneJob->modeChanged && needsSensorHook(i) &&
                            doneJob->hasTarget[i] &&
                            (state.hook != 1 || !state.valid[i] || state.value[i] != doneJob->wantTarget[i]);
        int activeMark = marks[i] && (i != 10 || choice(201) == 3);
        if ((activeMark && !doneJob->succeeded[i]) || driftedSensor) {
            savedDraft.keepMarks[i] = 1;
            if (driftedSensor && !activeMark) {
                savedDraft.keyVal[i] = doneJob->wantTarget[i];
            } else if (i == 0) {
                int sel = choice(200);
                savedDraft.keyVal[i] = sel >= 0 ? (int)SendMessageW(ui(200), CB_GETITEMDATA, sel, 0) : -1;
            } else if (i == 10) {
                int pair = 0;
                savedDraft.keyVal[i] = valueFromUI(10, &pair) ? pair : -1;
            } else if (i != 7 && i != 8 && i != 9) {
                savedDraft.keyVal[i] = choice(keyToId(i));
            }
            any = 1;
        }
    }
    for (i = 0; i < 4; i++) {
        if (threshDirty[i] && !doneJob->threshSucceeded[i]) {
            savedDraft.keepThreshDirty[i] = 1;
            savedDraft.keepThresh[i] = pendingThresh[i];
            any = 1;
        }
    }
    if (curveDirty && !doneJob->curveSucceeded) {
        savedDraft.hasCurveDraft = 1;
        memcpy(savedDraft.keepCurve, pendingCurve, sizeof pendingCurve);
        any = 1;
    }
    if (doneJob->copyMap && !doneJob->mapSucceeded) {
        int l = doneJob->layer;
        savedDraft.hasMapDraft = 1;
        savedDraft.keepMapLayer = l;
        savedDraft.keepMapTargetId = doneJob->before.ids[l][doneJob->targetRow];
        savedDraft.keepMapDonorId = doneJob->before.ids[l][doneJob->sourceRow];
        any = 1;
    }
    if (keepPrev) any |= retainDormantDraftFields(&prev, &doneJob->before);
    savedDraft.active = any;
}

static void applySavedMapSelection(int l) {
    int tRow = -1, dRow = -1, j;
    for (j = 0; j < 8; j++) {
        if (state.ids[l][j] == savedDraft.keepMapTargetId) tRow = j;
        if (state.ids[l][j] == savedDraft.keepMapDonorId) dRow = j;
    }
    if (tRow >= 0 && dRow >= 0 && tRow != dRow) {
        SendMessageW(ui(511), LB_SETCURSEL, tRow, 0);
        choose(513, dRow);
        mapLayer = l;
        mapTarget = tRow;
        mapDonor = dRow;
        mapDirty = 1;
    }
}

static void restoreMapDraftOnly(void) {
    int l;
    if (!savedDraft.active || !savedDraft.hasMapDraft ||
        wcscmp(savedDraft.devicePath, selectedPath) != 0) return;
    l = savedDraft.keepMapLayer;
    if (l < 0 || l > 1 || !state.mapOK[0] || !state.mapOK[1]) return;
    rendering = 1;
    choose(510, l);
    maps();
    applySavedMapSelection(l);
    rendering = 0;
    inputsChanged();
}

static void restoreSavedDraftIfMatching(void) {
    int i;
    if (!savedDraft.active || wcscmp(savedDraft.devicePath, selectedPath) != 0) return;
    rendering = 1;
    if (savedDraft.hasStageDraft && state.stagesOK) {
        pendingActive = savedDraft.keepActive;
        setStageCount(savedDraft.keepCount);
        activeDirty = savedDraft.keepActiveDirty;
        for (i = 0; i < 5; i++) {
            stageDirty[i] = savedDraft.keepStageDirty[i];
            if (stageDirty[i] || i >= state.table[2]) {
                int v;
                SetWindowTextW(ui(420 + i), savedDraft.stageEdits[i]);
                SetWindowTextW(ui(430 + i), savedDraft.stageEdits[5 + i]);
                if (number(420 + i, 100, 35000, &v)) SendMessageW(ui(400 + i), TBSETPOS, 1, v);
                if (number(430 + i, 100, 35000, &v)) SendMessageW(ui(410 + i), TBSETPOS, 1, v);
            }
        }
    }
    for (i = 0; i < KEYS; i++) {
        if (!savedDraft.keepMarks[i]) continue;
        /* Keep unavailable sensor-hook drafts dormant in savedDraft; do not mark or apply them. */
        if (needsSensorHook(i) && (state.hook != 1 || !state.valid[i])) continue;
        marks[i] = 1;
        if (i == 7 || i == 8 || i == 9) SetWindowTextW(ui(keyToId(i)), savedDraft.editText[i - 7]);
        else if (i == 10) {
            choose(201, 3); marks[1] = 1;
            if (savedDraft.keyVal[10] > 0) setLodPairUI(savedDraft.keyVal[10] >> 8, savedDraft.keyVal[10] & 255);
            else setLodPairUI(2, 1);
        }
        else if (i == 0) {
            if (savedDraft.keyVal[0] > 0) selectValue(0, savedDraft.keyVal[0], 1);
        } else if (savedDraft.keyVal[i] >= 0) {
            choose(keyToId(i), savedDraft.keyVal[i]);
        }
    }
    if (savedDraft.hasMapDraft) {
        int l = savedDraft.keepMapLayer;
        choose(510, l);
        maps();
        if (state.mapOK[0] && state.mapOK[1]) applySavedMapSelection(l);
    }
    for (i = 0; i < 4; i++) {
        if (savedDraft.keepThreshDirty[i] && state.threshOK[i]) {
            threshDirty[i] = 1;
            pendingThresh[i] = savedDraft.keepThresh[i];
        }
    }
    if (savedDraft.hasCurveDraft && state.customCurveOK) {
        curveDirty = 1;
        memcpy(pendingCurve, savedDraft.keepCurve, sizeof pendingCurve);
        curveNodesFromTable(pendingCurve, pendingNodes);
    }
    EnableWindow(ui(210), online && choice(201) == 3);
    EnableWindow(ui(211), online && choice(201) == 3);
    rendering = 0;
    syncCurveControlsForMode();
    inputsChanged();
}

static void syncRatePersistState(const Job *doneJob, int sameDevice) {
    if (!sameDevice || (state.pid != 0 && state.pid != 0xc1)) {
        ratePersistPending = 0;
        ratePersistTarget = 0;
        return;
    }
    if (doneJob && doneJob->action == APPLY_CONFIG && doneJob->changed[0]) {
        if (doneJob->succeeded[0]) {
            ratePersistPending = 0;
            ratePersistTarget = 0;
        } else {
            ratePersistPending = 1;
            ratePersistTarget = doneJob->desired[0];
        }
    }
    if (ratePersistPending && state.pid == 0xc1 && state.rateStoredOK && state.rateStored == ratePersistTarget) {
        ratePersistPending = 0;
        ratePersistTarget = 0;
    }
}

static int verifyFinalApplySnapshot(Job *doneJob) {
    int k, m, mismatch = 0;
    if (!state.fwOK) {
        /* Device disconnected before final readback: treat all submitted items as unconfirmed. */
        doneJob->stagesSucceeded = 0;
        for (k = 0; k < KEYS; k++) doneJob->succeeded[k] = 0;
        for (m = 0; m < 4; m++) doneJob->threshSucceeded[m] = 0;
        doneJob->curveSucceeded = 0;
        doneJob->mapSucceeded = 0;
        doneJob->applied = 0;
        return 0;
    }
    if (doneJob->stagesChanged && doneJob->stagesSucceeded) {
        int ok = stageConfirmed(&state, doneJob);
        if (!ok) {
            doneJob->stagesSucceeded = 0;
            if (doneJob->applied > 0) doneJob->applied--;
            mismatch = 1;
        }
    }
    for (k = 0; k < KEYS; k++) {
        if (doneJob->changed[k] && doneJob->succeeded[k]) {
            int ok = state.valid[k] && state.value[k] == doneJob->desired[k];
            if (k == 0 && state.pid == 0xc1 &&
                (!state.rateStoredOK || state.rateStored != doneJob->desired[0]))
                ok = 0;
            if (k == 10 && (!state.valid[1] || state.value[1] != 3))
                ok = 0;
            if (!ok) {
                doneJob->succeeded[k] = 0;
                if (doneJob->applied > 0) doneJob->applied--;
                mismatch = 1;
            }
        }
        if (doneJob->before.hook == 1 && doneJob->modeChanged && needsSensorHook(k) && doneJob->hasTarget[k]) {
            if (state.hook != 1 || !state.valid[k] || state.value[k] != doneJob->wantTarget[k])
                mismatch = 1;
        }
    }
    for (m = 0; m < 4; m++) {
        if (doneJob->threshChanged[m] && doneJob->threshSucceeded[m]) {
            if (!state.threshOK[m] || state.thresh[m] != doneJob->desiredThresh[m]) {
                doneJob->threshSucceeded[m] = 0;
                if (doneJob->applied > 0) doneJob->applied--;
                mismatch = 1;
            }
        }
    }
    if (doneJob->curveChanged && doneJob->curveSucceeded) {
        if (!state.customCurveOK || memcmp(state.customCurve, doneJob->desiredCurve, sizeof state.customCurve) != 0) {
            doneJob->curveSucceeded = 0;
            if (doneJob->applied > 0) doneJob->applied--;
            mismatch = 1;
        }
    }
    if (doneJob->copyMap && doneJob->mapSucceeded) {
        int l = doneJob->layer, other = 1 - l, ok = 0;
        if (l >= 0 && l <= 1 && state.mapOK[0] && state.mapOK[1] &&
            doneJob->targetRow >= 0 && doneJob->targetRow < 8 &&
            doneJob->sourceRow >= 0 && doneJob->sourceRow < 8) {
            unsigned char tid = doneJob->before.ids[l][doneJob->targetRow];
            int curT = -1, curO = -1, prevO = -1, j;
            for (j = 0; j < 8; j++) {
                if (state.ids[l][j] == tid) curT = j;
                if (state.ids[other][j] == tid) curO = j;
                if (doneJob->before.ids[other][j] == tid) prevO = j;
            }
            if (curT >= 0 && curO >= 0 && prevO >= 0 &&
                memcmp(state.records[l][curT], doneJob->before.records[l][doneJob->sourceRow], 7) == 0 &&
                memcmp(state.records[other][curO], doneJob->before.records[other][prevO], 7) == 0) {
                ok = 1;
            }
        }
        if (!ok) {
            doneJob->mapSucceeded = 0;
            if (doneJob->applied > 0) doneJob->applied--;
            mismatch = 1;
        }
    }
    return !mismatch;
}

static void done(void) {
    wchar_t msg[192], prevPath[512];
    enum Action action = job.action;
    int sameDevice;
    lstrcpynW(prevPath, selectedPath, 512);
    KillTimer(root, TIMER_WATCH);
    busy = 0; EnableWindow(root, TRUE);
    if (closing) { DestroyWindow(root); return; }
    if (action == SCAN || action == OPEN_DEVICE) {
        deviceCount = job.count;
        if (job.selected >= 0) lstrcpynW(selectedPath, devicePaths[job.selected], 512);
        else lstrcpynW(selectedPath, job.wanted, 512);
    }
    sameDevice = (prevPath[0] && wcscmp(prevPath, selectedPath) == 0);
    state = job.after; online = state.fwOK;
    if (action == MAPPING) {
        syncRatePersistState(&job, sameDevice);
        maps();
        restoreMapDraftOnly();
        status(state.mapOK[0] && state.mapOK[1]
            ? tr(L"Both layers read.", L"两层映射已读回。")
            : tr(L"Layer read incomplete.", L"按键层读取不完整。"));
    } else if (action == WL_TOGGLE || action == WL_RESET || action == WL_REFRESH) {
        renderWiredLateRead();
        if (action == WL_TOGGLE)
            status(job.applied
                ? (job.wlEnable ? tr(L"Wired late-read enabled.", L"已开启有线晚读。") : tr(L"Wired late-read disabled.", L"已关闭有线晚读。"))
                : tr(L"Wired late-read toggle failed.", L"切换有线晚读失败。"));
        else if (action == WL_RESET)
            status(job.applied ? tr(L"Wired late-read counters reset.", L"有线晚读计数已重置。") : tr(L"Reset counters failed.", L"重置计数失败。"));
        else
            status(job.applied ? tr(L"Wired late-read telemetry refreshed.", L"有线晚读遥测已刷新。") : tr(L"Telemetry refresh failed.", L"刷新遥测失败。"));
    } else if (action == APPLY_CONFIG) {
        int rollbackWarn = lastPresetRollbackFailed() || lastLodRollbackFailed() || lastCurveRestoreFailed();
        int finalVerified = verifyFinalApplySnapshot(&job);
        clearPresetRollbackFailed();
        clearLodRollbackFailed();
        clearCurveRestoreFailed();
        syncRatePersistState(&job, 1);
        if (!job.failed && finalVerified && state.fwOK && !ratePersistPending) {
            retainDormantSensorDrafts(&job);
            clearChanges(); render();
            if (savedDraft.active) restoreSavedDraftIfMatching();
            formatArray(msg, tr(L"%d settings confirmed.", L"已回读确认 %d 项。"), job.applied);
        } else {
            captureUnconfirmedDraft(&job);
            clearChanges(); render();
            restoreSavedDraftIfMatching();
            if (!state.fwOK && rollbackWarn)
                formatArray(msg, tr(L"Device disconnected and partial register rollback unconfirmed; unconfirmed edits kept.",
                                    L"最终读回前设备断开，且部分寄存器回滚未确认；未确认编辑已保留。"));
            else if (!state.fwOK)
                formatArray(msg, tr(L"Device disconnected before final readback; unconfirmed edits kept.",
                                    L"最终读回前设备断开，未确认的编辑已保留。"));
            else if (rollbackWarn)
                formatArray(msg, tr(L"%d confirmed. Partial register rollback unconfirmed; refresh to verify.",
                                    L"已确认 %d 项。部分寄存器回滚未确认，请刷新核对。"), job.applied);
            else if (job.changed[0] && !job.succeeded[0] && isUsbSpeedDegraded(&state))
                formatArray(msg, tr(L"%d Hz not confirmed: 8K dongle on USB 1.1 Full-Speed (1000 Hz max). Replug into a rear motherboard USB port.",
                                    L"未确认切到 %d Hz：8K 接收器当前处于 USB 1.1 降速模式（上限 1000 Hz），请改插主板背面原生 USB 口重插。"), job.desired[0]);
            else if (!job.failed && !finalVerified)
                formatArray(msg, tr(L"%d confirmed. Final readback differed; unconfirmed edits kept.",
                                    L"已确认 %d 项。最终读回存在差异，未确认编辑已保留。"), job.applied);
            else
                formatArray(msg, tr(L"%d confirmed. Stopped at first failure; unapplied edits kept.",
                                    L"已确认 %d 项。遇到首个失败后已停止，未完成编辑已保留。"), job.applied);
        }
        status(msg);
    } else {
        if (!sameDevice) synapseWarnAccepted = 0;
        lastWirelessNoReply = job.wirelessNoReply;
        syncRatePersistState(&job, sameDevice);
        clearChanges(); render();
        if (online && savedDraft.active && _wcsicmp(savedDraft.devicePath, selectedPath) == 0) {
            restoreSavedDraftIfMatching();
            status(tr(L"Device reconnected; unconfirmed edits restored.", L"设备已重连，未确认的编辑已恢复。"));
        } else {
            if (online) savedDraft.active = 0;
            setConnectionStatus(job.wirelessNoReply);
        }
        if (hotplugScanActive && job.action == SCAN) {
            hotplugScanActive = 0;
            if (!offline && (!online || job.wirelessNoReply) && !closing)
                SetTimer(root, TIMER_HOTPLUG_RETRY, 1800, NULL);
        }
    }
    flushPendingDeviceChange();
}

static void tryFinish(LONG gen) {
    if (!busy || !activeGen || gen != activeGen) return;
    if (InterlockedCompareExchange(&doneGen, 0, activeGen) == activeGen)
        done();
}

static void clicks(int reset) {
    LARGE_INTEGER now; wchar_t s[100];
    QueryPerformanceCounter(&now);
    if (reset) { clickCount = 0; lastClick.QuadPart = 0; }
    else clickCount++;
    if (!reset && lastClick.QuadPart)
        formatArray(s, tr(L"Clicks: %d     Interval: %.1f ms", L"点击次数：%d     间隔：%.1f ms"),
                    clickCount, (double)(now.QuadPart - lastClick.QuadPart) * 1000 / frequency.QuadPart);
    else
        formatArray(s, tr(L"Clicks: %d", L"点击次数：%d"), clickCount);
    if (!reset) lastClick = now;
    SetWindowTextW(ui(501), s);
}

static void rebuildDraft(int toggle) {
        int i, pos[13], savedTarget = mapTarget, donor = mapDonor, layer = choice(510), active = pendingActive;
        wchar_t edits[13][32], rawThreshold[32];
        GetWindowTextW(ui(218), rawThreshold, 32);
        int editIDs[] = {207, 208, 209, 420, 421, 422, 423, 424, 430, 431, 432, 433, 434};
        int keepLift = 0, keepLand = 0, hasKeepPair = (lodComboValue(210, &keepLift) && lodComboValue(211, &keepLand));
        int count = pendingCount;
        int comboIDs[] = {200, 201, 202, 203, 204, 205, 206, 212, 213, 214, 216, 220, 221};
        int keepTh[4], keepThD[4], keepCD = curveDirty;
        float keepC[CURVE_POINTS];
        memcpy(keepTh, pendingThresh, sizeof keepTh);
        memcpy(keepThD, threshDirty, sizeof keepThD);
        memcpy(keepC, pendingCurve, sizeof keepC);
        for (i = 0; i < 13; i++) pos[i] = choice(comboIDs[i]);
        for (i = 0; i < 13; i++) GetWindowTextW(ui(editIDs[i]), edits[i], 32);
        if (toggle) zh = !zh;
        rebuild(); rendering = 1;
        memcpy(pendingThresh, keepTh, sizeof pendingThresh);
        memcpy(threshDirty, keepThD, sizeof threshDirty);
        curveDirty = keepCD;
        memcpy(pendingCurve, keepC, sizeof pendingCurve);
        curveNodesFromTable(pendingCurve, pendingNodes);
        for (i = 0; i < 13; i++) choose(comboIDs[i], pos[i]);
        if (hasKeepPair) setLodPairUI(keepLift, keepLand);
        for (i = 0; i < 13; i++) {
            SetWindowTextW(ui(editIDs[i]), edits[i]);
            if (i >= 3) {
                int v;
                if (number(editIDs[i], 100, 35000, &v)) SendMessageW(ui(editIDs[i] - 20), TBSETPOS, 1, v);
            }
        }
        pendingActive = active; setStageCount(count);
        EnableWindow(ui(210), online && choice(201) == 3);
        EnableWindow(ui(211), online && choice(201) == 3);
        choose(510, layer); maps(); SendMessageW(ui(511), LB_SETCURSEL, savedTarget, 0); choose(513, donor);
        rendering = 0; syncCurveControlsForMode();
        rendering = 1; SetWindowTextW(ui(218), rawThreshold); rendering = 0;
        inputsChanged();
        SetWindowTextW(root, suiteTitle());
        if (offline) status(tr(L"Offline preview", L"离线预览")); else setConnectionStatus(lastWirelessNoReply);
        return;
    }

static void prepareManualRefreshState(void) {
    if (offline || online) {
        ratePersistPending = 0;
        ratePersistTarget = 0;
    }
}

static void handleControl(int id, int event) {
    int key, row;
    if (rendering || busy) return;
    if (id == 106 && event == BN_CLICKED) {
        if (!collect()) { status(tr(L"Check the highlighted values first.", L"输入值超出范围，请先修正。")); return; }
        if (!confirmSynapseWriteSafe()) return;
        clearPresetRollbackFailed();
        clearLodRollbackFailed();
        clearCurveRestoreFailed();
        if (!offline && !busy && !saveReadProfile()) {
            status(tr(L"No verified profile backup; apply cancelled.", L"未能备份已读取配置，已取消应用。"));
            return;
        }
        begin(APPLY_CONFIG); return;
    }
    if (id == 103 && event == BN_CLICKED) { rebuildDraft(1); return; }
    if (id == 102 && event == BN_CLICKED) {
        prepareManualRefreshState();
        if (offline) { clearChanges(); render(); return; }
        refresh(selectedPath, SCAN); return;
    }
    if (id == 101 && event == CBN_SELCHANGE && !offline) {
        int i = choice(101);
        if (i >= 0 && i < deviceCount) refresh(devicePaths[i], OPEN_DEVICE);
        return;
    }
    if (id == 108 || id == 109) { if (event == BN_CLICKED) profile(id == 108); return; }
    if (id == 503 && event == BN_CLICKED) {
        if (offline || !online || !startTiming(root, selectedPath)) {
            SetWindowTextW(ui(505), tr(L"Select a connected device for timing.", L"请连接并选择设备后测速。"));
            return;
        }
        SetTimer(root, 10, 350, NULL); return;
    }
    if (id == 504 && event == BN_CLICKED) { stopTiming(); KillTimer(root, 10); return; }
    if (id == 500 || id == 502) { if (event == BN_CLICKED) clicks(id == 502); return; }
    if (id == 510 && event == CBN_SELCHANGE) { mapDirty = 0; mapTarget = mapDonor = -1; maps(); inputsChanged(); return; }
    if ((id == 511 && event == LBN_SELCHANGE) || (id == 513 && event == CBN_SELCHANGE)) {
        mapLayer = choice(510);
        mapTarget = (int)SendMessageW(ui(511), LB_GETCURSEL, 0, 0);
        mapDonor = choice(513);
        mapDirty = mapLayer >= 0 && mapLayer <= 1 && state.mapOK[0] && state.mapOK[1] &&
                   mapTarget >= 0 && mapTarget < 8 && mapDonor >= 0 && mapDonor < 8 && mapDonor != mapTarget;
        inputsChanged(); return;
    }
    if (id == 512 && event == BN_CLICKED) {
        mapDirty = 0; mapTarget = mapDonor = -1; inputsChanged();
        if (offline) { maps(); return; }
        memset(&job, 0, sizeof job); job.before = state; begin(MAPPING); return;
    }
    if ((id == 621 || id == 622 || id == 623) && event == BN_CLICKED) {
        if (offline) {
            state.wl.supported = 1;
            if (id == 621) state.wl.flags ^= WL_FLAG_ENABLE;
            else if (id == 622) { state.wl.hitCnt = 0; state.wl.missCnt = 0; state.wl.onTimeStreak = 0; }
            renderWiredLateRead(); return;
        }
        if (!online) return;
        memset(&job, 0, sizeof job); job.before = state;
        if (id == 621) { job.wlEnable = !(state.wl.flags & WL_FLAG_ENABLE); begin(WL_TOGGLE); }
        else if (id == 622) begin(WL_RESET);
        else begin(WL_REFRESH);
        return;
    }
    if (!online) return;
    if (id == 215 && event == CBN_SELCHANGE) {
        int count = choice(215) + 1;
        if (count >= 1 && count <= 5) setStageCount(count);
    } else if (id >= 300 && id < 305 && event == BN_CLICKED) {
        pendingActive = id - 299;
        activeDirty = pendingActive != currentActiveStage(&state);
        CheckRadioButton(root, 300, 304, id);
    } else if (((id >= 420 && id < 425) || (id >= 430 && id < 435)) && event == EN_CHANGE) {
        int v; row = (id - 420) % 10; stageDirty[row] = 1;
        if (number(id, 100, 35000, &v)) SendMessageW(ui(id - 20), TBSETPOS, 1, v);
    } else if (((id >= 200 && id <= 214) || id == 216 || id == 220 || id == 221) && (event == CBN_SELCHANGE || event == EN_CHANGE)) {
        if (id == 216) key = 14;
        else if (id == 220) key = 15;
        else if (id == 221) key = 16;
        else { key = id - 200; if (id == 211) key = 10; if (id >= 212) key = id - 201; }
        {
            int lim = presetLimitForKey(key);
            if (lim && choice(id) >= lim) {
                /* Unlisted placeholder is read-only: revert to original preset if one existed. */
                if (state.valid[key] && state.value[key] >= 0) {
                    rendering = 1; choose(id, state.value[key]); rendering = 0;
                }
                marks[key] = 0;
                inputsChanged();
                return;
            }
        }
        marks[key] = 1;
        if (id == 212) syncCurveControlsForMode();
        if (id == 201) {
            int asym = choice(201) == 3;
            EnableWindow(ui(210), asym); EnableWindow(ui(211), asym);
            if (asym) {
                int tmpPair;
                if (!valueFromUI(10, &tmpPair)) {
                    rendering = 1;
                    setLodPairUI(2, 1);
                    rendering = 0;
                }
                marks[10] = 1;
            } else {
                marks[10] = 0;
            }
        }
        if (id == 210 && event == CBN_SELCHANGE) {
            int lift = 0, land = 1;
            if (lodComboValue(210, &lift)) {
                (void)lodComboValue(211, &land);
                rendering = 1;
                fillLodLandCombo(lift, land);
                rendering = 0;
            }
        }
    } else if (id == 218 && event == EN_CHANGE) {
        int m = currentCurveMode(), tv;
        if (m >= 0 && m <= 3 && state.threshOK[m]) {
            threshDirty[m] = 1;
            if (number(218, 0, CURVE_MAX_THRESHOLD, &tv)) {
                pendingThresh[m] = tv;
                redrawCurveCanvas();
            }
        }
    } else if (id == 219 && event == BN_CLICKED) {
        int i;
        if (currentCurveMode() == 3 && customCurveAvailable()) {
            for (i = 0; i < CURVE_NODE_COUNT; i++) pendingNodes[i] = 1.0f;
            curveEvalFromNodes(pendingNodes, pendingCurve);
            curveDirty = 1;
            redrawCurveCanvas();
        }
    } else return;
    inputsChanged();
}

static LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE hi = GetModuleHandleW(NULL);
        HICON hBig = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR | LR_SHARED);
        HICON hSm  = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR | LR_SHARED);
        if (hBig) SendMessageW(w, WM_SETICON, ICON_BIG, (LPARAM)hBig);
        if (hSm)  SendMessageW(w, WM_SETICON, ICON_SMALL, (LPARAM)hSm);
        root = w;
        if (safeModeDiagnostics()) { DestroyWindow(w); return 0; }
        if (!offline) registerRazerDeviceNotifications(w);
        rebuild(); return 0;
    }
    case WM_COMMAND: handleControl(LOWORD(wp), HIWORD(wp)); return 0;
    case WM_HSCROLL:
        if (!rendering && lp) {
            int id = GetDlgCtrlID((HWND)lp);
            if ((id >= 400 && id < 405) || (id >= 410 && id < 415))
                integerText(id + 20, (int)SendMessageW((HWND)lp, TBPOS, 0, 0));
        }
        return 0;
    case WM_NOTIFY:
        if (((NMHDR *)lp)->idFrom == 100 && (int)((NMHDR *)lp)->code == -551) {
            page = (int)SendMessageW(ui(100), TABGET, 0, 0); showPage(page);
        }
        return 0;
    case WM_DEVICECHANGE:
        if (!offline && (wp == 7 || wp == 0x8000 || wp == 0x8004)) {
            if ((wp == 0x8000 || wp == 0x8004) && lp) {
                const RAZER_DEV_BROADCAST_HDR *hdr = (const RAZER_DEV_BROADCAST_HDR *)lp;
                if (hdr->dbch_size < sizeof(RAZER_DEV_BROADCAST_HDR)) break;
                if (hdr->dbch_devicetype == 5) {
                    size_t nameOff = offsetof(RAZER_DEV_BROADCAST_DEVICEINTERFACE_W, dbcc_name);
                    const RAZER_DEV_BROADCAST_DEVICEINTERFACE_W *dif = (const RAZER_DEV_BROADCAST_DEVICEINTERFACE_W *)lp;
                    if (hdr->dbch_size < nameOff + sizeof(wchar_t)) break;
                    if (!isRazerDeviceInterfaceNameN(dif->dbcc_name, (hdr->dbch_size - nameOff) / sizeof(wchar_t))) break;
                }
            }
            if (busy || dialogOpen) { changePending = 1; if (wp == 0x8000) hotplugScanActive = 1; }
            else if (wp == 0x8000 || wp == 0x8004) {
                hotplugFastPending = 1;
                hotplugScanActive = (wp == 0x8000);
                SetTimer(w, 9, wp == 0x8000 ? 500 : 250, NULL);
            } else if (!hotplugFastPending) {
                SetTimer(w, 9, 600, NULL);
            }
        }
        break;
    case WM_POWERBROADCAST:
        if (!offline && (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND)) {
            if (busy || dialogOpen) changePending = 1;
            else { SetTimer(w, 9, 1200, NULL); SetTimer(w, TIMER_WAKE_RETRY, 4200, NULL); }
            return TRUE;
        }
        break;
    case WM_INPUT: sampleTiming((HRAWINPUT)lp); break;
    case WM_TIMER:
        if (wp == 10) {
            wchar_t s[180]; timingSummary(s, sizeof(s) / sizeof(wchar_t));
            SetWindowTextW(ui(505), s); return 0;
        }
        if (wp == TIMER_WATCH) {
            tryFinish(activeGen);
            return 0;
        }
        if (wp == 9) {
            KillTimer(w, 9);
            hotplugFastPending = 0;
            if (busy || dialogOpen) changePending = 1;
            else if (!offline) {
                if (awaitingChange())
                    status(tr(L"Device list changed. Refresh after reviewing your edits.", L"设备列表已变化，请核对编辑后刷新。"));
                else refresh(selectedPath, SCAN);
            }
            return 0;
        }
        if (wp == TIMER_WAKE_RETRY || wp == TIMER_HOTPLUG_RETRY) {
            KillTimer(w, (UINT_PTR)wp);
            if (!offline && (!online || lastWirelessNoReply) && !busy && !dialogOpen && !awaitingChange()) refresh(selectedPath, SCAN);
            return 0;
        }
        break;
    case DONE:
        tryFinish((LONG)lp);
        return 0;
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == ui(111)) {
            SetTextColor((HDC)wp, RGB(154, 158, 166));
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    case 0x02E0: { /* WM_DPICHANGED */
        const RECT *rc = (const RECT *)lp;
        int dpi=LOWORD(wp);
        if (dpi>=68 && dpi<=768) layoutOverrideDpi=dpi;
        if (rc) SetWindowPos(w,NULL,rc->left,rc->top,rc->right-rc->left,rc->bottom-rc->top,SWP_NOZORDER|SWP_NOACTIVATE);
        if (ui(200) && !rebuilding) {
            RECT outer,client;
            GetWindowRect(w,&outer); GetClientRect(w,&client);
            SetWindowPos(w,NULL,0,0,layoutWidth()+outer.right-outer.left-client.right,
                         layoutHeight()+outer.bottom-outer.top-client.bottom,
                         SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            rebuildDraft(0);
        }
        return 0;
    }
    case WM_CLOSE: if (busy || dialogOpen) { closing = 1; return 0; } DestroyWindow(w); return 0;
    case WM_DESTROY:
        KillTimer(w, 9); KillTimer(w, 10); KillTimer(w, TIMER_WATCH);
        KillTimer(w, TIMER_WAKE_RETRY); KillTimer(w, TIMER_HOTPLUG_RETRY);
        unregisterRazerDeviceNotifications(); stopTiming(); destroyLayout(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

/* The GUI self-test supplies an in-memory reader; no HID APIs are called. */
static unsigned compatibilityMask;
static int simulateRead(int key, int *value) {
    (void)value; compatibilityMask |= 1u << key; return 1;
}

static int simulateResetFpsRead(int key, int *value) {
    if (key == 2) { *value = 6; return 1; } /* simulated reset to 28 01 01 after DPI change */
    *value = state.value[key];
    return 1;
}

static int simulateResetMultiSensorRead(int key, int *value) {
    if (key == 2) { *value = 6; return 1; }
    if (key == 5) { *value = 2; return 1; }
    if (key == 15) { *value = 1; return 1; }
    if (key == 16) { *value = 1; return 1; }
    *value = state.value[key];
    return 1;
}

static int testCompatibility(void) {
    Snapshot saved = state; int savedLanguage = zh, ok;
    unsigned nativeMask = ((1u << KEYS) - 1u) & ~((1u << 2) | (1u << 3) | (1u << 4) | (1u << 5) | (1u << 12) | (1u << 13) | (1u << 15) | (1u << 16));
    zh = 1; state.hook = 0; compatibilityMask = 0;
    readAvailableSettings(&state, simulateRead); render();
    ok = compatibilityMask == nativeMask && IsWindowEnabled(ui(200)) && IsWindowEnabled(ui(201)) &&
         IsWindowEnabled(ui(206)) && IsWindowEnabled(ui(207)) && IsWindowEnabled(ui(208)) &&
         IsWindowEnabled(ui(209)) && IsWindowEnabled(ui(212)) && IsWindowEnabled(ui(216)) &&
         IsWindowEnabled(ui(512)) && IsWindowEnabled(ui(503)) && IsWindowEnabled(ui(420)) &&
         !IsWindowEnabled(ui(202)) && !IsWindowEnabled(ui(203)) && !IsWindowEnabled(ui(204)) &&
         !IsWindowEnabled(ui(205)) && !IsWindowEnabled(ui(213)) && !IsWindowEnabled(ui(214)) &&
         !IsWindowEnabled(ui(220)) && !IsWindowEnabled(ui(221)) &&
         wcsstr(connectionStatus(0), L"原厂兼容") != NULL;
    state.hook = -1; compatibilityMask = 0; readAvailableSettings(&state, simulateRead);
    ok = ok && compatibilityMask == nativeMask && wcsstr(connectionStatus(0), L"未确认") != NULL;
    state.hook = 1; compatibilityMask = 0; readAvailableSettings(&state, simulateRead);
    ok = ok && compatibilityMask == ((1u << KEYS) - 1u);
    online = 0;
    ok = ok && wcsstr(connectionStatus(1), L"无线接收器") != NULL && wcsstr(connectionStatus(0), L"休眠") == NULL;
    zh = 0;
    ok = ok && wcsstr(connectionStatus(1), L"Wireless receiver") && wcsstr(connectionStatus(1), L"asleep") && wcsstr(connectionStatus(1), L"refresh");
    online = 1; state = saved; zh = savedLanguage; render();
    return ok;
}

static int testProfileRoundtrip(void) {
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    FILE *f;
    int skipped = 0, skippedOpt = 0, ok = 0, i;
    float nonlinear[CURVE_POINTS];
    Snapshot saved = state;
    if (!GetTempPathW(MAX_PATH, dir)) return 0;
    formatArray(path, L"%lsviper-selftest-%lu.v3p", dir, (unsigned long)GetCurrentProcessId());
    /* P1-03: Lossless 250-point curve export & import (including out-of-edit-range valid protocol values) */
    for (i = 0; i < CURVE_POINTS; i++) nonlinear[i] = 1.0f + 0.005f * (float)(i % 40) + (i % 7) * 0.01f;
    nonlinear[0] = 0.15f;
    nonlinear[13] = 2.37f;
    nonlinear[249] = 4.25f;
    memcpy(state.customCurve, nonlinear, sizeof nonlinear);
    state.customCurveOK = 1;
    render();
    {
        Snapshot prior = state;
        state.fwOK = state.stagesOK = state.activeStageOK = 1;
        state.activeStage = state.table[1] = 1;

        pendingCurve[13] = 1.0f;
        if (writeProfile(path, 1) != 1) goto out;
        {
            int savedPid=state.pid;
            state.pid ^= 1;
            if (importProfileFromFile(path,&skipped,&skippedOpt)) goto out;
            state.pid=savedPid;
        }
        state.activeStageOK = 0;
        if (writeProfile(path, 1) != -2) goto out;
        if (writeProfile(path, 2) != -2) goto out; /* cannot lose DPI when overwriting full history */
        {
            wchar_t partial[MAX_PATH];
            int accepted;
            formatArray(partial,L"%lsmouse-partial-%lu.tmp",dir,(unsigned long)GetCurrentProcessId());
            Job check;
            int previousPending=ratePersistPending, previousTarget=ratePersistTarget;
            state.pid=0xc1;
            state.valid[0]=state.rateStoredOK=1;
            state.value[0]=state.rateStored=1000;
            state.valid[1]=state.valid[5]=1;
            state.value[1]=3; state.valid[10]=0; state.value[5]=999;
            if (writeProfile(partial,2)!=1) goto out;
            state.value[1]=0; state.value[5]=0;
            state.rateStored=4000;
            ratePersistPending=1; ratePersistTarget=2000;
            accepted=importProfileFromFile(partial,&skipped,&skippedOpt);
            DeleteFileW(partial);
            if (accepted!=1 || marks[1] || marks[5] || !ratePersistPending || ratePersistTarget!=1000 ||
                !collectDraft(&check,1) || !check.changed[0] || check.desired[0]!=1000) goto out;
            /* A subsequent DPI-only import must retain the stored-rate retry. */
            f=_wfopen(partial,L"wbx");
            if (!f) goto out;
            fprintf(f,"ViperProfile 2\nStages 1 1\n1000 1000\n");
            if (fclose(f)!=0) { DeleteFileW(partial); goto out; }
            accepted=importProfileFromFile(partial,&skipped,&skippedOpt);
            DeleteFileW(partial);
            if (accepted!=1 || !ratePersistPending || ratePersistTarget!=1000 ||
                !collectDraft(&check,1) || !check.changed[0] || check.desired[0]!=1000) goto out;
            ratePersistPending=previousPending; ratePersistTarget=previousTarget;
        }
        state = prior;
        if (!importProfileFromFile(path, &skipped, &skippedOpt) ||
            memcmp(pendingCurve, nonlinear, sizeof nonlinear)) goto out;
        render();
    }
    if (exportProfileToFile(path) != 1) return 0;
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || curveDirty ||
        memcmp(pendingCurve, nonlinear, sizeof nonlinear) != 0) goto out;

    /* Flatten device curve and verify re-importing restores the exact 250 floats without 5-node refit */
    for (i = 0; i < CURVE_POINTS; i++) state.customCurve[i] = 1.0f;
    render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !curveDirty ||
        memcmp(pendingCurve, nonlinear, sizeof nonlinear) != 0) goto out;

    /* P1-04: Unread curve skips imported curve cleanly, refuses overwriting backup with curve (P1-01),
       and does not emit fake curve on new-file export */
    state.customCurveOK = 0; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !skippedOpt || curveDirty) goto out;
    if (exportProfileToFile(path) != -2) goto out;
    DeleteFileW(path);
    if (exportProfileToFile(path) != 1) goto out;
    state = saved;
    for (i = 0; i < CURVE_POINTS; i++) state.customCurve[i] = 2.0f;
    render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || curveDirty || pendingCurve[0] < 1.99f) goto out;
    state = saved; render();

    /* Incomplete snapshot (missing asymmetric LOD pair) must NOT overwrite existing backup */
    state.value[1] = 3; state.valid[10] = 0; render();
    if (exportProfileToFile(path) != -2) goto out;
    state = saved; render();

    /* ViperProfile 2 roundtrip for Landing smooth (key 5=3), Rest deadzone (key 15=0), High-DPI smooth (key 16=2) */
    state.value[5] = 3; state.value[15] = 0; state.value[16] = 2; render();
    if (exportProfileToFile(path) != 1) goto out;
    state = saved; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) ||
        !collect() || !job.changed[5] || job.desired[5] != 3 ||
        !job.changed[15] || job.desired[15] != 0 ||
        !job.changed[16] || job.desired[16] != 2) goto out;
    state = saved; clearChanges(); render();

    /* Reject mixed ViperProfile 1 files containing v2-only keys (15/16) or Setting 5 3 */
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 15 0\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt)) goto out;

    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 5 1\nSetting 16 0\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt)) goto out;

    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 5 3\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt)) goto out;

    /* Legacy ViperProfile 1 key 5=0 (-> 5=0, 16=1) and key 5=1 (-> 5=2, 16=1) translation */
    state = saved; state.value[5] = 1; state.value[16] = 0; render();
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 5 0\n");
    fclose(f);
    if (!importProfileFromFile(path, &skipped, &skippedOpt) ||
        !collect() || !job.changed[5] || job.desired[5] != 0 ||
        !job.changed[16] || job.desired[16] != 1) goto out;

    state = saved; state.value[5] = 0; state.value[16] = 0; render();
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 5 1\n");
    fclose(f);
    if (!importProfileFromFile(path, &skipped, &skippedOpt) ||
        !collect() || !job.changed[5] || job.desired[5] != 2 ||
        !job.changed[16] || job.desired[16] != 1) goto out;

    /* Legacy ViperProfile 1 on stock (hook=0) & unconfirmed (hook=-1) safely skips translated sensor keys */
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 4 2\nSetting 5 2\nSetting 8 1200\n");
    fclose(f);
    state = saved; state.hook = 0; state.valid[4] = state.valid[5] = state.valid[15] = state.valid[16] = 0; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !skipped ||
        !collect() || !job.changed[8] || job.changed[4] || job.changed[5] || job.changed[15] || job.changed[16]) goto out;
    state = saved; state.hook = -1; state.valid[4] = state.valid[5] = state.valid[15] = state.valid[16] = 0; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !skipped ||
        !collect() || !job.changed[8] || job.changed[4] || job.changed[5] || job.changed[15] || job.changed[16]) goto out;

    /* P1-01 regression (T08): Incomplete sensor/threshold/unlisted/V1 snapshot must NOT overwrite existing backup */
    {
        wchar_t auxPath[MAX_PATH];
        formatArray(auxPath, L"%lsviper-selftest-aux-%lu.v3p", dir, (unsigned long)GetCurrentProcessId());
        DeleteFileW(path);
        state = saved; state.value[5] = 3; state.value[15] = 0; state.value[16] = 2; render();
        if (exportProfileToFile(path) != 1) goto out;
        state.valid[5] = 0; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.valid[5] = 1; state.valid[15] = 0; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.valid[15] = 1; state.valid[16] = 0; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.valid[16] = 1; state.value[5] = -1; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.value[5] = 3; state.value[15] = -1; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.value[15] = 0; state.value[16] = -1; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.value[16] = 2; state.threshOK[2] = 0; render();
        if (exportProfileToFile(path) != -2) goto out;
        state.threshOK[2] = 1; state.valid[14] = 0; render(); /* wireless missing key 14 -> refuse */
        if (exportProfileToFile(path) != -2) goto out;
        state.valid[14] = 1; state.hook = -1;
        state.valid[2] = state.valid[3] = state.valid[4] = state.valid[5] = 0;
        state.valid[12] = state.valid[13] = state.valid[15] = state.valid[16] = 0;
        render();
        if (exportProfileToFile(path) != -2) goto out;
        /* Wired mode (pid=0xc0) legitimately omits key 14 when overwriting backup that contained Setting 14 */
        CopyFileW(path, auxPath, FALSE);
        state = saved; state.pid = 0xc0; state.valid[14] = 0; render();
        if (exportProfileToFile(auxPath) != 1) { DeleteFileW(auxPath); goto out; }
        /* Existing V1 backup with Setting 4 2 / Setting 5 2 requires key 15 & 16 to overwrite */
        f = _wfopen(auxPath, L"wb");
        if (!f) { DeleteFileW(auxPath); goto out; }
        fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 4 2\nSetting 5 2\n");
        fclose(f);
        state = saved; state.valid[15] = 0; render();
        if (exportProfileToFile(auxPath) != -2) { DeleteFileW(auxPath); goto out; }
        state = saved; state.valid[16] = 0; render();
        if (exportProfileToFile(auxPath) != -2) { DeleteFileW(auxPath); goto out; }
        state = saved; render();
        if (exportProfileToFile(auxPath) != 1) { DeleteFileW(auxPath); goto out; }
        DeleteFileW(auxPath);
    }
    /* Verify old full backup remained completely intact */
    state = saved; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) ||
        !collect() || !job.changed[5] || job.desired[5] != 3 ||
        !job.changed[15] || job.desired[15] != 0 ||
        !job.changed[16] || job.desired[16] != 2) goto out;
    state = saved; clearChanges(); render();

    /* P1-02 regression (T07): Import clears all non-dormant savedDraft items (even those omitted from file & key 10),
       preserves truly dormant drafts, and leaves savedDraft intact on failed import */
    state = saved; state.value[15] = 1; state.value[16] = 0; state.mapOK[0] = 0; render();
    memset(&savedDraft, 0, sizeof savedDraft);
    savedDraft.active = 1;
    lstrcpynW(savedDraft.devicePath, selectedPath, 512);
    savedDraft.keepMarks[15] = 1; savedDraft.keyVal[15] = 2;
    savedDraft.keepMarks[16] = 1; savedDraft.keyVal[16] = 3;
    savedDraft.keepMarks[2] = 1; savedDraft.keyVal[2] = 1;
    savedDraft.keepMarks[8] = 1; lstrcpyW(savedDraft.editText[1], L"777");
    savedDraft.keepMarks[10] = 1; lstrcpyW(savedDraft.editText[3], L"12"); lstrcpyW(savedDraft.editText[4], L"5");
    savedDraft.hasStageDraft = 1; savedDraft.keepCount = 3;
    savedDraft.keepThreshDirty[2] = 1; savedDraft.keepThresh[2] = 22;
    savedDraft.hasCurveDraft = 1;
    savedDraft.hasMapDraft = 1; savedDraft.keepMapLayer = 1;
    savedDraft.keepMapTargetId = state.ids[1][0]; savedDraft.keepMapDonorId = state.ids[1][1];
    /* Failed import must NOT touch savedDraft */
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 2\nStages 0 0\nSetting 15 99\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt) != 0 ||
        !savedDraft.active || !savedDraft.keepMarks[15] || !savedDraft.keepMarks[2] || !savedDraft.hasMapDraft) goto out;
    /* Successful import clears all non-dormant drafts (including key 2/8/10/stage/thresh/curve), keeps dormant mapDraft */
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 2\nStages 0 0\nSetting 15 0\nSetting 16 1\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt) != 1 ||
        savedDraft.keepMarks[15] || savedDraft.keepMarks[16] || savedDraft.keepMarks[2] ||
        savedDraft.keepMarks[8] || savedDraft.keepMarks[10] || savedDraft.hasStageDraft ||
        savedDraft.keepThreshDirty[2] || savedDraft.hasCurveDraft ||
        !savedDraft.hasMapDraft || !savedDraft.active) goto out;
    /* Simulate real device refresh: none of the superseded non-dormant drafts may resurrect */
    clearChanges(); render();
    restoreSavedDraftIfMatching();
    if (marks[2] || marks[8] || marks[10] || marks[15] || marks[16] || choice(202) != state.value[2]) goto out;
    /* Truly dormant sensor draft (hook=0) survives native-only import and restores once hook returns */
    state = saved; state.hook = 0; state.valid[15] = 0; state.valid[16] = 0; render();
    memset(&savedDraft, 0, sizeof savedDraft);
    savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
    savedDraft.keepMarks[15] = 1; savedDraft.keyVal[15] = 2;
    savedDraft.keepMarks[8] = 1; lstrcpyW(savedDraft.editText[1], L"888");
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 2\nStages 0 0\nSetting 8 500\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt) != 1 ||
        savedDraft.keepMarks[8] || !savedDraft.keepMarks[15] || !savedDraft.active) goto out;
    state = saved; state.hook = 1; state.valid[15] = 1; state.value[15] = 1; clearChanges(); render();
    restoreSavedDraftIfMatching();
    if (!marks[15] || choice(220) != 2 || marks[8]) goto out;
    /* Importing Setting 1 3 alone (relying on existing valid key 10) also clears stale savedDraft.keepMarks[10] */
    state = saved; state.valid[10] = 1; state.value[10] = 0x0603; clearChanges(); render();
    memset(&savedDraft, 0, sizeof savedDraft);
    savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
    savedDraft.keepMarks[10] = 1; lstrcpyW(savedDraft.editText[3], L"12"); lstrcpyW(savedDraft.editText[4], L"5");
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 2\nStages 0 0\nSetting 1 3\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt) != 1 ||
        savedDraft.keepMarks[10] || savedDraft.active) goto out;
    memset(&savedDraft, 0, sizeof savedDraft);
    state = saved; clearChanges(); render();

    /* P1-03 regression (T06): All-skipped (hook=0/-1, wired key14, unread curve/thresh) returns 2 & preserves edits/draft;
       zero-field empty profile returns 0 & preserves edits/draft */
    {
        int sleepVal = 0;
        memset(&savedDraft, 0, sizeof savedDraft);
        savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
        savedDraft.keepMarks[2] = 1; savedDraft.keyVal[2] = 1;
        state = saved; state.hook = 0;
        state.valid[4] = state.valid[5] = state.valid[15] = state.valid[16] = 0;
        render();
        integerText(208, 600); marks[8] = 1;
        f = _wfopen(path, L"wb");
        if (!f) goto out;
        fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 4 2\nSetting 5 2\n");
        fclose(f);
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 2 || !skipped || !marks[8] ||
            !number(208, 0, SLEEP_MAX_SECONDS, &sleepVal) || sleepVal != 600 || !savedDraft.active) goto out;
        /* hook = -1 */
        state.hook = -1;
        f = _wfopen(path, L"wb");
        if (!f) goto out;
        fprintf(f, "ViperProfile 2\nStages 0 0\nSetting 15 0\nSetting 16 2\n");
        fclose(f);
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 2 || !skipped || !marks[8] ||
            !number(208, 0, SLEEP_MAX_SECONDS, &sleepVal) || sleepVal != 600 || !savedDraft.active) goto out;
        /* Wired skipping wireless-only key 14 */
        state = saved; state.pid = 0xc0; state.valid[14] = 0; render();
        integerText(208, 600); marks[8] = 1;
        f = _wfopen(path, L"wb");
        if (!f) goto out;
        fprintf(f, "ViperProfile 2\nStages 0 0\nSetting 14 2\n");
        fclose(f);
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 2 || !skippedOpt || !marks[8] ||
            !number(208, 0, SLEEP_MAX_SECONDS, &sleepVal) || sleepVal != 600 || !savedDraft.active) goto out;
        /* Unread customCurveOK skipping curve-only profile */
        state = saved; state.customCurveOK = 0; render();
        integerText(208, 600); marks[8] = 1;
        f = _wfopen(path, L"wb");
        if (!f) goto out;
        fprintf(f, "ViperProfile 2\nStages 0 0\nCustomCurveNodes 100 120 150 200 250\n");
        fclose(f);
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 2 || !skippedOpt || !marks[8] ||
            !number(208, 0, SLEEP_MAX_SECONDS, &sleepVal) || sleepVal != 600 || !savedDraft.active) goto out;
        /* Unread threshOK[2] skipping threshold-only profile */
        state = saved; state.threshOK[2] = 0; render();
        integerText(208, 600); marks[8] = 1;
        f = _wfopen(path, L"wb");
        if (!f) goto out;
        fprintf(f, "ViperProfile 2\nStages 0 0\nCurveThreshold 2 20\n");
        fclose(f);
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 2 || !skippedOpt || !marks[8] ||
            !number(208, 0, SLEEP_MAX_SECONDS, &sleepVal) || sleepVal != 600 || !savedDraft.active) goto out;
        /* Zero-field empty profile must be rejected (0) without clearing edits or savedDraft */
        state = saved; render();
        integerText(208, 600); marks[8] = 1;
        f = _wfopen(path, L"wb");
        if (!f) goto out;
        fprintf(f, "ViperProfile 2\nStages 0 0\n");
        fclose(f);
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 0 || !marks[8] ||
            !number(208, 0, SLEEP_MAX_SECONDS, &sleepVal) || sleepVal != 600 || !savedDraft.active) goto out;
        memset(&savedDraft, 0, sizeof savedDraft);
    }
    state = saved; clearChanges(); render();

    /* P2-01 regression: Reject -1 & placeholder preset indices even when current snapshot holds -1 */
    {
        static const char *badProfiles[] = {
            "ViperProfile 2\nStages 0 0\nSetting 5 -1\n",
            "ViperProfile 2\nStages 0 0\nSetting 15 -1\n",
            "ViperProfile 2\nStages 0 0\nSetting 16 -1\n",
            "ViperProfile 2\nStages 0 0\nSetting 5 4\n",
            "ViperProfile 2\nStages 0 0\nSetting 15 3\n",
            "ViperProfile 2\nStages 0 0\nSetting 16 4\n"
        };
        int bi;
        state = saved; state.value[5] = -1; state.value[15] = -1; state.value[16] = -1; render();
        for (bi = 0; bi < 6; bi++) {
            f = _wfopen(path, L"wb");
            if (!f) goto out;
            fputs(badProfiles[bi], f);
            fclose(f);
            if (importProfileFromFile(path, &skipped, &skippedOpt) != 0) goto out;
        }
    }
    state = saved; clearChanges(); render();

    /* T05 regression: V1 containing only Setting 4 2 migrates key 4 & 15 without touching key 5 or 16 */
    state = saved; state.value[4] = 0; state.value[5] = 0; state.value[15] = 1; state.value[16] = 0; render();
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\nStages 0 0\nSetting 4 2\n");
    fclose(f);
    if (importProfileFromFile(path, &skipped, &skippedOpt) != 1 || skipped || skippedOpt ||
        !collect() || !job.changed[4] || job.desired[4] != 1 ||
        !job.changed[15] || job.desired[15] != 2 || job.changed[5] || job.changed[16]) goto out;
    state = saved; clearChanges(); render();

    /* T04 regression: Full 17-key ViperProfile 2 roundtrip (0..16 + stages + 4 thresholds + 250-point curve) */
    {
        static const int want[KEYS] = {4000, 3, 1, 1, 0, 3, 1, -12, 900, 25, 0x0B04, 3, 1, 0, 2, 2, 3};
        static const int wantTh[4] = {5, 12, 24, 33};
        static const int wantDpi[3][2] = {{450, 500}, {850, 900}, {1650, 1700}};
        int k;
        DeleteFileW(path);
        state = saved;
        for (k = 0; k < KEYS; k++) { state.valid[k] = 1; state.value[k] = want[k]; }
        state.table[2] = 3; state.table[1] = 2; state.activeStage = 2;
        for (k = 0; k < 3; k++) {
            putStage(state.table, k, 0, wantDpi[k][0]);
            putStage(state.table, k, 1, wantDpi[k][1]);
        }
        for (k = 0; k < 4; k++) { state.threshOK[k] = 1; state.thresh[k] = wantTh[k]; }
        memcpy(state.customCurve, nonlinear, sizeof nonlinear);
        state.customCurveOK = 1;
        render();
        if (exportProfileToFile(path) != 1) goto out;
        state = saved; clearChanges(); render();
        if (importProfileFromFile(path, &skipped, &skippedOpt) != 1 || skipped || skippedOpt || !collect()) goto out;
        if (!job.stagesChanged || job.activeOnly || job.desiredTable[2] != 3 || job.desiredTable[1] != 2) goto out;
        for (k = 0; k < 3; k++) {
            if (stageValue(job.desiredTable, k, 0) != wantDpi[k][0] ||
                stageValue(job.desiredTable, k, 1) != wantDpi[k][1]) goto out;
        }
        if (choice(201) != 3 || !job.changed[10] || job.desired[10] != want[10]) goto out;
        for (k = 0; k < KEYS; k++) {
            if (k == 1 || k == 10) continue;
            if (!job.changed[k] || job.desired[k] != want[k]) goto out;
        }
        for (k = 0; k < 4; k++) {
            if (!job.threshChanged[k] || job.desiredThresh[k] != wantTh[k]) goto out;
        }
        if (!job.curveChanged || memcmp(job.desiredCurve, nonlinear, sizeof nonlinear) != 0) goto out;
    }
    state = saved; clearChanges(); render();

    /* CRLF legacy ViperProfile 1: 5-node curve + wired skip LED (key 14) + legacy key 4=2 (from 0) & key 5=2 */
    state = saved; state.value[4] = 0; state.value[5] = 0; state.value[15] = 1; state.value[16] = 0;
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\r\nStages 2 2\r\n400 400\r\n1600 1600\r\nSetting 4 2\r\nSetting 5 2\r\nSetting 8 1800\r\nSetting 14 2\r\nCustomCurveNodes 100 120 150 200 250\r\n");
    fclose(f);
    state.pid = 0xc0; state.valid[14] = 0; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !skippedOpt) goto out;
    ok = collect() && job.desiredTable[2] == 2 && job.desiredTable[1] == 2 &&
         job.changed[4] && job.desired[4] == 1 &&
         job.changed[5] && job.desired[5] == 2 &&
         job.changed[15] && job.desired[15] == 2 &&
         job.changed[16] && job.desired[16] == 3 &&
         choice(204) == 1 && choice(205) == 2 && choice(220) == 2 && choice(221) == 3 &&
         job.changed[8] && job.desired[8] == 1800 && !job.changed[14] &&
         curveDirty && pendingCurve[249] >= 2.49f && pendingCurve[249] <= 2.51f;
out:
    DeleteFileW(path);
    state = saved; clearChanges(); render();
    return ok;
}

static int hasFlag(const char *cmd, const char *flag) {
    size_t flen = flag ? strlen(flag) : 0;
    if (!cmd || !flen) return 0;
    while (*cmd) {
        const char *start;
        size_t size;
        while (*cmd == ' ' || *cmd == '\t' || *cmd == '\r' || *cmd == '\n') ++cmd;
        if (!*cmd) break;
        if (*cmd == '"') {
            start = ++cmd;
            while (*cmd && *cmd != '"') ++cmd;
            size = (size_t)(cmd - start);
            if (*cmd == '"') ++cmd;
        } else {
            start = cmd;
            while (*cmd && *cmd != ' ' && *cmd != '\t' && *cmd != '\r' && *cmd != '\n') ++cmd;
            size = (size_t)(cmd - start);
        }
        if (size == flen && !memcmp(start, flag, size)) return 1;
    }
    return 0;
}

#include "ui-regression.h"

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR commandLine, int show) {
    WNDCLASSW wc = {0}; MSG msg; RECT rect; HWND w;
    HANDLE instanceMutex = NULL;
    int alreadyRunning = 0;
    int selftest = hasFlag(commandLine, "--selftest");
    BOOL (WINAPI *setDllDirs)(DWORD) = NULL;
    HMODULE cc = NULL; void (WINAPI *init)(void) = NULL;
    BOOL (WINAPI *aware)(void) = NULL;
    (void)prev;
    loadProc(&setDllDirs, sizeof setDllDirs, GetModuleHandleW(L"kernel32.dll"), "SetDefaultDllDirectories");
    if (setDllDirs) setDllDirs(0x00000800);
    cc = LoadLibraryExW(L"comctl32.dll", NULL, 0x00000800);
    {
        BOOL (WINAPI *setDpiCtx)(HANDLE) = NULL;
        loadProc(&setDpiCtx, sizeof setDpiCtx, GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
        if (!setDpiCtx || !setDpiCtx((HANDLE)(LONG_PTR)-4)) {
            loadProc(&aware, sizeof aware, GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
            if (aware) aware();
        }
    }
    if (!cc) return 2;
    loadProc(&init, sizeof init, cc, "InitCommonControls");
    if (!init) return 2;
    init();
    offline = selftest || hasFlag(commandLine, "--preview");
    noDeviceSession = offline;
    zh = !hasFlag(commandLine, "--en") && (GetUserDefaultUILanguage() & 1023) == 4;
    if (hasFlag(commandLine, "--zh")) zh = 1;
    if (offline) fakeDevice();
    else {
        instanceMutex = acquireSingleInstanceMutex(L"Local\\ViperConfig_SingleInstance_v1", &alreadyRunning);
        if (alreadyRunning) {
            activateExistingInstance();
            if (instanceMutex) CloseHandle(instanceMutex);
            return 0;
        }
    }
    QueryPerformanceFrequency(&frequency);
    wc.lpfnWndProc = windowProc; wc.hInstance = instance; wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)); wc.lpszClassName = L"ViperOP1Config";
    if (!RegisterClassW(&wc)) { if (instanceMutex) CloseHandle(instanceMutex); return 3; }
    SetRect(&rect, 0, 0, layoutWidth(), layoutHeight());
    {
        DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        AdjustWindowRect(&rect, style, FALSE);
        w = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName,
            suiteTitle(),
            style, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
            NULL, NULL, instance, NULL);
    }
    if (!w) { if (instanceMutex) CloseHandle(instanceMutex); return 4; }
    if (selftest) {
        if (!suiteChecks()) return 241;
        {
            wchar_t report[512];
            suiteDescribe(report,512);
            if (!wcsstr(report,SUITE_NAME) || !wcsstr(report,L"offline=1") ||
                !wcsstr(report,SUITE_ID) || wcschr(report,L'\\')) return 243;
        }
        {
            Job sample;
            int savedMarks[KEYS], savedTh[4];
            memcpy(savedMarks,marks,sizeof savedMarks);
            memcpy(savedTh,pendingThresh,sizeof savedTh);
            if(!collectDraft(&sample,1) || memcmp(savedMarks,marks,sizeof savedMarks) ||
                memcmp(savedTh,pendingThresh,sizeof savedTh)) return 242;
        }
        if (!testCompatibility()) return 39;
        {
            int i, j;
            for (i = 0; i < layoutCount; i++)
                for (j = i + 1; j < layoutCount; j++)
                    if (layoutItems[i].id >= 0 && layoutItems[i].id == layoutItems[j].id) return 9;
        }
        /* Verify window fits work area & actual X/Y labels do not overlap trackbars (P2-06) */
        {
            RECT wa, wr, trc, lbl;
            int i, xyChecked = 0;
            wchar_t t[8];
            if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0) && GetWindowRect(w, &wr))
                if ((wr.bottom - wr.top) > (wa.bottom - wa.top)) return 68;
            for (i = 0; i < layoutCount; i++) {
                if (layoutItems[i].page == 0 && layoutItems[i].id == -1 &&
                    GetWindowTextW(layoutItems[i].handle, t, 8) == 1 && (t[0] == L'X' || t[0] == L'Y')) {
                    int row = xyChecked / 2;
                    int tbId = (t[0] == L'X' ? 400 : 410) + row;
                    GetWindowRect(layoutItems[i].handle, &lbl);
                    GetWindowRect(ui(tbId), &trc);
                    if (lbl.right >= trc.left) return 69;
                    xyChecked++;
                }
            }
            if (xyChecked != 10) return 69;
        }
        {
            int i;
            for (i = 0; i < 5; i++) { showPage(i); if ((int)SendMessageW(ui(100), TABGET, 0, 0) != i) return 10 + i; }
            for (i = 0; i < 5; i++) if (!ui(400 + i) || !ui(430 + i)) return 20;
        }
        {
            wchar_t hdr[160];
            GetWindowTextW(ui(104), hdr, 160);
            if (!wcsstr(hdr, L"1.15.09") || (!wcsstr(hdr, L"Charging") && !wcsstr(hdr, L"充电中")) ||
                !wcsstr(hdr, L"0x01") || (!wcsstr(hdr, L"S1:1.15") && !wcsstr(hdr, L"槽1:1.15"))) return 70;
        }
        if (!collect() || job.stagesChanged || choice(202) != 4 || !ui(512) || !ui(216)) return 21;
        /* P1-09 & P1-D: activeStage differs from stored table[1]=5; shrinking 5->3 must yield valid active=2 */
        state.table[1] = 5; state.activeStage = 2; render();
        if (pendingActive != 2 || !SendMessageW(ui(301), BM_GETCHECK, 0, 0)) return 75;
        choose(215, 2); handleControl(215, CBN_SELCHANGE); /* shrink 5 -> 3 while activeDirty==0 */
        if (!collect() || !job.stagesChanged || job.activeOnly ||
            job.desiredTable[2] != 3 || job.desiredTable[1] != 2) return 84;
        state.table[1] = 2; clearChanges(); render();
        /* Active stage only change sets activeOnly=1 (uses 04:00) */
        handleControl(300, BN_CLICKED);
        if (!collect() || !job.stagesChanged || !job.activeOnly || job.desiredTable[1] != 1) return 71;
        clearChanges(); render();
        /* P1-05 & P1-B: DPI change resets FPS; even if Phase 1 later fails, drifted sensor target is preserved in draft */
        integerText(420, 1234);
        if (!collect() || !job.stagesChanged || job.changed[2]) return 76;
        if (!reconcileSensorTargetsAfterModeChange(simulateResetFpsRead) || !job.changed[2] || job.desired[2] != 4) return 77;
        job.modeChanged = 1; job.failed = 1; state.value[2] = 6;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.keepMarks[2] || savedDraft.keyVal[2] != 4) return 85;
        state.value[2] = 4; savedDraft.active = 0; clearChanges(); render();
        /* P1-06 & P1-C: Map draft saved by logical ID; reconnect requests mapping reload and restores by ID */
        mapDirty = 1; mapLayer = 1; mapTarget = 2; mapDonor = 3;
        if (!collect() || !job.copyMap) return 78;
        job.failed = 1; job.mapSucceeded = 0;
        captureUnconfirmedDraft(&job);
        {
            Job rej = {0};
            prepareReconnectDraftJob(&rej);
            if (!rej.needReadMapping || wcscmp(rej.draftPath, selectedPath) != 0) return 86;
        }
        state.mapOK[0] = state.mapOK[1] = 0; clearChanges(); render();
        restoreSavedDraftIfMatching();
        if (mapDirty) return 87; /* cannot restore before mapping is reloaded */
        state.mapOK[0] = state.mapOK[1] = 1; /* after perform() reloads both layers on reconnect */
        restoreSavedDraftIfMatching();
        if (!mapDirty || mapLayer != 1 || mapTarget != 2 || mapDonor != 3) return 79;
        savedDraft.active = 0; clearChanges(); render();
        /* P1-04 & P1-A: Wireless rate persistence survives same-device offline scan (state.pid==0) and rateStoredOK==0 */
        ratePersistPending = 1; ratePersistTarget = 1000;
        state.pid = 0; state.fwOK = 0; state.rateStoredOK = 0;
        syncRatePersistState(NULL, 1);
        if (!ratePersistPending || ratePersistTarget != 1000) return 91;
        state.pid = 0xc1; state.fwOK = 1; state.rateStoredOK = 0;
        syncRatePersistState(NULL, 1); render();
        if (!IsWindowEnabled(ui(106)) || !collect() || !job.changed[0] || job.desired[0] != 1000) return 80;
        state.rateStoredOK = 1; state.rateStored = 1000; syncRatePersistState(NULL, 1);
        if (ratePersistPending) return 88;
        ratePersistPending = 1; ratePersistTarget = 1000; syncRatePersistState(NULL, 0);
        if (ratePersistPending) return 92;
        clearChanges(); render();
        /* P1-B: Partial polling failure (runtime changed, persist failed) still preserves drifted sensor target */
        choose(200, 6); handleControl(200, CBN_SELCHANGE); /* 8000 Hz */
        if (!collect() || !job.changed[0] || job.stagesChanged || !job.hasTarget[2]) return 93;
        job.modeChanged = 1; job.failed = 1; job.succeeded[0] = 0; state.value[2] = 6;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.keepMarks[0] || !savedDraft.keepMarks[2] || savedDraft.keyVal[2] != 4) return 94;
        state.value[2] = 4; savedDraft.active = 0; clearChanges(); render();
        /* P1-E: Stale DONE message from previous generation must not prematurely finish active job */
        busy = 1; activeGen = 2; InterlockedExchange(&doneGen, 0);
        SendMessageW(w, DONE, 0, (LPARAM)1);
        if (!busy) return 89;
        busy = 0; activeGen = 0;
        /* P1-07 + P2: Dialog-open hotplug flushes when closed AND timer 9 executes status update when edits pending */
        offline = 0; dialogOpen = 1;
        SendMessageW(w, WM_DEVICECHANGE, 7, 0);
        if (!changePending) return 81;
        dialogOpen = 0; flushPendingDeviceChange();
        if (changePending) return 82;
        marks[8] = 1;
        SendMessageW(w, WM_TIMER, 9, 0);
        {
            wchar_t st[160];
            GetWindowTextW(ui(105), st, 160);
            if (!wcsstr(st, L"Device list changed") && !wcsstr(st, L"设备列表已变化")) return 90;
        }
        marks[8] = 0; offline = 1;
        /* Manual selection of Custom/Unlisted reverts cleanly (P2-01) */
        choose(202, FPS_PRESET_COUNT); handleControl(202, CBN_SELCHANGE);
        if (choice(202) != 4 || marks[2]) return 83;
        /* Existing CPI, language, LOD, stage, profile, timing checks */
        integerText(420, 1234);
        if (!collect() || !job.stagesChanged || job.activeOnly || stageValue(job.desiredTable, 0, 0) != 1234) return 22;
        if (stageValue(state.table, 0, 0) != 400) return 23;
        handleControl(103, BN_CLICKED);
        if (!collect() || !job.stagesChanged || stageValue(job.desiredTable, 0, 0) != 1234) return 25;
        choose(201, 3); handleControl(201, CBN_SELCHANGE);
        if (!collect() || job.changed[1] || !job.changed[10]) return 26;
        clearChanges(); zh = !zh; rebuild();
        if (!ui(106) || choice(201) != 1 || !collect()) return 24;
        /* Custom/Unlisted readable value (-1) must not block Export */
        state.value[2] = -1; render();
        if (choice(202) != FPS_PRESET_COUNT || !collect() || job.changed[2]) return 72;
        state.value[2] = 4; render();
        /* Scheme B: Curve Canvas, 4 mode names, 0B:12 threshold, 5-node custom curve & draft recovery */
        showPage(1);
        if (!ui(217) || !ui(218) || !ui(219)) return 95;
        {
            RECT cr, cb;
            GetWindowRect(ui(212), &cb);
            GetWindowRect(ui(217), &cr);
            if (cb.right >= cr.left) return 96;
        }
        choose(212, 3); handleControl(212, CBN_SELCHANGE);
        if (!IsWindowEnabled(ui(218)) || !IsWindowEnabled(ui(219))) return 97;
        integerText(218, 24);
        pendingNodes[0] = 1.00f; pendingNodes[1] = 1.15f; pendingNodes[2] = 1.35f;
        pendingNodes[3] = 1.65f; pendingNodes[4] = 2.00f;
        curveEvalFromNodes(pendingNodes, pendingCurve); curveDirty = 1;
        if (!collect() || !job.threshChanged[3] || job.desiredThresh[3] != 24 ||
            !job.curveChanged || job.desiredCurve[249] < 1.99f || job.desiredCurve[0] > 1.01f) return 98;
        job.failed = 1; job.threshSucceeded[3] = 0; job.curveSucceeded = 0;
        captureUnconfirmedDraft(&job);
        clearChanges(); render();
        restoreSavedDraftIfMatching();
        if (!threshDirty[3] || pendingThresh[3] != 24 || !curveDirty || pendingCurve[249] < 1.99f) return 99;
        savedDraft.active = 0;
        handleControl(219, BN_CLICKED);
        if (!curveDirty || pendingCurve[249] < 0.99f || pendingCurve[249] > 1.01f) return 100;
        /* P1-04: Unread custom curve disables editing/reset and refuses curve submission */
        state.customCurveOK = 0; clearChanges(); render();
        choose(212, 3); handleControl(212, CBN_SELCHANGE);
        if (customCurveAvailable() || IsWindowEnabled(ui(219))) return 101;
        handleControl(219, BN_CLICKED);
        if (curveDirty || !collect() || job.curveChanged) return 102;
        state.customCurveOK = 1;
        clearChanges(); render(); showPage(0);
        choose(216, 3); handleControl(216, CBN_SELCHANGE);
        if (!collect() || !job.changed[14] || job.desired[14] != 3) return 73;
        clearChanges(); render();
        /* Verify new Rest Deadzone (220/key15), High-DPI Smooth (221/key16) & Landing Smooth (205/key5) */
        if (!ui(220) || !ui(221)) return 103;
        choose(220, 0); handleControl(220, CBN_SELCHANGE);
        choose(221, 2); handleControl(221, CBN_SELCHANGE);
        choose(205, 1); handleControl(205, CBN_SELCHANGE);
        if (!collect() || !job.changed[15] || job.desired[15] != 0 ||
            !job.changed[16] || job.desired[16] != 2 || !job.changed[5] || job.desired[5] != 1) return 104;
        /* P2-2: Language switch preserves key 15 & 16 selections */
        handleControl(103, BN_CLICKED);
        if (choice(220) != 0 || choice(221) != 2) return 105;
        handleControl(103, BN_CLICKED);
        if (choice(220) != 0 || choice(221) != 2) return 106;
        /* P1-2: Final readback drift rejects confirmation, decrements applied, and keeps draft (key 15 & 16) */
        job.failed = 0; job.applied = 3;
        job.succeeded[15] = 1; job.succeeded[16] = 1; job.succeeded[5] = 1;
        state.value[15] = 1; /* drifted away from desired 0 */
        state.value[16] = 0; /* drifted away from desired 2 */
        state.value[5] = 1;
        if (verifyFinalApplySnapshot(&job) || job.succeeded[15] || job.succeeded[16] || job.applied != 1) return 107;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.active || !savedDraft.keepMarks[15] || !savedDraft.keepMarks[16] || savedDraft.keepMarks[5]) return 108;
        /* P1-1: Reconnect on stock firmware keeps sensor drafts dormant without marking or scheduling */
        clearChanges(); state.hook = 0; state.valid[15] = 0; state.valid[16] = 0; render();
        restoreSavedDraftIfMatching();
        if (marks[15] || marks[16] || !savedDraft.keepMarks[15] || !savedDraft.keepMarks[16] ||
            !collect() || job.changed[15] || job.changed[16] || job.hasTarget[15] || job.hasTarget[16]) return 109;
        /* P1-1: Applying an unrelated native setting preserves dormant sensor drafts even if Hook recovers */
        integerText(208, 600); handleControl(208, EN_CHANGE);
        if (!collect() || !job.changed[8] || job.changed[15] || job.changed[16]) return 111;
        job.before.hook = 0; job.before.valid[15] = 0; job.before.valid[16] = 0;
        state.hook = 1; state.valid[15] = 1; state.valid[16] = 1;
        retainDormantSensorDrafts(&job);
        if (!savedDraft.active || !savedDraft.keepMarks[15] || !savedDraft.keepMarks[16]) return 112;
        clearChanges(); state.value[15] = 1; state.value[16] = 0; render();
        restoreSavedDraftIfMatching();
        if (!marks[15] || !marks[16] || choice(220) != 0 || choice(221) != 2) return 121;
        /* Reverse case: once Hook is active at apply start and user manually reverts key 15/16, do NOT resurrect old draft */
        job.before.hook = 1; job.before.valid[15] = 1; job.before.valid[16] = 1;
        retainDormantSensorDrafts(&job);
        if (savedDraft.active || savedDraft.keepMarks[15] || savedDraft.keepMarks[16]) return 125;
        /* Re-seed dormant draft for stock failure test */
        savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
        savedDraft.keepMarks[15] = 1; savedDraft.keyVal[15] = 0;
        savedDraft.keepMarks[16] = 1; savedDraft.keyVal[16] = 2;
        job.before.hook = 0; job.before.valid[15] = 0; job.before.valid[16] = 0;
        state.hook = 0; state.valid[15] = 0; state.valid[16] = 0;
        marks[8] = 1; job.failed = 1; job.succeeded[8] = 0;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.active || !savedDraft.keepMarks[8] || !savedDraft.keepMarks[15] || !savedDraft.keepMarks[16]) return 113;
        /* Reconnect with livehook active restores dormant key 15 & 16 drafts cleanly */
        clearChanges(); state.hook = 1; state.valid[15] = 1; state.valid[16] = 1;
        state.value[15] = 1; state.value[16] = 0; render();
        restoreSavedDraftIfMatching();
        if (!marks[15] || !marks[16] || choice(220) != 0 || choice(221) != 2 ||
            !collect() || !job.changed[15] || job.desired[15] != 0 ||
            !job.changed[16] || job.desired[16] != 2) return 110;
        /* P1-2: Final disconnect clears succeeded (including mapSucceeded) so captureUnconfirmedDraft keeps all edits */
        job.applied = 3; job.succeeded[15] = 1; job.succeeded[16] = 1; job.copyMap = 1; job.mapSucceeded = 1;
        state.fwOK = 0;
        if (verifyFinalApplySnapshot(&job) || job.succeeded[15] || job.succeeded[16] || job.mapSucceeded || job.applied != 0) return 114;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.active || !savedDraft.keepMarks[15] || !savedDraft.keepMarks[16] || !savedDraft.hasMapDraft) return 115;
        state.fwOK = 1; savedDraft.active = 0;
        /* P1-2: Final Hook loss after modeChanged preserves tracked unmodified sensor target */
        clearChanges(); state.hook = 1; state.valid[15] = 1; state.value[15] = 1; render();
        integerText(208, 450); handleControl(208, EN_CHANGE);
        if (!collect()) return 116;
        job.before.hook = 1; job.modeChanged = 1; job.hasTarget[15] = 1; job.wantTarget[15] = 1;
        state.hook = 0; state.valid[15] = 0;
        if (verifyFinalApplySnapshot(&job)) return 116;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.active || !savedDraft.keepMarks[15] || savedDraft.keyVal[15] != 1) return 116;
        state.hook = 1; state.valid[15] = 1; savedDraft.active = 0;
        /* P1-2: activeOnly with unread activeStage, wireless rate -> re-arms ratePersistPending, asymmetric LOD mode restore */
        memset(&job, 0, sizeof job);
        job.stagesChanged = 1; job.activeOnly = 1; job.stagesSucceeded = 1; job.applied = 1;
        job.desiredTable[1] = 2;
        state.stagesOK = 1; state.table[1] = 2; state.activeStageOK = 0; state.activeStage = 1;
        if (verifyFinalApplySnapshot(&job) || job.stagesSucceeded || job.applied != 0) return 117;
        state.activeStageOK = 1; state.activeStage = 2;
        memset(&job, 0, sizeof job);
        job.action = APPLY_CONFIG; job.changed[0] = 1; job.desired[0] = 4000; job.succeeded[0] = 1; job.applied = 1;
        state.pid = 0xc1; state.valid[0] = 1; state.value[0] = 4000; state.rateStoredOK = 0; ratePersistPending = 0;
        if (verifyFinalApplySnapshot(&job) || job.succeeded[0] || job.applied != 0) return 118;
        syncRatePersistState(&job, 1);
        if (!ratePersistPending || ratePersistTarget != 4000) return 122;
        /* Retry wireless rate succeeds with matching runtime & stored readback -> verify succeeds & clears pending */
        job.succeeded[0] = 1; job.applied = 1;
        state.rateStoredOK = 1; state.rateStored = 4000; state.value[0] = 4000;
        if (!verifyFinalApplySnapshot(&job) || !job.succeeded[0] || job.applied != 1) return 124;
        syncRatePersistState(&job, 1);
        if (ratePersistPending || ratePersistTarget != 0) return 124;
        clearPresetRollbackFailed();
        if (lastPresetRollbackFailed()) return 126;
        state.rateStoredOK = 1; state.rateStored = 1000; state.value[0] = 1000;
        memset(&job, 0, sizeof job);
        job.changed[10] = 1; job.desired[10] = 0x0603; job.succeeded[10] = 1; job.applied = 1;
        state.valid[10] = 1; state.value[10] = 0x0603; state.valid[1] = 1; state.value[1] = 1;
        if (verifyFinalApplySnapshot(&job) || job.succeeded[10] || job.applied != 0) return 119;
        choose(201, 3); marks[10] = 1; setLodPairUI(6, 3);
        captureUnconfirmedDraft(&job);
        clearChanges(); choose(201, 1); render();
        restoreSavedDraftIfMatching();
        if (choice(201) != 3 || !marks[1] || !marks[10]) return 123;
        /* P1-1: Switching asymmetric LOD back to symmetric clears marks[10] so unrelated failure won't revert to asymmetric */
        choose(201, 1); handleControl(201, CBN_SELCHANGE);
        if (marks[10]) return 127;
        memset(&job, 0, sizeof job); job.before = state; job.failed = 1;
        captureUnconfirmedDraft(&job);
        if (savedDraft.keepMarks[10]) return 127;
        savedDraft.active = 0;
        /* P1-2: Wireless runtime != stored does NOT auto-schedule key 0 when user did not edit rate and no retry pending */
        clearChanges(); ratePersistPending = 0;
        state.pid = 0xc1; state.valid[0] = 1; state.value[0] = 1000; state.rateStoredOK = 1; state.rateStored = 2000;
        render();
        integerText(208, 420); handleControl(208, EN_CHANGE);
        if (!collect() || !job.changed[8] || job.changed[0]) return 128;
        state.rateStored = 1000;
        /* P1-3: Final readback verifies copyMap by dual-layer logical IDs */
        memset(&job, 0, sizeof job);
        job.before = state; job.copyMap = 1; job.layer = 1; job.targetRow = 0; job.sourceRow = 1;
        job.mapSucceeded = 1; job.applied = 1;
        state.mapOK[0] = state.mapOK[1] = 1;
        if (verifyFinalApplySnapshot(&job) || job.mapSucceeded || job.applied != 0) return 129;
        memcpy(state.records[1][0], job.before.records[1][1], 7);
        job.mapSucceeded = 1; job.applied = 1;
        if (!verifyFinalApplySnapshot(&job) || !job.mapSucceeded || job.applied != 1) return 129;
        memcpy(state.records[1][0], job.before.records[1][0], 7);
        /* P1-4: Dormant stage/threshold/curve drafts survive unrelated apply when unread at apply start */
        savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
        savedDraft.hasStageDraft = 1; savedDraft.keepCount = 3;
        savedDraft.keepThreshDirty[2] = 1; savedDraft.keepThresh[2] = 18;
        savedDraft.hasCurveDraft = 1;
        memset(&job, 0, sizeof job); job.before.stagesOK = 0; job.before.threshOK[2] = 0; job.before.customCurveOK = 0;
        retainDormantSensorDrafts(&job);
        if (!savedDraft.active || !savedDraft.hasStageDraft || !savedDraft.keepThreshDirty[2] || !savedDraft.hasCurveDraft) return 130;
        savedDraft.active = 0;
        /* P2-1: Unlisted native landing smooth (-1) displays Mode default placeholder without blocking collect */
        clearChanges(); state.value[5] = -1; render();
        if (choice(205) != LANDING_PRESET_COUNT || !collect() || job.changed[5]) return 131;
        /* P2-5: Short 00:81 version (fw[79]==0) formats major.minor without patch byte */
        {
            wchar_t fwTxt[128] = L"";
            state.fw[79] = 0; render();
            GetWindowTextW(ui(104), fwTxt, 128);
            if (!wcsstr(fwTxt, L"1.15 ") || wcsstr(fwTxt, L"1.15.09")) return 132;
            state.fw[79] = 1;
        }
        /* P1-1 (round 2): ratePersistPending retry uses ratePersistTarget (4000) even when UI combo reset to 1000 */
        clearChanges();
        state.pid = 0xc1; state.valid[0] = 1; state.value[0] = 1000; state.rateStoredOK = 1; state.rateStored = 1000;
        ratePersistPending = 1; ratePersistTarget = 4000;
        render();
        if (!collect() || !job.changed[0] || job.desired[0] != 4000) return 133;
        ratePersistPending = 0; ratePersistTarget = 0;
        /* P1-2 (round 2): Single-layer mapping read refuses mapDirty / copyMap */
        clearChanges(); state.mapOK[0] = 0; state.mapOK[1] = 1; maps();
        choose(510, 1); SendMessageW(ui(511), LB_SETCURSEL, 0, 0); choose(513, 1);
        handleControl(513, CBN_SELCHANGE);
        if (mapDirty || !collect() || job.copyMap) return 134;
        /* P1-3 (round 2): restoreMapDraftOnly restores dormant map draft after MAPPING read without wiping marks[8] */
        marks[8] = 1;
        savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
        savedDraft.hasMapDraft = 1; savedDraft.keepMapLayer = 1;
        savedDraft.keepMapTargetId = state.ids[1][0]; savedDraft.keepMapDonorId = state.ids[1][1];
        state.mapOK[0] = 1; state.mapOK[1] = 1;
        restoreMapDraftOnly();
        if (!mapDirty || !marks[8] || mapTarget != 0 || mapDonor != 1) return 135;
        savedDraft.active = 0; clearChanges();
        /* P1 (final): Dormant map draft survives when target layer is OK but other layer is unreadable */
        savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, selectedPath, 512);
        savedDraft.hasMapDraft = 1; savedDraft.keepMapLayer = 1;
        savedDraft.keepMapTargetId = state.ids[1][0]; savedDraft.keepMapDonorId = state.ids[1][1];
        memset(&job, 0, sizeof job); job.before.mapOK[0] = 0; job.before.mapOK[1] = 1;
        retainDormantSensorDrafts(&job);
        if (!savedDraft.active || !savedDraft.hasMapDraft) return 137;
        captureUnconfirmedDraft(&job);
        if (!savedDraft.active || !savedDraft.hasMapDraft) return 137;
        savedDraft.active = 0; clearChanges();
        /* P2-2 (round 2): Offline mouse still displays receiver dual-slot (00:BA) vs compat conn (00:B8) */
        {
            wchar_t rxTxt[128] = L"";
            online = 0; state.pid = 0xc1; state.rxOK = 1; state.rxSlots = 2; state.rxConn = 1;
            render();
            GetWindowTextW(ui(104), rxTxt, 128);
            if (!wcsstr(rxTxt, L"Slots 0x02") && !wcsstr(rxTxt, L"双槽 0x02")) return 136;
            state.rxSlots = -1; render();
            GetWindowTextW(ui(104), rxTxt, 128);
            if (!wcsstr(rxTxt, L"Conn 0x01") && !wcsstr(rxTxt, L"连接 0x01")) return 136;
            online = 1; state.rxSlots = 1;
        }
        state.value[16] = 0; state.value[5] = 0;
        clearChanges(); state.value[2] = 4; render();
        /* T01: DPI change resets keys 2/5/15/16 -> all four rescheduled with original targets */
        state.value[2] = 4; state.value[5] = 3; state.value[15] = 0; state.value[16] = 2;
        clearChanges(); render();
        integerText(420, 1234);
        if (!collect() || !job.stagesChanged ||
            job.changed[2] || job.changed[5] || job.changed[15] || job.changed[16]) return 138;
        if (!reconcileSensorTargetsAfterModeChange(simulateResetMultiSensorRead) ||
            !job.changed[2] || job.desired[2] != 4 ||
            !job.changed[5] || job.desired[5] != 3 ||
            !job.changed[15] || job.desired[15] != 0 ||
            !job.changed[16] || job.desired[16] != 2) return 138;
        /* T02: Polling rate change resets keys 5/15/16 -> all three rescheduled */
        clearChanges(); render();
        choose(200, 6); handleControl(200, CBN_SELCHANGE); /* 8000 Hz */
        if (!collect() || !job.changed[0] || job.stagesChanged) return 139;
        if (!reconcileSensorTargetsAfterModeChange(simulateResetMultiSensorRead) ||
            !job.changed[5] || job.desired[5] != 3 ||
            !job.changed[15] || job.desired[15] != 0 ||
            !job.changed[16] || job.desired[16] != 2) return 139;
        /* T03 + P2-02: Unlisted (-1) keys 5/15/16 display read-only placeholder, never guess/overwrite on DPI change,
           and manual placeholder selection reverts cleanly */
        state.value[5] = -1; state.value[15] = -1; state.value[16] = -1;
        clearChanges(); render();
        if (choice(205) != LANDING_PRESET_COUNT ||
            choice(220) != DEADZONE_PRESET_COUNT ||
            choice(221) != HIGHDPI_PRESET_COUNT) return 143;
        integerText(420, 1234);
        if (!collect() || job.hasTarget[5] || job.hasTarget[15] || job.hasTarget[16] ||
            job.changed[5] || job.changed[15] || job.changed[16]) return 140;
        if (!reconcileSensorTargetsAfterModeChange(simulateResetMultiSensorRead) ||
            job.changed[5] || job.changed[15] || job.changed[16]) return 140;
        state.value[5] = 0; state.value[15] = 1; state.value[16] = 2;
        clearChanges(); render();
        choose(220, DEADZONE_PRESET_COUNT); handleControl(220, CBN_SELCHANGE);
        choose(221, HIGHDPI_PRESET_COUNT); handleControl(221, CBN_SELCHANGE);
        if (choice(220) != 1 || marks[15] || choice(221) != 2 || marks[16]) return 143;
        /* T09: Language roundtrip preserves pending edits & targets for keys 5, 15, 16 */
        state.value[5] = 0; state.value[15] = 1; state.value[16] = 0;
        clearChanges(); render();
        choose(205, 3); handleControl(205, CBN_SELCHANGE);
        choose(220, 0); handleControl(220, CBN_SELCHANGE);
        choose(221, 2); handleControl(221, CBN_SELCHANGE);
        handleControl(103, BN_CLICKED);
        handleControl(103, BN_CLICKED);
        if (choice(205) != 3 || choice(220) != 0 || choice(221) != 2 ||
            !marks[5] || !marks[15] || !marks[16] || !collect() ||
            !job.changed[5] || job.desired[5] != 3 ||
            !job.changed[15] || job.desired[15] != 0 ||
            !job.changed[16] || job.desired[16] != 2) return 141;
        /* T10: Closed-state geometry check for 220/221 against row above (209/216), each other, and Tab bottom */
        {
            RECT r209, r216, r220, r221, rTab;
            showPage(1);
            GetWindowRect(ui(209), &r209);
            GetWindowRect(ui(216), &r216);
            GetWindowRect(ui(220), &r220);
            GetWindowRect(ui(221), &r221);
            GetWindowRect(ui(100), &rTab);
            if (r220.top <= r209.bottom || r221.top <= r216.bottom ||
                r220.right >= r221.left ||
                r220.bottom >= rTab.bottom || r221.bottom >= rTab.bottom) return 142;
            showPage(0);
        }
        state.value[5] = 0; state.value[15] = 1; state.value[16] = 0; state.value[2] = 4;
        clearChanges(); render();
        if (!testProfileRoundtrip()) return 74;
        {
            wchar_t text[180]; LARGE_INTEGER now; int k;
            QueryPerformanceCounter(&now); used = head = 101;
            for (k = 0; k < 101; k++) arrival[k] = now.QuadPart - (100 - k) * (frequency.QuadPart / 1000);
            timingSummary(text, sizeof(text) / sizeof(wchar_t));
            if (!wcsstr(text, L"1000 Hz") || !wcsstr(text, L"1.000 ms")) return 27;
        }
        /* Guardrails 1-3 offline self-test */
        {
            wchar_t mtxName[96];
            int dup1 = -1, dup2 = -1;
            formatArray(mtxName, L"Local\\ViperConfig_SelfTest_%lu_%lu", (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
            HANDLE m1 = acquireSingleInstanceMutex(mtxName, &dup1);
            HANDLE m2 = acquireSingleInstanceMutex(mtxName, &dup2);
            if (!m1 || dup1 != 0 || !m2 || dup2 != 1) {
                if (m2) CloseHandle(m2);
                if (m1) CloseHandle(m1);
                return 247;
            }
            CloseHandle(m2); CloseHandle(m1);
            if (isRazerConflictProcessTier(L"RazerAppEngine.exe") != 2 ||
                isRazerConflictProcessTier(L"GameManagerService3.exe") != 1 ||
                isRazerConflictProcessName(L"ViperConfig.exe") ||
                !shouldConfirmSynapseWrite(L"RazerAppEngine.exe", 2, 0) ||
                shouldConfirmSynapseWrite(L"RazerAppEngine.exe", 2, 1))
                return 250;
            {
                struct { RAZER_DEV_BROADCAST_DEVICEINTERFACE_W hdr; wchar_t pad[64]; } ev;
                memset(&ev, 0, sizeof(ev));
                ev.hdr.dbcc_size = sizeof(ev);
                ev.hdr.dbcc_devicetype = 5;
                ev.hdr.dbcc_classguid = RAZER_GUID_HID;
                offline = 0; dialogOpen = 1; changePending = 0;
                lstrcpyW(ev.hdr.dbcc_name, L"\\\\?\\HID#VID_046D&PID_C094#1");
                SendMessageW(w, WM_DEVICECHANGE, 0x8000, (LPARAM)&ev);
                if (changePending != 0) { changePending = 0; dialogOpen = 0; offline = 1; return 253; }
                lstrcpyW(ev.hdr.dbcc_name, L"\\\\?\\HID#VID_1532&PID_00C1#1");
                SendMessageW(w, WM_DEVICECHANGE, 0x8000, (LPARAM)&ev);
                if (changePending != 1) { changePending = 0; dialogOpen = 0; offline = 1; return 255; }
                changePending = 0; dialogOpen = 0; hotplugFastPending = 0; hotplugScanActive = 0; offline = 1;
            }
        }
        {
            int r1 = testRound1OrdinaryRegressions(w);
            if (r1) return r1;
            int r2 = testRound2CloseoutRegressions();
            if (r2) return r2;
            if (!noDeviceSession || blockedMockJob) return 188;
        }
        DestroyWindow(w); return 0;
    }
    ShowWindow(w, show); UpdateWindow(w);
    if (offline) status(tr(L"Offline preview • sample settings", L"离线预览 · 示例配置"));
    else refresh(NULL, SCAN);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
        if (msg.message==WM_KEYDOWN && msg.wParam==VK_F1) suiteInfo();
        else if (msg.message==WM_KEYDOWN && msg.wParam==VK_F2) suiteDiff();
        else if (offline && msg.message==WM_KEYDOWN && msg.wParam==VK_F3) {
            int dpi=layoutOverrideDpi==120 ? 144 : layoutOverrideDpi==144 ? 96 : 120;
            RECT anchor;
            GetWindowRect(w,&anchor);
            SendMessageW(w,0x02E0,MAKEWPARAM(dpi,dpi),(LPARAM)&anchor);
        }
        else if (msg.message==WM_KEYDOWN && msg.wParam==0x44 && (GetKeyState(VK_CONTROL)&0x8000) && (GetKeyState(VK_SHIFT)&0x8000)) suiteDiagnostic();
        else if (!IsDialogMessageW(w, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (!offline) disconnectDevice();
    if (instanceMutex) CloseHandle(instanceMutex);
    return 0;
}
