/* Host-only profile and UI regressions. Included by window.c, invoked only in --selftest. */
static int readFirstLineAscii(const wchar_t *path, char *out, size_t cap) {
    FILE *f = _wfopen(path, L"rb");
    size_t len;
    if (!f || !out || cap < 2) { if (f) fclose(f); return 0; }
    if (!fgets(out, (int)cap, f)) { fclose(f); return 0; }
    fclose(f);
    len = strlen(out);
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r')) out[--len] = 0;
    return 1;
}

static int parseProfileSimple(const wchar_t *path, int *ver, int *cnt, int *act,
                              int axes[5][2], int seen[KEYS], int vals[KEYS],
                              int thSeen[4], int thVals[4]) {
    int c250 = 0, nodesSeen = 0, nodes[5] = {0};
#if V3_ONLY
    return parseProfileFile(path, ver, cnt, act, axes, seen, vals, thSeen, thVals,
                            &c250, NULL, &nodesSeen, nodes);
#else
    char fam[24] = "";
    return parseProfileFile(path, ver, cnt, act, axes, seen, vals, thSeen, thVals,
                            &c250, NULL, &nodesSeen, nodes, fam);
#endif
}

/* Round-1 isolated ordinary-config & UI-mock regression suite (no HID/hardware). */
static int testRound1OrdinaryRegressions(HWND w) {
    Snapshot saved = state;
    SavedDraft prevDraft = savedDraft;
    Job savedJob = job, chk;
    int savedOnline = online, savedOffline = offline, savedZh = zh, savedPage = page;
    int savedPending = ratePersistPending, savedTarget = ratePersistTarget, savedDpi = layoutOverrideDpi;
    wchar_t dir[MAX_PATH], portPath[MAX_PATH], histPath[MAX_PATH], crafted[MAX_PATH];
    wchar_t histRoot[MAX_PATH], histSub[MAX_PATH], oldLocal[MAX_PATH] = L"";
    wchar_t diffBuf[1600], tb[32], st[160];
    DWORD oldLocalLen = GetEnvironmentVariableW(L"LOCALAPPDATA", oldLocal, MAX_PATH);
    int localSwapped = 0, rc = 0;
    char hdr[96], expectedHistHdr[64];
    int ver = 0, cnt = 0, act = 0, axes[5][2], seen[KEYS], vals[KEYS], thSeen[4], thVals[4];
    int sk = 0, skOpt = 0;
    const char *portableHdr = V3_ONLY ? "ViperProfile 2" : "RazerProfile 2";
    FILE *f;

    {
        DWORD len=GetTempPathW(MAX_PATH, dir);
        if (!len || len>=MAX_PATH-130 || oldLocalLen>=MAX_PATH) return 150;
        formatArray(histRoot,L"%lsmouse-ui-%lu-%lu",dir,(unsigned long)GetCurrentProcessId(),(unsigned long)GetTickCount());
        if (!CreateDirectoryW(histRoot,NULL)) return 150;
    }
    formatArray(portPath,L"%ls\\portable.tmp",histRoot);
    formatArray(histPath,L"%ls\\history.tmp",histRoot);
    formatArray(crafted,L"%ls\\input.tmp",histRoot);
    formatArray(histSub,L"%ls\\MouseSuiteHistory",histRoot);

    /* 1) Snapshot format: portable v2 vs internal MouseHistory v3, draft isolation & stored-rate priority */
    online = 1;
    state.fwOK = 1; state.stagesOK = 1; state.activeStageOK = 1;
    state.table[2] = 2; state.table[1] = 1; state.activeStage = 1;
    putStage(state.table, 0, 0, 800); putStage(state.table, 0, 1, 800);
    putStage(state.table, 1, 0, 1600); putStage(state.table, 1, 1, 1600);
    state.pid = 0x00C1;
#if !V3_ONLY
    state.hasDpiStages = 1; state.isWireless = 1; state.hasPollingV2 = 1;
    state.hasPollingV2Stored = 1; state.isBluetooth = 0; state.hasAsymLod = 1;
    state.spiAllowed = 1;
    state.fs.flags = 0;
#endif
    state.hook = 1;
    state.valid[0] = 1; state.value[0] = 1000; state.rateStoredOK = 1; state.rateStored = 4000;
    state.valid[1] = 1; state.value[1] = 1; state.valid[4] = 1; state.value[4] = 0;
    state.valid[5] = 1; state.value[5] = 0; state.valid[15] = 1; state.value[15] = 0;
    state.valid[16] = 1; state.value[16] = 0;
    state.threshOK[0] = 1; state.thresh[0] = 10;
    ratePersistPending = 0; ratePersistTarget = 0;
    clearChanges(); render();

    /* Stage pending UI drafts that must appear in portable export but NEVER leak into MouseHistory */
    if (!selectValue(0, 500, 1)) { rc = 151; goto done; }
    marks[0] = 1;
    integerText(420, 1250); stageDirty[0] = 1;
    choose(212, 0); handleControl(212, CBN_SELCHANGE);
    SetWindowTextW(ui(218), L"24"); handleControl(218, EN_CHANGE);

    if (exportProfileToFile(portPath) != 1 ||
        !readFirstLineAscii(portPath, hdr, sizeof hdr) || strcmp(hdr, portableHdr) != 0 ||
        !parseProfileSimple(portPath, &ver, &cnt, &act, axes, seen, vals, thSeen, thVals) ||
        ver != 2 || !seen[0] || vals[0] != 500 || cnt != 2 || axes[0][0] != 1250 ||
        !thSeen[0] || thVals[0] != 24) { rc = 151; goto done; }

    _snprintf(expectedHistHdr, sizeof expectedHistHdr, "MouseHistory 1 %d %04X", SUITE_PRODUCT, (unsigned)state.pid);
    if (writeProfile(histPath, 1) != 1 ||
        !readFirstLineAscii(histPath, hdr, sizeof hdr) || strcmp(hdr, expectedHistHdr) != 0 ||
        !parseProfileSimple(histPath, &ver, &cnt, &act, axes, seen, vals, thSeen, thVals) ||
        ver != 3 || !seen[0] || vals[0] != 4000 || cnt != 2 || axes[0][0] != 800 ||
        !thSeen[0] || thVals[0] != 10) { rc = 151; goto done; }

    /* Cross-edition MouseHistory & fwOK==0 must both be rejected */
    f = _wfopen(crafted, L"wb");
    if (!f) { rc = 152; goto done; }
    fprintf(f, "MouseHistory 1 %d %04X\nStages 0 0\nSetting 0 1000\n", (SUITE_PRODUCT == 1 ? 2 : 1), (unsigned)state.pid);
    fclose(f);
    if (importProfileFromFile(crafted, &sk, &skOpt) != 0) { rc = 152; goto done; }
    state.fwOK = 0;
    if (importProfileFromFile(histPath, &sk, &skOpt) != 0) { rc = 152; goto done; }
    state.fwOK = 1;

    /* Read-side ver==3 skips unlisted placeholder (Setting 5 999); portable ver==2 strictly rejects it */
    f = _wfopen(crafted, L"wb");
    if (!f) { rc = 153; goto done; }
    fprintf(f, "%s\nStages 0 0\nSetting 0 1000\nSetting 5 999\n", expectedHistHdr);
    fclose(f);
    sk = skOpt = 0;
    if (importProfileFromFile(crafted, &sk, &skOpt) != 1 || !skOpt || marks[5]) { rc = 153; goto done; }

    f = _wfopen(crafted, L"wb");
    if (!f) { rc = 153; goto done; }
    fprintf(f, "%s\nStages 0 0\nSetting 0 1000\nSetting 5 999\n", portableHdr);
    fclose(f);
    if (importProfileFromFile(crafted, &sk, &skOpt) != 0) { rc = 153; goto done; }

    /* Legacy ViperProfile 1 remains supported, and portable v2 Setting 0 clears stale stored-rate retry */
    f = _wfopen(crafted, L"wb");
    if (!f) { rc = 154; goto done; }
    fprintf(f, "ViperProfile 1\nStages 1 1\n800 800\nSetting 4 2\nSetting 5 2\n");
    fclose(f);
    if (!parseProfileSimple(crafted, &ver, &cnt, &act, axes, seen, vals, thSeen, thVals) || ver != 1) { rc = 154; goto done; }
    if (importProfileFromFile(crafted, &sk, &skOpt) != 1 || !marks[15] || choice(220) != 2 ||
        !marks[16] || choice(221) != 3) { rc = 154; goto done; }

    ratePersistPending = 1; ratePersistTarget = 2000;
    f = _wfopen(crafted, L"wb");
    if (!f) { rc = 154; goto done; }
    fprintf(f, "%s\nStages 0 0\nSetting 0 1000\n", portableHdr);
    fclose(f);
    if (importProfileFromFile(crafted, &sk, &skOpt) != 1 || ratePersistPending || ratePersistTarget != 0) { rc = 154; goto done; }

    /* history.h saveReadProfile() guards (partial LOD / incomplete stages) & isolated write */
    if (!SetEnvironmentVariableW(L"LOCALAPPDATA", histRoot)) { rc = 155; goto done; }
    localSwapped = 1;
    offline = 0; busy = 0;
    memset(&job, 0, sizeof job);
    job.changed[1] = 1; state.valid[1] = 1; state.value[1] = 3; state.valid[10] = 0;
    if (saveReadProfile() != 0) { rc = 155; goto done; }
    memset(&job, 0, sizeof job);
    job.stagesChanged = 1; state.activeStageOK = 0; state.value[1] = 1;
    if (saveReadProfile() != 0) { rc = 156; goto done; }
    state.activeStageOK = 1; job.stagesChanged = 0;
    if (saveReadProfile() != 1) { rc = 157; goto done; }
    {
        wchar_t pat[MAX_PATH], foundPath[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE fh;
        int found = 0;
        formatArray(pat, L"%ls\\*.%ls", histSub, SUITE_EXT);
        fh = FindFirstFileW(pat, &fd);
        if (fh == INVALID_HANDLE_VALUE) { rc = 157; goto done; }
        do {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
                FindClose(fh); rc = 157; goto done;
            }
            formatArray(foundPath, L"%ls\\%ls", histSub, fd.cFileName);
            if (!readFirstLineAscii(foundPath, hdr, sizeof hdr) || strcmp(hdr, expectedHistHdr) != 0 ||
                !parseProfileSimple(foundPath, &ver, &cnt, &act, axes, seen, vals, thSeen, thVals) ||
                ver != 3 || !seen[0] || vals[0] != 4000) {
                FindClose(fh); rc = 157; goto done;
            }
            DeleteFileW(foundPath);
            found++;
        } while (FindNextFileW(fh, &fd));
        FindClose(fh);
        if (found != 1) { rc = 157; goto done; }
    }
    offline = savedOffline;

    /* 2) F2 saved-value diff display (edition.h formatSuiteDiff, EN & ZH) */
    state.valid[0] = 1; state.value[0] = 1000; state.rateStoredOK = 1; state.rateStored = 2000;
    ratePersistPending = 0; ratePersistTarget = 0;
    clearChanges(); render();
    if (!selectValue(0, 500, 1)) { rc = 161; goto done; }
    marks[0] = 1;
    zh = 0;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Hz: 1000 -> 500") ||
        !wcsstr(diffBuf, L"Stored Hz: 2000 -> 500")) { rc = 161; goto done; }
    zh = 1;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Hz: 1000 -> 500") ||
        !wcsstr(diffBuf, L"已保存回报率：2000 → 500 Hz")) { rc = 161; goto done; }

    /* Stored-only mismatch retry (marks[0]==0, live==target, stored!=target) */
    state.value[0] = 1000; state.rateStoredOK = 1; state.rateStored = 4000;
    clearChanges(); render();
    ratePersistPending = 1; ratePersistTarget = 1000;
    zh = 0;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Settings: 1") ||
        !wcsstr(diffBuf, L"Hz: 1000 -> 1000") || !wcsstr(diffBuf, L"Stored Hz: 4000 -> 1000")) { rc = 162; goto done; }
    zh = 1;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"设置 1 项") ||
        !wcsstr(diffBuf, L"Hz: 1000 -> 1000") || !wcsstr(diffBuf, L"已保存回报率：4000 → 1000 Hz")) { rc = 162; goto done; }

    /* Unconfirmed stored-rate retry (rateStoredOK==0, ratePersistPending==1) shows -1 -> target */
    state.value[0] = 4000; state.rateStoredOK = 0; state.rateStored = 0;
    clearChanges(); render();
    ratePersistPending = 1; ratePersistTarget = 4000;
    zh = 0;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Hz: 4000 -> 4000") ||
        !wcsstr(diffBuf, L"Stored Hz: -1 -> 4000")) { rc = 163; goto done; }
    zh = 1;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Hz: 4000 -> 4000") ||
        !wcsstr(diffBuf, L"已保存回报率：-1 → 4000 Hz")) { rc = 163; goto done; }

    /* Wired / non-stored device must NOT display Stored Hz line */
    ratePersistPending = 0; ratePersistTarget = 0; state.rateStoredOK = 0;
