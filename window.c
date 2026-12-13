#include "profile.c"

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

static void rebuild(void) {
    registerCurveCanvas();
    rendering = 1; buildLayout(root, zh); options(); render(); showPage(page);
}

static void fakeDevice(void) {
    int k;
    int demoValues[KEYS] = {1000, 1, 4, 0, 0, 1, 0, 0, 300, 10, 0x0603, 0, 0, 1, 1};
    unsigned char sample[] = {1, 15, 9};
    memcpy(state.fw, sample, 3);
    state.battery = 100; state.charge = 1; state.rxConn = 1;
    for (k = 0; k < 4; k++) { state.threshOK[k] = 1; state.thresh[k] = k == 2 ? 10 : 0; }
    state.customCurveOK = 1;
    for (k = 0; k < CURVE_POINTS; k++) state.customCurve[k] = 1.0f;
    state.rxOK = 1; state.rx[0] = 1; state.rx[1] = 14; state.rx[2] = 0;
    state.pid = 0xc1; state.hook = 1; state.stagesOK = state.fwOK = online = 1;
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
}

static const wchar_t *connectionStatus(int wirelessNoReply) {
    if (online) {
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

static void captureUnconfirmedDraft(const Job *doneJob) {
    int i, any = 0;
    int editIDs[5] = {207, 208, 209, 210, 211};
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
    for (i = 0; i < 5; i++) GetWindowTextW(ui(editIDs[i]), savedDraft.editText[i], 32);
    for (i = 0; i < KEYS; i++) {
        int driftedSensor = doneJob->modeChanged && needsSensorHook(i) && doneJob->hasTarget[i] &&
                            (!state.valid[i] || state.value[i] != doneJob->wantTarget[i]);
        if ((marks[i] && !doneJob->succeeded[i]) || driftedSensor) {
            savedDraft.keepMarks[i] = 1;
            if (driftedSensor && !marks[i]) {
                savedDraft.keyVal[i] = doneJob->wantTarget[i];
            } else if (i == 0) {
                int sel = choice(200);
                savedDraft.keyVal[i] = sel >= 0 ? (int)SendMessageW(ui(200), CB_GETITEMDATA, sel, 0) : -1;
            } else if (i != 7 && i != 8 && i != 9 && i != 10) {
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
    savedDraft.active = any;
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
        marks[i] = 1;
        if (i == 7 || i == 8 || i == 9) SetWindowTextW(ui(keyToId(i)), savedDraft.editText[i - 7]);
        else if (i == 10) { SetWindowTextW(ui(210), savedDraft.editText[3]); SetWindowTextW(ui(211), savedDraft.editText[4]); }
        else if (i == 0) {
            if (savedDraft.keyVal[0] > 0) selectValue(0, savedDraft.keyVal[0], 1);
        } else if (savedDraft.keyVal[i] >= 0) {
            choose(keyToId(i), savedDraft.keyVal[i]);
        }
    }
    if (savedDraft.hasMapDraft) {
        int l = savedDraft.keepMapLayer, tRow = -1, dRow = -1, j;
        choose(510, l);
        maps();
        if (state.mapOK[l]) {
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
    syncRatePersistState(&job, action == APPLY_CONFIG || sameDevice);
    if (action == MAPPING) {
        maps();
        status(state.mapOK[0] && state.mapOK[1]
            ? tr(L"Both layers read.", L"两层映射已读回。")
            : tr(L"Layer read incomplete.", L"按键层读取不完整。"));
    } else if (action == APPLY_CONFIG) {
        if (!job.failed && state.fwOK && !ratePersistPending) {
            savedDraft.active = 0;
            clearChanges(); render();
            formatArray(msg, tr(L"%d settings confirmed.", L"已回读确认 %d 项。"), job.applied);
        } else {
            captureUnconfirmedDraft(&job);
            clearChanges(); render();
            restoreSavedDraftIfMatching();
            if (!state.fwOK)
                formatArray(msg, tr(L"Device disconnected before final readback; unconfirmed edits kept.",
                                    L"最终读回前设备断开，未确认的编辑已保留。"));
            else
                formatArray(msg, tr(L"%d confirmed. Stopped at first failure; unapplied edits kept.",
                                    L"已确认 %d 项。遇到首个失败后已停止，未完成编辑已保留。"), job.applied);
        }
        status(msg);
    } else {
        clearChanges(); render();
        if (online && savedDraft.active && wcscmp(savedDraft.devicePath, selectedPath) == 0) {
            restoreSavedDraftIfMatching();
            status(tr(L"Device reconnected; unconfirmed edits restored.", L"设备已重连，未确认的编辑已恢复。"));
        } else {
            if (online) savedDraft.active = 0;
            status(connectionStatus(job.wirelessNoReply));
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

static void handleControl(int id, int event) {
    int key, row;
    if (rendering || busy) return;
    if (id == 106 && event == BN_CLICKED) {
        if (!collect()) { status(tr(L"Check the highlighted values first.", L"输入值超出范围，请先修正。")); return; }
        begin(APPLY_CONFIG); return;
    }
    if (id == 103 && event == BN_CLICKED) {
        int i, pos[11], target = mapTarget, donor = mapDonor, layer = choice(510), active = pendingActive;
        wchar_t edits[15][32];
        int editIDs[] = {207, 208, 209, 210, 211, 420, 421, 422, 423, 424, 430, 431, 432, 433, 434};
        int count = pendingCount;
        int comboIDs[] = {200, 201, 202, 203, 204, 205, 206, 212, 213, 214, 216};
        int keepTh[4], keepThD[4], keepCD = curveDirty;
        float keepC[CURVE_POINTS];
        memcpy(keepTh, pendingThresh, sizeof keepTh);
        memcpy(keepThD, threshDirty, sizeof keepThD);
        memcpy(keepC, pendingCurve, sizeof keepC);
        for (i = 0; i < 11; i++) pos[i] = choice(comboIDs[i]);
        for (i = 0; i < 15; i++) GetWindowTextW(ui(editIDs[i]), edits[i], 32);
        zh = !zh; rebuild(); rendering = 1;
        memcpy(pendingThresh, keepTh, sizeof pendingThresh);
        memcpy(threshDirty, keepThD, sizeof threshDirty);
        curveDirty = keepCD;
        memcpy(pendingCurve, keepC, sizeof pendingCurve);
        curveNodesFromTable(pendingCurve, pendingNodes);
        for (i = 0; i < 11; i++) choose(comboIDs[i], pos[i]);
        for (i = 0; i < 15; i++) {
            SetWindowTextW(ui(editIDs[i]), edits[i]);
            if (i >= 5) {
                int v;
                if (number(editIDs[i], 100, 35000, &v)) SendMessageW(ui(editIDs[i] - 20), TBSETPOS, 1, v);
            }
        }
        pendingActive = active; setStageCount(count);
        EnableWindow(ui(210), online && choice(201) == 3);
        EnableWindow(ui(211), online && choice(201) == 3);
        choose(510, layer); maps(); SendMessageW(ui(511), LB_SETCURSEL, target, 0); choose(513, donor);
        rendering = 0; syncCurveControlsForMode(); inputsChanged();
        status(offline ? tr(L"Offline preview", L"离线预览") : connectionStatus(job.wirelessNoReply));
        return;
    }
    if (id == 102 && event == BN_CLICKED) {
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
        mapDirty = mapLayer >= 0 && mapLayer <= 1 && state.mapOK[mapLayer] &&
                   mapTarget >= 0 && mapTarget < 8 && mapDonor >= 0 && mapDonor < 8 && mapDonor != mapTarget;
        inputsChanged(); return;
    }
    if (id == 512 && event == BN_CLICKED) {
        mapDirty = 0; mapTarget = mapDonor = -1; inputsChanged();
        if (offline) { maps(); return; }
        memset(&job, 0, sizeof job); job.before = state; begin(MAPPING); return;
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
    } else if (((id >= 200 && id <= 214) || id == 216) && (event == CBN_SELCHANGE || event == EN_CHANGE)) {
        if (id == 216) key = 14;
        else { key = id - 200; if (id == 211) key = 10; if (id >= 212) key = id - 201; }
        if (id == 202 && choice(202) >= FPS_PRESET_COUNT) {
            /* Custom/Unlisted is read-only: revert to original preset if one existed. */
            if (state.valid[2] && state.value[2] >= 0) {
                rendering = 1; choose(202, state.value[2]); rendering = 0;
            }
            marks[2] = 0;
            inputsChanged();
            return;
        }
        marks[key] = 1;
        if (id == 212) syncCurveControlsForMode();
        if (id == 201) {
            int asym = choice(201) == 3;
            EnableWindow(ui(210), asym); EnableWindow(ui(211), asym);
            if (asym) {
                if (!GetWindowTextLengthW(ui(210)) && !GetWindowTextLengthW(ui(211))) {
                    integerText(210, 2); integerText(211, 1);
                }
                marks[10] = 1;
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
    case WM_CREATE: root = w; rebuild(); return 0;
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
            if (busy || dialogOpen) changePending = 1;
            else SetTimer(w, 9, 600, NULL);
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
            if (busy || dialogOpen) changePending = 1;
            else if (!offline) {
                if (awaitingChange())
                    status(tr(L"Device list changed. Refresh after reviewing your edits.", L"设备列表已变化，请核对编辑后刷新。"));
                else refresh(selectedPath, SCAN);
            }
            return 0;
        }
        break;
    case DONE:
        tryFinish((LONG)lp);
        return 0;
    case WM_CLOSE: if (busy) { closing = 1; return 0; } DestroyWindow(w); return 0;
    case WM_DESTROY: stopTiming(); destroyLayout(); PostQuitMessage(0); return 0;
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

static int testCompatibility(void) {
    Snapshot saved = state; int savedLanguage = zh, ok;
    unsigned nativeMask = ((1u << KEYS) - 1u) & ~((1u << 2) | (1u << 3) | (1u << 4) | (1u << 5) | (1u << 12) | (1u << 13));
    zh = 1; state.hook = 0; compatibilityMask = 0;
    readAvailableSettings(&state, simulateRead); render();
    ok = compatibilityMask == nativeMask && IsWindowEnabled(ui(200)) && IsWindowEnabled(ui(201)) &&
         IsWindowEnabled(ui(206)) && IsWindowEnabled(ui(207)) && IsWindowEnabled(ui(208)) &&
         IsWindowEnabled(ui(209)) && IsWindowEnabled(ui(212)) && IsWindowEnabled(ui(216)) &&
         IsWindowEnabled(ui(512)) && IsWindowEnabled(ui(503)) && IsWindowEnabled(ui(420)) &&
         !IsWindowEnabled(ui(202)) && !IsWindowEnabled(ui(203)) && !IsWindowEnabled(ui(204)) &&
         !IsWindowEnabled(ui(205)) && !IsWindowEnabled(ui(213)) && !IsWindowEnabled(ui(214)) &&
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
    if (exportProfileToFile(path) != 1) return 0;
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || curveDirty ||
        memcmp(pendingCurve, nonlinear, sizeof nonlinear) != 0) goto out;

    /* Flatten device curve and verify re-importing restores the exact 250 floats without 5-node refit */
    for (i = 0; i < CURVE_POINTS; i++) state.customCurve[i] = 1.0f;
    render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !curveDirty ||
        memcmp(pendingCurve, nonlinear, sizeof nonlinear) != 0) goto out;

    /* P1-04: Unread curve skips imported curve cleanly and does not emit fake curve on export */
    state.customCurveOK = 0; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !skippedOpt || curveDirty) goto out;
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

    /* CRLF legacy 5-node profile + wired device skipping optional wireless receiver LED (key 14) */
    f = _wfopen(path, L"wb");
    if (!f) goto out;
    fprintf(f, "ViperProfile 1\r\nStages 2 2\r\n400 400\r\n1600 1600\r\nSetting 8 1800\r\nSetting 14 2\r\nCustomCurveNodes 100 120 150 200 250\r\n");
    fclose(f);
    state.pid = 0xc0; state.valid[14] = 0; render();
    if (!importProfileFromFile(path, &skipped, &skippedOpt) || !skippedOpt) goto out;
    ok = collect() && job.desiredTable[2] == 2 && job.desiredTable[1] == 2 &&
         job.changed[8] && job.desired[8] == 1800 && !job.changed[14] &&
         curveDirty && pendingCurve[249] >= 2.49f && pendingCurve[249] <= 2.51f;
out:
    DeleteFileW(path);
    state = saved; clearChanges(); render();
    return ok;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR commandLine, int show) {
    WNDCLASSW wc = {0}; MSG msg; RECT rect; HWND w;
    int selftest = strstr(commandLine, "--selftest") != NULL;
    HMODULE cc = LoadLibraryW(L"comctl32.dll"); void (WINAPI *init)(void);
    BOOL (WINAPI *aware)(void) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
    (void)prev;
    if (aware) aware();
    if (!cc) return 2;
    init = (void *)GetProcAddress(cc, "InitCommonControls");
    if (!init) return 2;
    init();
    offline = selftest || strstr(commandLine, "--preview") != NULL;
    zh = strstr(commandLine, "--en") == NULL && (GetUserDefaultUILanguage() & 1023) == 4;
    if (strstr(commandLine, "--zh")) zh = 1;
    if (offline) fakeDevice();
    QueryPerformanceFrequency(&frequency);
    wc.lpfnWndProc = windowProc; wc.hInstance = instance; wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512)); wc.lpszClassName = L"ViperOP1Config";
    if (!RegisterClassW(&wc)) return 3;
    SetRect(&rect, 0, 0, layoutWidth(), layoutHeight());
    {
        DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        AdjustWindowRect(&rect, style, FALSE);
        w = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName,
            offline ? L"Viper V3 Pro Configuration Tool — Offline Preview" : L"Viper V3 Pro Configuration Tool",
            style, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
            NULL, NULL, instance, NULL);
    }
    if (!w) return 4;
    if (selftest) {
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
            for (i = 0; i < 4; i++) { showPage(i); if ((int)SendMessageW(ui(100), TABGET, 0, 0) != i) return 10 + i; }
            for (i = 0; i < 5; i++) if (!ui(400 + i) || !ui(430 + i)) return 20;
        }
        {
            wchar_t hdr[160];
            GetWindowTextW(ui(104), hdr, 160);
            if (!wcsstr(hdr, L"1.15.09") || (!wcsstr(hdr, L"Charging") && !wcsstr(hdr, L"充电中")) ||
                !wcsstr(hdr, L"(0x01)")) return 70;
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
        state.mapOK[1] = 1; /* after perform() reloads mapping on reconnect */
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
        clearChanges(); state.value[2] = 4; render();
        if (!testProfileRoundtrip()) return 74;
        {
            wchar_t text[180]; LARGE_INTEGER now; int k;
            QueryPerformanceCounter(&now); used = head = 101;
            for (k = 0; k < 101; k++) arrival[k] = now.QuadPart - (100 - k) * (frequency.QuadPart / 1000);
            timingSummary(text, sizeof(text) / sizeof(wchar_t));
            if (!wcsstr(text, L"1000 Hz") || !wcsstr(text, L"1.000 ms")) return 27;
        }
        DestroyWindow(w); return 0;
    }
    ShowWindow(w, show); UpdateWindow(w);
    if (offline) status(tr(L"Offline preview • sample settings", L"离线预览 · 示例配置"));
    else refresh(NULL, SCAN);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
        if (!IsDialogMessageW(w, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (!offline) disconnectDevice();
    return 0;
}
