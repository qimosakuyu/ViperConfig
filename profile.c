/* Portable text profile. Only settings with a verified representation are saved. */
static void reconcileSavedDraftAfterImport(void);
typedef struct {
    DWORD size; HWND owner; HINSTANCE instance; LPCWSTR filter; LPWSTR custom;
    DWORD maxCustom, index; LPWSTR file; DWORD maxFile; LPWSTR titleBuffer; DWORD maxTitle;
    LPCWSTR dir, title; DWORD flags; WORD off, extOff; LPCWSTR ext; LPARAM data;
    void *hook; LPCWSTR templateName; void *reserved; DWORD reserved2, flagsEx;
} FileDialog;

static void flushPendingDeviceChange(void) {
    if (changePending && !busy && !offline && !dialogOpen) {
        changePending = 0;
        SetTimer(root, 9, 500, NULL);
    }
}

static int profilePath(int save, wchar_t *path) {
    FileDialog d = {0};
    HMODULE lib = LoadLibraryExW(L"comdlg32.dll", NULL, 0x00000800);
    int ok = 0;
    BOOL (WINAPI *pick)(FileDialog *) = NULL;
    if (!lib) return 0;
    loadProc(&pick, sizeof pick, lib, save ? "GetSaveFileNameW" : "GetOpenFileNameW");
    d.size = sizeof d; d.owner = root; d.file = path; d.maxFile = MAX_PATH;
    d.filter = L"Viper profile (*.v3p)\0*.v3p\0\0"; d.ext = L"v3p";
    d.flags = 0x80000 | 0x800 | 8 | (save ? 2 : 0x1000);
    dialogOpen = 1;
    if (pick) ok = pick(&d);
    dialogOpen = 0;
    FreeLibrary(lib);
    flushPendingDeviceChange();
    return ok;
}

static int selectValue(int k, int v, int display) {
    int id = keyToId(k), i, count;
    if (k == 7 || k == 8 || k == 9) {
        if ((k == 7 && (v < -44 || v > 44)) ||
            (k == 8 && (v < 0 || v > SLEEP_MAX_SECONDS)) ||
            (k == 9 && (v < 5 || v > 100))) return 0;
        if (display) integerText(id, v);
        return 1;
    }
    if (k == 10) {
        int lift = v >> 8, land = v & 255;
        if (lift < 2 || lift > 26 || land < 1 || land >= lift) return 0;
        if (display) { setLodPairUI(lift, land); }
        return 1;
    }
    { int lim = presetLimitForKey(k); if (lim && (v < 0 || v >= lim)) return 0; }
    count = (int)SendMessageW(ui(id), CB_GETCOUNT, 0, 0);
    for (i = 0; i < count; i++)
        if ((k ? i : (int)SendMessageW(ui(id), CB_GETITEMDATA, i, 0)) == v) {
            if (display) choose(id, i);
            return 1;
        }
    return 0;
}

static void importStageDraft(int count, int active, int axes[5][2]) {
    int i, j;
    memset(stageDirty, 0, sizeof stageDirty);
    if (!count) return;
    pendingActive = active; setStageCount(count);
    for (i = 0; i < count; i++) for (j = 0; j < 2; j++) {
        integerText(420 + 10 * j + i, axes[i][j]);
        SendMessageW(ui(400 + 10 * j + i), TBSETPOS, 1, axes[i][j]);
        if (i >= state.table[2] || axes[i][j] != stageValue(state.table, i, j)) stageDirty[i] = 1;
    }
}

static int profileValidCurveFloat(float v) {
    return (v == v) && v >= 0.10f && v <= 5.00f;
}