#if V3_ONLY
    state.pid = 0x00C0;
#else
    state.isWireless = 0; state.hasPollingV2Stored = 0;
#endif
    state.value[0] = 1000;
    clearChanges(); render();
    if (!selectValue(0, 500, 1)) { rc = 164; goto done; }
    marks[0] = 1;
    zh = 0;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Hz: 1000 -> 500") ||
        wcsstr(diffBuf, L"Stored Hz:") != NULL) { rc = 164; goto done; }
    zh = 1;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Hz: 1000 -> 500") ||
        wcsstr(diffBuf, L"已保存回报率：") != NULL) { rc = 164; goto done; }

    /* 3) Threshold input (control 218) must not be swallowed across scaling, lang switch, tab switch, or hotplug refresh */
    state.threshOK[0] = 1; state.thresh[0] = 10;
    clearChanges(); render();
    page = 1; showPage(1);
    choose(212, 0); handleControl(212, CBN_SELCHANGE);

    /* 3a: Empty unfinished draft "" */
    SetWindowTextW(ui(218), L""); handleControl(218, EN_CHANGE);
    if (!threshDirty[0] || formatSuiteDiff(diffBuf, 1600) != 0) { rc = 165; goto done; }
    {
        static const int dpis[3] = {120, 144, 96};
        int d;
        for (d = 0; d < 3; d++) {
            SendMessageW(w, 0x02E0, MAKEWPARAM(dpis[d], dpis[d]), 0);
            GetWindowTextW(ui(218), tb, 32);
            if (tb[0] != 0 || !threshDirty[0] || collectDraft(&chk, 1) != 0) { rc = 171; goto done; }
        }
        for (d = 0; d < 2; d++) {
            handleControl(103, BN_CLICKED);
            GetWindowTextW(ui(218), tb, 32);
            if (tb[0] != 0 || !threshDirty[0] || collectDraft(&chk, 1) != 0) { rc = 171; goto done; }
        }
        offline = 0; SendMessageW(w, WM_TIMER, 9, 0); offline = savedOffline;
        GetWindowTextW(ui(218), tb, 32); GetWindowTextW(ui(105), st, 160);
        if (tb[0] != 0 || !threshDirty[0] ||
            (!wcsstr(st, L"Device list changed") && !wcsstr(st, L"设备列表已变化"))) { rc = 171; goto done; }
    }

    /* 3b: Out-of-range unfinished draft "999" */
    SetWindowTextW(ui(218), L"999"); handleControl(218, EN_CHANGE);
    SendMessageW(w, 0x02E0, MAKEWPARAM(120, 120), 0);
    SendMessageW(w, 0x02E0, MAKEWPARAM(96, 96), 0);
    handleControl(103, BN_CLICKED);
    handleControl(103, BN_CLICKED);
    offline = 0; SendMessageW(w, WM_TIMER, 9, 0); offline = savedOffline;
    GetWindowTextW(ui(218), tb, 32);
    if (wcscmp(tb, L"999") != 0 || !threshDirty[0] || collectDraft(&chk, 1) != 0 ||
        formatSuiteDiff(diffBuf, 1600) != 0) { rc = 172; goto done; }

    /* 3c: Valid edited draft "24" across tab switch + DPI scaling + language toggle + hotplug timer */
    SetWindowTextW(ui(218), L"24"); handleControl(218, EN_CHANGE);
    page = 0; showPage(0);
    SendMessageW(w, 0x02E0, MAKEWPARAM(120, 120), 0);
    SendMessageW(w, 0x02E0, MAKEWPARAM(144, 144), 0);
    SendMessageW(w, 0x02E0, MAKEWPARAM(96, 96), 0);
    handleControl(103, BN_CLICKED);
    handleControl(103, BN_CLICKED);
    page = 1; showPage(1);
    offline = 0; SendMessageW(w, WM_TIMER, 9, 0); offline = savedOffline;
    GetWindowTextW(ui(218), tb, 32);
    if (wcscmp(tb, L"24") != 0 || !threshDirty[0] || pendingThresh[0] != 24 ||
        !collectDraft(&chk, 1) || !chk.threshChanged[0] || chk.desiredThresh[0] != 24) { rc = 173; goto done; }
    zh = 0;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"Thresholds: 1")) { rc = 173; goto done; }
    zh = 1;
    if (!formatSuiteDiff(diffBuf, 1600) || !wcsstr(diffBuf, L"阈值 1 项")) { rc = 173; goto done; }

