#define SUITE_RELEASE L"v1.15.09-r6"
#if SUITE_PRODUCT == 1
#define SUITE_NAME L"RazerConfig-" SUITE_RELEASE
#define SUITE_ROLE tr(L"Main | Everyday settings", L"主力版 · 日常调参")
#define SUITE_ID L"main"
#elif SUITE_PRODUCT == 2
#define SUITE_NAME L"ViperConfig-" SUITE_RELEASE
#define SUITE_ROLE tr(L"Specialist | Viper V3 Pro", L"专用版 · 毒蝰 V3 Pro")
#define SUITE_ID L"v3-pro"
#elif SUITE_PRODUCT == 3
#define SUITE_NAME L"ViperV4ProConfig-" SUITE_RELEASE
#define SUITE_ROLE tr(L"Specialist | Viper V4 Pro", L"专用版 · 毒蝰 V4 Pro")
#define SUITE_ID L"v4-pro"
#else
#error Unknown edition
#endif
static const wchar_t *suiteTitle(void){
    static wchar_t title[180];
    formatArray(title,L"%ls | %ls%ls | F1 / F2", SUITE_NAME, SUITE_ROLE,
        offline ? tr(L" [Preview]", L" [离线预览]") : L"");
    return title;
}
static void flushPendingDeviceChange(void);
static void suiteBox(const wchar_t *body) {
    if (dialogOpen || busy || closing) return;
    dialogOpen = 1;
    MessageBoxW(root,body,suiteTitle(),MB_OK|MB_ICONINFORMATION);
    dialogOpen = 0;
    if (closing) { DestroyWindow(root); return; }
    flushPendingDeviceChange();
}
static void suiteAppendWide(wchar_t *buf, size_t count, const wchar_t *src) {
    size_t curLen = wcslen(buf);
    if (curLen + 1 >= count) return;
    lstrcpynW(buf + curLen, src, (int)(count - curLen));
}
static int formatSuiteDiff(wchar_t *buf, size_t count){
    Job draft; int i,k=0,t=0;
    wchar_t row[160];
    if(!buf || !count) return 0;
    buf[0]=0;
    if(!collectDraft(&draft,1)) return 0;
    for(i=0;i<KEYS;i++) k+=!!draft.changed[i];
    for(i=0;i<4;i++) t+=!!draft.threshChanged[i];
    formatWide(buf,count,tr(L"%ls\nPending only, not applied. Last read -> draft\nSettings: %d | Thresholds: %d | Curve: %d | Mapping: %d\n",
                       L"%ls\n待应用摘要，不写设备。上次读取 → 草稿\n设置 %d 项 | 阈值 %d 项 | 曲线 %d | 映射 %d\n"),
                       SUITE_ROLE,k,t,!!draft.curveChanged,!!draft.copyMap);
    if(draft.changed[0]){
        formatArray(row,L"Hz: %d -> %d\n",state.valid[0]?state.value[0]:-1,draft.desired[0]);
        suiteAppendWide(buf,count,row);
        if(state.rateStoredOK || (ratePersistPending &&
#if V3_ONLY
            state.pid==0xc1
#else
            state.isWireless && state.hasPollingV2Stored
#endif
        )){
            formatArray(row,tr(L"Stored Hz: %d -> %d\n",L"已保存回报率：%d → %d Hz\n"),
                state.rateStoredOK?state.rateStored:-1,draft.desired[0]);
            suiteAppendWide(buf,count,row);
        }
    }
    if(draft.stagesChanged){
        formatArray(row,tr(L"Stages: %d -> %d | Active: %d -> %d\n",L"档数：%d → %d | 当前档：%d → %d\n"),
            state.stagesOK?state.table[2]:-1,draft.desiredTable[2],
            state.activeStageOK?state.activeStage:-1,draft.desiredTable[1]);
        suiteAppendWide(buf,count,row);
        for(i=0;i<5 && i<draft.desiredTable[2];i++){
            int old=state.stagesOK && i<state.table[2];
            formatArray(row,L"DPI %d: %d/%d -> %d/%d\n",i+1,
                old?stageValue(state.table,i,0):-1,old?stageValue(state.table,i,1):-1,
                stageValue(draft.desiredTable,i,0),stageValue(draft.desiredTable,i,1));
            suiteAppendWide(buf,count,row);
        }
    }
    suiteAppendWide(buf,count,tr(L"\n-1 = unconfirmed. Counts exclude independent actions.",L"\n-1 表示未确认。独立操作不计入此摘要。"));
    return 1;
}
static void suiteDiff(void){
    wchar_t buf[1600];
    if(busy) return;
    if(!formatSuiteDiff(buf,sizeof(buf)/sizeof(buf[0]))){
        status(tr(L"Check input values first.",L"请先检查输入值。")); return;
    }
    suiteBox(buf);
}