static int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parseProfileFile(const wchar_t *path, int *outVer, int *outCount, int *outActive,
                            int axes[5][2], int seen[KEYS], int values[KEYS],
                            int thSeen[4], int thVals[4],
                            int *curve250Seen, float curve250[CURVE_POINTS],
                            int *nodesSeen, int curveNodes100[5]) {
    FILE *f = _wfopen(path, L"rb");
    char line[96];
    int i, j, v, ver = 0, count = 0, active = 0, valid = 1;
    int gotTh[4] = {0}, gotCurve250 = 0, gotNodes = 0;
    size_t len;
    memset(seen, 0, KEYS * sizeof(int));
    memset(values, 0, KEYS * sizeof(int));
    if (outVer) *outVer = 0;
    if (thSeen) memset(thSeen, 0, 4 * sizeof(int));
    if (thVals) memset(thVals, 0, 4 * sizeof(int));
    if (curve250Seen) *curve250Seen = 0;
    if (nodesSeen) *nodesSeen = 0;
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    {
        long fileSize = ftell(f);
        if (fileSize < 0 || fileSize > 65536L) { fclose(f); return 0; }
    }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 0; }
    if (!fgets(line, sizeof line, f)) { fclose(f); return 0; }
    len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
    {
        const char *hdr = line;
        if ((unsigned char)hdr[0] == 0xEF && (unsigned char)hdr[1] == 0xBB && (unsigned char)hdr[2] == 0xBF) hdr += 3;
        char expected[64];
        _snprintf(expected,sizeof expected,"MouseHistory 1 %d %04X",SUITE_PRODUCT,(unsigned)state.pid);
        if (state.fwOK && state.pid>0 && !strcmp(hdr,expected)) ver = 3; /* internal history, not portable v2 */
        else if (strcmp(hdr, "ViperProfile 1") == 0) ver = 1;
        else if (strcmp(hdr, "ViperProfile 2") == 0 || strcmp(hdr, "RazerProfile 2") == 0) ver = 2;
    }
    if (!ver || fscanf(f, "Stages %d %d", &count, &active) != 2) {
        fclose(f); return 0;
    }
    if (count < 0 || count > 5 || (count && (active < 1 || active > count)) || (!count && active)) valid = 0;
    for (i = 0; valid && i < count; i++) for (j = 0; j < 2; j++) {
        if (fscanf(f, "%d", &axes[i][j]) != 1 || axes[i][j] < 100 || axes[i][j] > 35000) {
            valid = 0; break;
        }
    }
    while (valid) {
        char word[24];
        int rc = fscanf(f, "%23s", word);
        if (rc == EOF) {
            if (ferror(f)) valid = 0;
            break;
        }
        if (strcmp(word, "Setting") == 0) {
            if (fscanf(f, "%d %d", &i, &v) != 2 || i < 0 || i >= KEYS || seen[i]) {
                valid = 0; break;
            }
            if (ver == 1 && (i >= 15 || (i == 4 && (v < 0 || v > 2)) || (i == 5 && (v < 0 || v > 2)))) {
                valid = 0; break;
            }
            seen[i] = 1; values[i] = v;
        } else if (strcmp(word, "CurveThreshold") == 0) {
            if (fscanf(f, "%d %d", &i, &v) != 2 || i < 0 || i > 3 || v < 0 || v > CURVE_MAX_THRESHOLD || gotTh[i]) {
                valid = 0; break;
            }
            gotTh[i] = 1;
            if (thSeen) thSeen[i] = 1;
            if (thVals) thVals[i] = v;
        } else if (strcmp(word, "CustomCurve250") == 0) {
            char hex[CURVE_POINTS * 8 + 2];
            int k;
            if (gotCurve250 || gotNodes || fscanf(f, "%2001s", hex) != 1 || strlen(hex) != CURVE_POINTS * 8) {
                valid = 0; break;
            }
            for (k = 0; k < CURVE_POINTS; k++) {
                unsigned char bytes[4];
                float fv;
                int b;
                for (b = 0; b < 4; b++) {
                    int hi = hexNibble(hex[k * 8 + b * 2]);
                    int lo = hexNibble(hex[k * 8 + b * 2 + 1]);
                    if (hi < 0 || lo < 0) { valid = 0; break; }
                    bytes[b] = (unsigned char)((hi << 4) | lo);
                }
                if (!valid) break;
                memcpy(&fv, bytes, 4);
                if (!profileValidCurveFloat(fv)) { valid = 0; break; }
                if (curve250) curve250[k] = fv;
            }
            if (!valid) break;
            gotCurve250 = 1;
            if (curve250Seen) *curve250Seen = 1;
        } else if (strcmp(word, "CustomCurveNodes") == 0) {
            int n[5], k;
            if (gotNodes || gotCurve250 || fscanf(f, "%d %d %d %d %d", &n[0], &n[1], &n[2], &n[3], &n[4]) != 5) {
                valid = 0; break;
            }
            for (k = 0; k < 5; k++) if (n[k] < 25 || n[k] > 300) { valid = 0; break; }
            if (!valid) break;
            gotNodes = 1;
            if (nodesSeen) *nodesSeen = 1;
            if (curveNodes100) for (k = 0; k < 5; k++) curveNodes100[k] = n[k];
        } else {
            valid = 0; break;
        }
    }
    if (ferror(f)) valid = 0;
    fclose(f);
    if (!valid) return 0;
    if (outVer) *outVer = ver;
    *outCount = count; *outActive = active;
    return 1;
}