done:
    DeleteFileW(portPath); DeleteFileW(histPath); DeleteFileW(crafted);
    RemoveDirectoryW(histSub); RemoveDirectoryW(histRoot);
    if (localSwapped) SetEnvironmentVariableW(L"LOCALAPPDATA", oldLocalLen ? oldLocal : NULL);
    layoutOverrideDpi = savedDpi;
    state = saved;
    savedDraft = prevDraft;
    job = savedJob;
    online = savedOnline;
    offline = savedOffline;
    zh = savedZh;
    page = savedPage;
    ratePersistPending = savedPending;
    ratePersistTarget = savedTarget;
    clearChanges();
    rebuild();
    return rc;
}

/* Round-2 targeted closeout regressions:
 * 1) Manual refresh (102) withdraw vs offline/asleep reconnect state machine (pure UI/mock, no HID).
 * 2) formatSuiteDiff() NULL/0/1/short-buffer canary bounds, ordinary-only, unconfirmed, invalid & fullest outputs (EN/ZH). */
static int testRound2CloseoutRegressions(void) {
    Snapshot r2Saved = state, mockBase, mockSnap;
    SavedDraft r2SavedDraft = savedDraft;
    Job r2SavedJob = job;
    int r2Online = online, r2Offline = offline, r2Zh = zh, r2Page = page;
    int r2Pending = ratePersistPending, r2Target = ratePersistTarget;
    int r2DevCount = deviceCount, r2NoReply = lastWirelessNoReply, r2Syn = synapseWarnAccepted;
    int r2ChangePending = changePending, r2HotplugScan = hotplugScanActive;
    wchar_t r2SelPath[512], r2DevPath0[512];
    wchar_t r2Full[1600], r2Buf[1600], r2Guard[220], r2Lbl[160];
    int rc = 0;

    lstrcpynW(r2SelPath, selectedPath, 512);
    lstrcpynW(r2DevPath0, devicePaths[0], 512);
    changePending = 0; hotplugScanActive = 0;

    /* Prepare deterministic wireless V2-stored mock baseline */
    mockBase = state;
    mockBase.fwOK = 1; mockBase.stagesOK = 1; mockBase.activeStageOK = 1;
    mockBase.table[2] = 5; mockBase.table[1] = 2; mockBase.activeStage = 2;
    putStage(mockBase.table, 0, 0, 400); putStage(mockBase.table, 0, 1, 400);
    putStage(mockBase.table, 1, 0, 800); putStage(mockBase.table, 1, 1, 800);
    putStage(mockBase.table, 2, 0, 1600); putStage(mockBase.table, 2, 1, 1600);
    putStage(mockBase.table, 3, 0, 3200); putStage(mockBase.table, 3, 1, 3200);
    putStage(mockBase.table, 4, 0, 6400); putStage(mockBase.table, 4, 1, 6400);
    mockBase.pid = 0x00C1;
#if !V3_ONLY
    mockBase.hasDpiStages = 1; mockBase.isWireless = 1; mockBase.hasPollingV2 = 1;
    mockBase.hasPollingV2Stored = 1; mockBase.isBluetooth = 0; mockBase.hasAsymLod = 1;
    mockBase.spiAllowed = 1; mockBase.polling.pairedPid = 0; mockBase.fs.flags = 0;
#endif
    mockBase.hook = 1;
    mockBase.valid[0] = 1; mockBase.value[0] = 1000;
    mockBase.rateStoredOK = 1; mockBase.rateStored = 4000;
    mockBase.valid[7] = 1; mockBase.value[7] = 0;
    mockBase.valid[8] = 1; mockBase.value[8] = 300;
    mockBase.threshOK[0] = 1; mockBase.thresh[0] = 10;
    mockBase.customCurveOK = 1;
    mockBase.mapOK[0] = 1; mockBase.mapOK[1] = 1;

    /* --- Focus 1 (174): Offline preview (offline=1) manual refresh (102) withdraws armed ratePersistPending --- */
    state = mockBase; online = 1; offline = 1;
    lstrcpynW(selectedPath, L"preview", 512);
    lstrcpynW(devicePaths[0], L"preview", 512);
    deviceCount = 1;
    memset(&savedDraft, 0, sizeof savedDraft);
    ratePersistPending = 1; ratePersistTarget = 1000;
    clearChanges(); render();
    if (!IsWindowEnabled(ui(106))) { rc = 174; goto done; }
    zh = 0;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"Settings: 1") ||
        !wcsstr(r2Buf, L"Stored Hz: 4000 -> 1000")) { rc = 174; goto done; }
    zh = 1;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"设置 1 项") ||
        !wcsstr(r2Buf, L"已保存回报率：4000 → 1000 Hz")) { rc = 174; goto done; }