static int writeProfile(const wchar_t *path, int history) {
    Job snap;
    wchar_t tmp[MAX_PATH + 48];
    char buf[8192];
    int pos = 0, i, attempt, ok = 0;
    int expCount, expActive, expSeen[KEYS] = {0}, expVals[KEYS] = {0};
    int chkVer = 0, chkCount, chkActive, chkAxes[5][2], chkSeen[KEYS], chkVals[KEYS];
    int expThSeen[4] = {0}, expThVals[4] = {0}, chkThSeen[4], chkThVals[4];
    int expCurve250Seen = 0, chkCurve250Seen = 0, chkNodesSeen = 0, chkNodes[5] = {0};
    float expCurve250[CURVE_POINTS], chkCurve250[CURVE_POINTS];
    HANDLE h = INVALID_HANDLE_VALUE;
    DWORD written = 0;

    if (history) {
        memset(&snap,0,sizeof snap);
        if (!state.fwOK || state.pid<=0) return -2;
        if (history==1) {
            if (!state.stagesOK || state.table[2]<1 || state.table[2]>5) return -2;
            memcpy(snap.desiredTable,state.table,sizeof state.table);
            if (1) {
                if (!state.activeStageOK || state.activeStage<1 || state.activeStage>state.table[2]) return -2;
                snap.desiredTable[1]=(unsigned char)state.activeStage;
            }
        }
    } else if (!collectInto(&snap)) return -1;
    if (wcslen(path) >= MAX_PATH) return 0;

    /* Reject incomplete snapshots that could overwrite a valid existing backup:
       - Asymmetric LOD selected without valid lift/land pair
       - Stage table unavailable when overwriting an existing file */
    if (!state.stagesOK && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return -2;
    if (!history && state.valid[1] && choice(201) == 3) {
        int pair;
        if (!valueFromUI(10, &pair)) return -2;
    }

    expCount = state.stagesOK ? snap.desiredTable[2] : 0;
    expActive = state.stagesOK ? snap.desiredTable[1] : 0;
    {
        int n = history ? _snprintf(buf+pos,sizeof(buf)-(size_t)pos,"MouseHistory 1 %d %04X\nStages %d %d\n",SUITE_PRODUCT,(unsigned)state.pid,expCount,expActive)
                        : _snprintf(buf+pos,sizeof(buf)-(size_t)pos,"ViperProfile 2\nStages %d %d\n",expCount,expActive);
        if (n < 0 || n >= (int)(sizeof(buf) - (size_t)pos)) return 0;
        pos += n;
    }
    if (state.stagesOK) {
        for (i = 0; i < expCount; i++) {
            int n = _snprintf(buf + pos, sizeof(buf) - (size_t)pos, "%d %d\n",
                              stageValue(snap.desiredTable, i, 0), stageValue(snap.desiredTable, i, 1));
            if (n < 0 || n >= (int)(sizeof(buf) - (size_t)pos)) return 0;
            pos += n;
        }
    }
    for (i = 0; i < KEYS; i++) {
        if ((state.valid[i] || snap.changed[i]) && (i == 7 || state.value[i] >= 0 || snap.changed[i])) {
            int val = (i == 1 && marks[1]) ? (history ? state.value[1] : choice(201)) : snap.changed[i] ? snap.desired[i] : state.value[i];
            int n;
            if (i == 10 && (!state.valid[1] || (history ? state.value[1] : choice(201)) != 3) && !state.valid[10]) continue;
            /* A partial LOD pair or read-only placeholder cannot be restored. */
            if (history && (i==1 || i==10) && (!state.valid[1] || (state.value[1]==3 && !state.valid[10]) ||
                (i==10 && state.value[1]!=3))) continue;
            if (history && (i==2 || i==5 || i==15 || i==16) && !selectValue(i,val,0)) continue;
            expSeen[i] = 1;
            if (history && i==0 && state.rateStoredOK && state.rateStored>0) val=state.rateStored;
            expVals[i] = val;
            n = _snprintf(buf + pos, sizeof(buf) - (size_t)pos, "Setting %d %d\n", i, val);
            if (n < 0 || n >= (int)(sizeof(buf) - (size_t)pos)) return 0;
            pos += n;
        }
    }
    if (expSeen[1] && expVals[1] == 3 && !expSeen[10]) return -2;
    for (i = 0; i < 4; i++) {
        int n;
        if (!state.threshOK[i]) continue;
        expThSeen[i] = 1; expThVals[i] = (history ? state.thresh[i] : pendingThresh[i]);
        n = _snprintf(buf + pos, sizeof(buf) - (size_t)pos, "CurveThreshold %d %d\n", i, expThVals[i]);
        if (n < 0 || n >= (int)(sizeof(buf) - (size_t)pos)) return 0;
        pos += n;
    }
    if (state.customCurveOK) {
        static const char hexDigits[] = "0123456789ABCDEF";
        expCurve250Seen = 1;
        for (i = 0; i < CURVE_POINTS; i++) {
            if (!profileValidCurveFloat((history ? state.customCurve[i] : pendingCurve[i]))) return -1;
            expCurve250[i] = (history ? state.customCurve[i] : pendingCurve[i]);
        }
        if (pos + 15 + CURVE_POINTS * 8 + 2 >= (int)sizeof(buf)) return 0;
        memcpy(buf + pos, "CustomCurve250 ", 15);
        pos += 15;
        for (i = 0; i < CURVE_POINTS; i++) {
            unsigned char bytes[4];
            int b;
            memcpy(bytes, &expCurve250[i], 4);
            for (b = 0; b < 4; b++) {
                buf[pos++] = hexDigits[(bytes[b] >> 4) & 15];
                buf[pos++] = hexDigits[bytes[b] & 15];
            }
        }
        buf[pos++] = '\n';
        buf[pos] = 0;
    }

    /* P1-01: When overwriting an existing valid backup, refuse silent field loss
       if the current snapshot lacks settings/curve/stages present in the old backup. */
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        int oldVer = 0, oldCount = 0, oldActive = 0, oldAxes[5][2];
        int oldSeen[KEYS], oldVals[KEYS], oldThSeen[4], oldThVals[4];
        int oldCurve250Seen = 0, oldNodesSeen = 0, oldNodes[5] = {0};
        if (parseProfileFile(path, &oldVer, &oldCount, &oldActive, oldAxes, oldSeen, oldVals,
                             oldThSeen, oldThVals, &oldCurve250Seen, NULL, &oldNodesSeen, oldNodes)) {
            if (oldVer == 1) {
                if (oldSeen[4] && oldVals[4] == 2) oldSeen[15] = 1;
                if (oldSeen[5]) oldSeen[16] = 1;
            }
            if (oldCount > 0 && expCount == 0) return -2;
            for (i = 0; i < KEYS; i++) {
                if (!oldSeen[i] || expSeen[i]) continue;
                if (i == 14 && state.pid != 0xc1) continue;
                if (i == 10 && expSeen[1] && expVals[1] != 3) continue;
                return -2;
            }
            for (i = 0; i < 4; i++) {
                if (oldThSeen[i] && !expThSeen[i]) return -2;
            }
            if ((oldCurve250Seen || oldNodesSeen) && !expCurve250Seen) return -2;
        }
    }

    for (attempt = 0; attempt < 16; attempt++) {
        formatArray(tmp, L"%ls.%lu.%lu.%d.tmp", path, (unsigned long)GetCurrentProcessId(),
                    (unsigned long)GetTickCount(), attempt);
        h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
    }
    if (h == INVALID_HANDLE_VALUE) return 0;

    ok = WriteFile(h, buf, (DWORD)pos, &written, NULL) && written == (DWORD)pos && FlushFileBuffers(h);
    CloseHandle(h);

    if (ok) {
        ok = parseProfileFile(tmp, &chkVer, &chkCount, &chkActive, chkAxes, chkSeen, chkVals,
                              chkThSeen, chkThVals, &chkCurve250Seen, chkCurve250,
                              &chkNodesSeen, chkNodes) &&
             chkVer == (history ? 3 : 2) && chkCount == expCount && chkActive == expActive;
        for (i = 0; ok && i < expCount; i++) {
            if (chkAxes[i][0] != stageValue(snap.desiredTable, i, 0) ||
                chkAxes[i][1] != stageValue(snap.desiredTable, i, 1)) ok = 0;
        }
        for (i = 0; ok && i < KEYS; i++) {
            if (chkSeen[i] != expSeen[i] || (expSeen[i] && chkVals[i] != expVals[i])) ok = 0;
        }
        for (i = 0; ok && i < 4; i++) {
            if (chkThSeen[i] != expThSeen[i] || (expThSeen[i] && chkThVals[i] != expThVals[i])) ok = 0;
        }
        if (ok && (chkCurve250Seen != expCurve250Seen || chkNodesSeen != 0 ||
                   (expCurve250Seen && memcmp(chkCurve250, expCurve250, sizeof expCurve250) != 0)))
            ok = 0;
    }
    if (ok) ok = MoveFileExW(tmp, path, (history ? 0 : MOVEFILE_REPLACE_EXISTING) | MOVEFILE_WRITE_THROUGH) ? 1 : 0;
    if (!ok) DeleteFileW(tmp);
    return ok ? 1 : 0;
}


static int exportProfileToFile(const wchar_t *path) { return writeProfile(path,0); }

static int importProfileFromFile(const wchar_t *path, int *outSkippedHook, int *outSkippedOptional) {
    int i, ver = 0, count, active, axes[5][2], seen[KEYS], values[KEYS], skippedHook = 0, skippedOpt = 0;
    int thSeen[4], thVals[4], curve250Seen = 0, nodesSeen = 0, curveNodes100[5];
    int appliedTh[4] = {0}, appliedCurve = 0, importable = 0;
    float curve250[CURVE_POINTS];
    if (!parseProfileFile(path, &ver, &count, &active, axes, seen, values, thSeen, thVals,
                          &curve250Seen, curve250, &nodesSeen, curveNodes100)) return 0;
    /* Translate legacy ViperProfile 1 (v1.15.09) combined CPI downshift / smoothing indices
       to equivalent separated Landing smooth (key 5), Rest deadzone (key 15), and High-DPI smooth (key 16).
       v1 rejects keys 15/16 and Setting 5 > 2 during parse, so migration is strictly version-gated. */
    if (ver == 1) {
        if (seen[4] && values[4] == 2) {
            values[4] = 1;
            seen[15] = 1; values[15] = 2;
        }
        if (seen[5]) {
            if (values[5] == 0) { seen[16] = 1; values[16] = 1; }
            else if (values[5] == 1) { values[5] = 2; seen[16] = 1; values[16] = 1; }
            else if (values[5] == 2) { values[5] = 2; seen[16] = 1; values[16] = 3; }
        }
    }
    for (i = 0; i < KEYS; i++) if (seen[i] && needsSensorHook(i) && state.hook != 1) {
        seen[i] = 0; skippedHook = 1;
    }
    /* Optional wireless-only setting (Receiver LED key 14) is skipped on wired devices. */
    if (seen[14] && (state.pid != 0xc1 || !state.valid[14])) {
        seen[14] = 0; skippedOpt = 1;
    }
    if (count && !state.stagesOK) return 0;
    for (i = 0; i < KEYS; i++) if (seen[i]) {
        if (!state.valid[i] && i != 10) return 0;
        if (state.valid[i] && (i == 7 || values[i] >= 0) && values[i] == state.value[i]) continue;
        if (ver==3 && (i==2 || i==5 || i==15 || i==16) && !selectValue(i,values[i],0)) {
            seen[i]=0; skippedOpt=1; continue;
        }
        if (!selectValue(i, values[i], 0)) return 0;
    }
    if (seen[1] && values[1] == 3 && !seen[10] && !state.valid[10]) return 0;
    { int asymImport = seen[1] ? (values[1] == 3) : (state.valid[1] && state.value[1] == 3);
      if (seen[10] && !asymImport) seen[10] = 0; }

    /* P1-03: Check if any compatible field remains before clearing current user edits. */
    if (count > 0) importable = 1;
    for (i = 0; i < KEYS; i++) if (seen[i]) importable = 1;
    for (i = 0; i < 4; i++) {
        if (thSeen[i]) {
            if (state.threshOK[i]) { appliedTh[i] = 1; importable = 1; }
            else skippedOpt = 1;
        }
    }
    if (curve250Seen || nodesSeen) {
        if (state.customCurveOK) { appliedCurve = 1; importable = 1; }
        else skippedOpt = 1;
    }
    if (!importable) {
        if (skippedHook || skippedOpt) {
            if (outSkippedHook) *outSkippedHook = skippedHook;
            if (outSkippedOptional) *outSkippedOptional = skippedOpt;
            return 2;
        }
        return 0;
    }

    /* A profile with no usable polling field must not cancel an outstanding retry. */
    if (seen[0]) {
        ratePersistPending = ver==3 && state.pid==0xc1 &&
                             state.rateStoredOK && state.rateStored!=values[0];
        ratePersistTarget = ratePersistPending ? values[0] : 0;
    }
    clearChanges(); render(); rendering = 1;
    for (i = 0; i < KEYS; i++) if (seen[i]) {
        if (!state.valid[i] || values[i] != state.value[i]) selectValue(i, values[i], 1);
        marks[i] = values[i] != state.value[i];
    }
    if (seen[1] && values[1] == 3) marks[10] = 1;
    importStageDraft(count, active, axes);
    for (i = 0; i < 4; i++) {
        if (appliedTh[i]) {
            pendingThresh[i] = thVals[i];
            threshDirty[i] = (thVals[i] != state.thresh[i]);
        }
    }
    if (curve250Seen && appliedCurve) {
        memcpy(pendingCurve, curve250, sizeof pendingCurve);
        curveNodesFromTable(pendingCurve, pendingNodes);
        curveDirty = (memcmp(pendingCurve, state.customCurve, sizeof pendingCurve) != 0);
    } else if (nodesSeen && appliedCurve) {
        for (i = 0; i < 5; i++) pendingNodes[i] = (float)curveNodes100[i] * 0.01f;
        curveEvalFromNodes(pendingNodes, pendingCurve);
        curveDirty = (memcmp(pendingCurve, state.customCurve, sizeof pendingCurve) != 0);
    }
    rendering = 0;
    EnableWindow(ui(210), choice(201) == 3);
    EnableWindow(ui(211), choice(201) == 3);
    syncCurveControlsForMode();
    /* P1-02: Reconcile savedDraft so non-dormant unconfirmed drafts do not resurrect on refresh. */
    reconcileSavedDraftAfterImport();
    inputsChanged();
    if (outSkippedHook) *outSkippedHook = skippedHook;
    if (outSkippedOptional) *outSkippedOptional = skippedOpt;
    return 1;
}