#if !V3_ONLY
    inputsChanged();
    GetWindowTextW(ui(110), r2Lbl, 160);
    if (!wcsstr(r2Lbl, L"待重试 1000")) { rc = 174; goto done; }
#endif
    handleControl(102, BN_CLICKED);
    if (ratePersistPending || ratePersistTarget != 0 || IsWindowEnabled(ui(106))) { rc = 174; goto done; }
    zh = 0;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"Settings: 0") ||
        wcsstr(r2Buf, L"Hz:") != NULL || wcsstr(r2Buf, L"Stored Hz:") != NULL) { rc = 174; goto done; }
    zh = 1;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"设置 0 项") ||
        wcsstr(r2Buf, L"已保存回报率：") != NULL) { rc = 174; goto done; }
#if !V3_ONLY
    inputsChanged();
    GetWindowTextW(ui(110), r2Lbl, 160);
    if (!wcsstr(r2Lbl, L"保存 4000") || wcsstr(r2Lbl, L"待重试") != NULL) { rc = 174; goto done; }
#endif

    /* --- Focus 1 (175): Online connected withdraw (offline=0, online=1) clears pending retry & ordinary edit --- */
    state = mockBase; online = 1; offline = 0;
    memset(&savedDraft, 0, sizeof savedDraft);
    ratePersistPending = 1; ratePersistTarget = 1000;
    clearChanges(); render();
    integerText(208, 420); handleControl(208, EN_CHANGE);
    zh = 0;
    if (!IsWindowEnabled(ui(106)) || !formatSuiteDiff(r2Buf, 1600) ||
        !wcsstr(r2Buf, L"Settings: 2") || !wcsstr(r2Buf, L"Stored Hz: 4000 -> 1000")) { rc = 175; goto done; }
    prepareManualRefreshState();
    if (ratePersistPending || ratePersistTarget != 0) { rc = 175; goto done; }
    memset(&job, 0, sizeof job);
    job.action = SCAN; job.count = 1; job.selected = 0;
    lstrcpynW(job.wanted, L"preview", 512);
    job.after = mockBase;
    done();
    if (ratePersistPending || ratePersistTarget != 0 || marks[8] || savedDraft.active ||
        IsWindowEnabled(ui(106)) || !formatSuiteDiff(r2Buf, 1600) ||
        !wcsstr(r2Buf, L"Settings: 0") || wcsstr(r2Buf, L"Stored Hz:") != NULL) { rc = 175; goto done; }

    /* --- Focus 1 (176): Device offline/asleep (offline=0, online=0) preserves retry & savedDraft on still-asleep refresh --- */
    state = mockBase; state.fwOK = 0; state.pid = 0;