static void profile(int save) {
    wchar_t path[MAX_PATH] = L"";
    int rc, skippedHook = 0, skippedOpt = 0;
    if (!profilePath(save, path)) return;
    if (save) {
        rc = exportProfileToFile(path);
        if (rc == -2) status(tr(L"Incomplete device state. Existing backup preserved.", L"设备快照不完整，已拒绝覆盖原备份。"));
        else if (rc < 0) status(tr(L"Check the edited values first.", L"请先修正输入值。"));
        else if (rc > 0) status(tr(L"Profile exported.", L"配置已导出。"));
        else status(tr(L"Could not write profile. Existing backup preserved.", L"配置导出失败，原备份文件未受影响。"));
        return;
    }
    rc = importProfileFromFile(path, &skippedHook, &skippedOpt);
    if (rc == 2) {
        status(tr(L"All profile items unsupported on this device; skipped and kept current edits.",
                  L"配置中的项当前设备均不支持，已全部跳过并保留当前编辑。"));
    } else if (rc > 0) {
        if (skippedHook || skippedOpt)
            status(tr(L"Compatible settings loaded; unsupported extension/wireless items skipped.",
                      L"已载入兼容设置，已跳过当前设备不支持的扩展或无线项。"));
        else
            status(tr(L"Profile loaded. Review before applying.", L"配置已载入，核对后点应用。"));
    } else {
        status(tr(L"Profile unavailable or incompatible with this device.", L"配置无法读写，或与当前设备不兼容。"));
    }
}