#if !V3_ONLY
    state.hasPollingV2Stored = 0;
#endif
    online = 0; offline = 0;
    ratePersistPending = 1; ratePersistTarget = 4000;
    memset(&savedDraft, 0, sizeof savedDraft);
    savedDraft.active = 1;
    lstrcpynW(savedDraft.devicePath, L"preview", 512);
    savedDraft.keepMarks[8] = 1;
    lstrcpynW(savedDraft.editText[1], L"420", 32);
    prepareManualRefreshState();
    if (!ratePersistPending || ratePersistTarget != 4000) { rc = 176; goto done; }
    memset(&job, 0, sizeof job);
    job.action = SCAN; job.count = 1; job.selected = 0; job.wirelessNoReply = 1;
    lstrcpynW(job.wanted, L"preview", 512);
    mockSnap = mockBase; mockSnap.fwOK = 0; mockSnap.pid = 0; mockSnap.rateStoredOK = 0;
#if !V3_ONLY
    mockSnap.hasPollingV2Stored = 0;
#endif
    job.after = mockSnap;
    done();
    if (online != 0 || !ratePersistPending || ratePersistTarget != 4000 ||
        !savedDraft.active || IsWindowEnabled(ui(106))) { rc = 176; goto done; }

    /* --- Focus 1 (177): Asleep device wakes on manual refresh with stored rate still mismatched (1000 != 4000) --- */
    prepareManualRefreshState();
    if (!ratePersistPending || ratePersistTarget != 4000) { rc = 177; goto done; }
    memset(&job, 0, sizeof job);
    job.action = SCAN; job.count = 1; job.selected = 0;
    lstrcpynW(job.wanted, L"preview", 512);
    mockSnap = mockBase; mockSnap.value[0] = 4000; mockSnap.rateStoredOK = 1; mockSnap.rateStored = 1000;
    job.after = mockSnap;
    done();
    GetWindowTextW(ui(208), r2Lbl, 160);
    if (!online || !ratePersistPending || ratePersistTarget != 4000 || !marks[8] ||
        wcscmp(r2Lbl, L"420") != 0 || !IsWindowEnabled(ui(106))) { rc = 177; goto done; }
    GetWindowTextW(ui(105), r2Lbl, 160);
    if (!wcsstr(r2Lbl, L"unconfirmed edits restored") && !wcsstr(r2Lbl, L"未确认的编辑已恢复")) { rc = 177; goto done; }
    zh = 0;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"Stored Hz: 1000 -> 4000")) { rc = 177; goto done; }
    zh = 1;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"已保存回报率：1000 → 4000 Hz")) { rc = 177; goto done; }

    /* --- Focus 1 (178): Asleep device wakes with stored rate already persisted (4000 == 4000) -> auto-clears retry --- */
    online = 0; state.fwOK = 0; savedDraft.active = 0;
    ratePersistPending = 1; ratePersistTarget = 4000;
    prepareManualRefreshState();
    memset(&job, 0, sizeof job);
    job.action = SCAN; job.count = 1; job.selected = 0;
    lstrcpynW(job.wanted, L"preview", 512);
    mockSnap = mockBase; mockSnap.value[0] = 4000; mockSnap.rateStoredOK = 1; mockSnap.rateStored = 4000;
    job.after = mockSnap;
    done();
    if (!online || ratePersistPending || ratePersistTarget != 0 || IsWindowEnabled(ui(106))) { rc = 178; goto done; }

    /* --- Focus 1 (179): Asleep device reconnect switches to different device -> clears retry & savedDraft --- */
    online = 0; state.fwOK = 0;
    ratePersistPending = 1; ratePersistTarget = 4000;
    savedDraft.active = 1; lstrcpynW(savedDraft.devicePath, L"preview", 512);
    prepareManualRefreshState();
    lstrcpynW(devicePaths[0], L"preview-other", 512);
    memset(&job, 0, sizeof job);
    job.action = SCAN; job.count = 1; job.selected = 0;
    lstrcpynW(job.wanted, L"preview-other", 512);
    job.after = mockBase;
    done();
    if (!online || ratePersistPending || ratePersistTarget != 0 ||
        savedDraft.active || IsWindowEnabled(ui(106))) { rc = 179; goto done; }
    lstrcpynW(selectedPath, L"preview", 512);
    lstrcpynW(devicePaths[0], L"preview", 512);
    offline = 1;

    /* --- Focus 2 (181): formatSuiteDiff NULL, count==0, count==1 with canary sentinel --- */
    state = mockBase; online = 1; ratePersistPending = 0; ratePersistTarget = 0;
    clearChanges(); render();
    if (formatSuiteDiff(NULL, 1600) != 0) { rc = 181; goto done; }
    {
        size_t j;
        for (j = 0; j < 16; j++) r2Guard[j] = (wchar_t)0x5A5A;
        if (formatSuiteDiff(r2Guard, 0) != 0 || r2Guard[0] != (wchar_t)0x5A5A) { rc = 181; goto done; }
        if (formatSuiteDiff(r2Guard, 1) != 1 || r2Guard[0] != 0) { rc = 181; goto done; }
        for (j = 1; j < 9; j++) if (r2Guard[j] != (wchar_t)0x5A5A) { rc = 181; goto done; }
    }

    /* --- Focus 2 (182): Short/truncated buffers (8, 16, 48, 96, 160) in EN & ZH with canary & prefix checks --- */
    if (!selectValue(0, 500, 1)) { rc = 182; goto done; }
    marks[0] = 1;
    integerText(420, 1250); stageDirty[0] = 1;
    choose(212, 0); handleControl(212, CBN_SELCHANGE);
    SetWindowTextW(ui(218), L"24"); handleControl(218, EN_CHANGE);
    {
        static const size_t lens[5] = {8, 16, 48, 96, 160};
        int langIdx;
        for (langIdx = 0; langIdx < 2; langIdx++) {
            size_t li;
            zh = langIdx;
            if (!formatSuiteDiff(r2Full, 1600)) { rc = 182; goto done; }
            for (li = 0; li < 5; li++) {
                size_t cap = lens[li], k, gotLen;
                for (k = 0; k < cap + 8; k++) r2Guard[k] = (wchar_t)0x5A5A;
                if (formatSuiteDiff(r2Guard, cap) != 1) { rc = 182; goto done; }
                gotLen = wcslen(r2Guard);
                if (gotLen >= cap || r2Guard[gotLen] != 0) { rc = 182; goto done; }
                for (k = cap; k < cap + 8; k++) if (r2Guard[k] != (wchar_t)0x5A5A) { rc = 182; goto done; }
                if (wcsncmp(r2Guard, r2Full, gotLen) != 0) { rc = 182; goto done; }
            }
        }
    }

    /* --- Focus 2 (183): Clean no-change draft (EN & ZH) --- */
    clearChanges(); render();
    zh = 0;
    if (!formatSuiteDiff(r2Buf, 1600) ||
        !wcsstr(r2Buf, L"Settings: 0 | Thresholds: 0 | Curve: 0 | Mapping: 0") ||
        wcsstr(r2Buf, L"Hz:") != NULL || wcsstr(r2Buf, L"Stored Hz:") != NULL ||
        wcsstr(r2Buf, L"Stages:") != NULL || wcsstr(r2Buf, L"DPI 1:") != NULL) { rc = 183; goto done; }
    zh = 1;
    if (!formatSuiteDiff(r2Buf, 1600) ||
        !wcsstr(r2Buf, L"设置 0 项 | 阈值 0 项 | 曲线 0 | 映射 0") ||
        wcsstr(r2Buf, L"Hz:") != NULL || wcsstr(r2Buf, L"已保存回报率：") != NULL ||
        wcsstr(r2Buf, L"档数：") != NULL || wcsstr(r2Buf, L"DPI 1:") != NULL) { rc = 183; goto done; }

    /* --- Focus 2 (184): Ordinary-settings-only (non-polling: sleep + angle, EN & ZH) --- */
    integerText(207, 10); handleControl(207, EN_CHANGE);
    integerText(208, 420); handleControl(208, EN_CHANGE);
    zh = 0;
    if (!formatSuiteDiff(r2Buf, 1600) ||
        !wcsstr(r2Buf, L"Settings: 2 | Thresholds: 0 | Curve: 0 | Mapping: 0") ||
        wcsstr(r2Buf, L"Hz:") != NULL || wcsstr(r2Buf, L"Stored Hz:") != NULL ||
        wcsstr(r2Buf, L"Stages:") != NULL) { rc = 184; goto done; }
    zh = 1;
    if (!formatSuiteDiff(r2Buf, 1600) ||
        !wcsstr(r2Buf, L"设置 2 项 | 阈值 0 项 | 曲线 0 | 映射 0") ||
        wcsstr(r2Buf, L"Hz:") != NULL || wcsstr(r2Buf, L"已保存回报率：") != NULL ||
        wcsstr(r2Buf, L"档数：") != NULL) { rc = 184; goto done; }

    /* --- Focus 2 (185): Unconfirmed stored Hz + unconfirmed stagesOK/activeStageOK (EN & ZH) --- */
    state = mockBase;
    state.value[0] = 4000; state.rateStoredOK = 0; state.rateStored = 0;
    state.stagesOK = 0; state.table[2] = 0; state.activeStageOK = 0;
    clearChanges(); render();
    ratePersistPending = 1; ratePersistTarget = 4000;
    pendingCount = 2; pendingActive = 1;
    stageDirty[0] = 1; stageDirty[1] = 1;
    integerText(420, 800); integerText(430, 800);
    integerText(421, 1600); integerText(431, 1600);
    zh = 0;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"Stored Hz: -1 -> 4000") ||
        !wcsstr(r2Buf, L"Stages: -1 -> 2 | Active: -1 -> 1") ||
        !wcsstr(r2Buf, L"DPI 1: -1/-1 -> 800/800")) { rc = 185; goto done; }
    zh = 1;
    if (!formatSuiteDiff(r2Buf, 1600) || !wcsstr(r2Buf, L"已保存回报率：-1 → 4000 Hz") ||
        !wcsstr(r2Buf, L"档数：-1 → 2 | 当前档：-1 → 1") ||
        !wcsstr(r2Buf, L"DPI 1: -1/-1 -> 800/800")) { rc = 185; goto done; }

    /* --- Focus 2 (186): Boundary invalid inputs return 0 and clear buf[0]==0 (EN & ZH) --- */
    state = mockBase; ratePersistPending = 0; ratePersistTarget = 0;
    clearChanges(); render();
    r2Buf[0] = L'X'; SetWindowTextW(ui(420), L"99"); stageDirty[0] = 1;
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }
    r2Buf[0] = L'X'; SetWindowTextW(ui(420), L"99999");
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }
    r2Buf[0] = L'X'; SetWindowTextW(ui(420), L"");
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }
    clearChanges(); render();
    r2Buf[0] = L'X'; SetWindowTextW(ui(208), L"99999"); marks[8] = 1;
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }
    clearChanges(); render();
    r2Buf[0] = L'X'; SetWindowTextW(ui(207), L"99"); marks[7] = 1;
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }
    clearChanges(); render();
    choose(212, 0); handleControl(212, CBN_SELCHANGE);
    r2Buf[0] = L'X'; SetWindowTextW(ui(218), L""); handleControl(218, EN_CHANGE);
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }
    r2Buf[0] = L'X'; SetWindowTextW(ui(218), L"999"); handleControl(218, EN_CHANGE);
    if (formatSuiteDiff(r2Buf, 1600) != 0 || r2Buf[0] != 0) { rc = 186; goto done; }

    /* --- Focus 2 (187): Fullest 5-stage + all categories fits in 1600 wchars & is side-effect-free --- */
    state = mockBase; state.rateStoredOK = 1; state.rateStored = 8000;
    clearChanges(); render();
    if (!selectValue(0, 500, 1)) { rc = 187; goto done; }
    marks[0] = 1;
    integerText(420, 35000); stageDirty[0] = 1;
    choose(212, 0); handleControl(212, CBN_SELCHANGE);
    SetWindowTextW(ui(218), L"24"); handleControl(218, EN_CHANGE);
    curveDirty = 1;
    mapDirty = 1; mapLayer = 1; mapTarget = 0; mapDonor = 1;
    {
        int snapMarks[KEYS], snapTh[4], snapStageD[5];
        Job snapJob = job;
        memcpy(snapMarks, marks, sizeof snapMarks);
        memcpy(snapTh, pendingThresh, sizeof snapTh);
        memcpy(snapStageD, stageDirty, sizeof snapStageD);
        zh = 0;
        if (!formatSuiteDiff(r2Full, 1600) || wcslen(r2Full) >= 1599 ||
            !wcsstr(r2Full, L"Settings: 1 | Thresholds: 1 | Curve: 1 | Mapping: 1") ||
            !wcsstr(r2Full, L"Hz: 1000 -> 500") || !wcsstr(r2Full, L"Stored Hz: 8000 -> 500") ||
            !wcsstr(r2Full, L"DPI 5:") || !wcsstr(r2Full, L"-1 = unconfirmed")) { rc = 187; goto done; }
        zh = 1;
        if (!formatSuiteDiff(r2Full, 1600) || wcslen(r2Full) >= 1599 ||
            !wcsstr(r2Full, L"设置 1 项 | 阈值 1 项 | 曲线 1 | 映射 1") ||
            !wcsstr(r2Full, L"Hz: 1000 -> 500") || !wcsstr(r2Full, L"已保存回报率：8000 → 500 Hz") ||
            !wcsstr(r2Full, L"DPI 5:") || !wcsstr(r2Full, L"-1 表示未确认")) { rc = 187; goto done; }
        if (memcmp(snapMarks, marks, sizeof snapMarks) != 0 ||
            memcmp(snapTh, pendingThresh, sizeof snapTh) != 0 ||
            memcmp(snapStageD, stageDirty, sizeof snapStageD) != 0 ||
            memcmp(&snapJob, &job, sizeof snapJob) != 0) { rc = 187; goto done; }
    }

done:
    state = r2Saved;
    savedDraft = r2SavedDraft;
    job = r2SavedJob;
    online = r2Online;
    offline = r2Offline;
    zh = r2Zh;
    page = r2Page;
    ratePersistPending = r2Pending;
    ratePersistTarget = r2Target;
    deviceCount = r2DevCount;
    lastWirelessNoReply = r2NoReply;
    synapseWarnAccepted = r2Syn;
    changePending = r2ChangePending;
    hotplugScanActive = r2HotplugScan;
    lstrcpynW(selectedPath, r2SelPath, 512);
    lstrcpynW(devicePaths[0], r2DevPath0, 512);
    clearChanges();
    rebuild();
    return rc;
}
