/* Shared confirmation policy. UI fallbacks are not proof of active stage. */
static int stageConfirmed(const Snapshot *s, const Job *j) {
    int i, n=j->desiredTable[2], targetStage=j->desiredTable[1];
    if (!s->fwOK || !s->stagesOK) return 0;
#if !V3_ONLY
    if (!j->before.hasDpiStages)
        return s->table[2]==1 && !memcmp(s->table+3,j->desiredTable+3,5);
#endif
    if (!s->activeStageOK || s->activeStage!=targetStage || targetStage<1 ||
        s->table[2]>5 || targetStage>s->table[2]) return 0;
    if (j->activeOnly) return 1;
    if (n<1 || n>5 || s->table[2]!=n) return 0;
    for(i=0;i<n;i++){
        int o=3+7*i;
        if(memcmp(s->table+o,j->desiredTable+o,5)) return 0;
        if(memcmp(s->table+o+5,j->desiredTable+o+5,2) &&
           (V3_ONLY || s->table[o+5] || s->table[o+6])) return 0;
    }
    return 1;
}
static int suiteChecks(void){
    Snapshot s={0}; Job j={0};
#if !V3_ONLY
    j.before.hasDpiStages=1;
#endif
    s.fwOK=s.stagesOK=1;
    s.table[2]=j.desiredTable[2]=2;
    s.table[1]=j.desiredTable[1]=2;
    s.activeStage=2;
    if(stageConfirmed(&s,&j)) return 0;
    s.activeStageOK=1;
    if(!stageConfirmed(&s,&j)) return 0;
    s.activeStage=1;
    if(stageConfirmed(&s,&j)) return 0;
    s.activeStage=2; s.table[3]=1;
    if(stageConfirmed(&s,&j)) return 0;
    j.activeOnly=1;
    if(!stageConfirmed(&s,&j)) return 0;
    s.activeStageOK=0;
    if(stageConfirmed(&s,&j)) return 0;
    s.activeStageOK=1; s.fwOK=0;
    if(stageConfirmed(&s,&j)) return 0;
    s.fwOK=1; s.table[2]=6;
    return !stageConfirmed(&s,&j);
}
static void suiteInfo(void){
    wchar_t buf[620];
    const wchar_t *yes=tr(L"Read",L"已读到"), *no=tr(L"Unconfirmed",L"未确认");
    if(busy) return;
    formatArray(buf,tr(L"%ls | PID %04X\n%ls\nFirmware: %ls\nDPI table: %ls\nActive stage: %ls\nPolling: %ls\nCurve: %ls\n\nUnknown does not mean unsupported.\nCtrl+Shift+D: copy diagnostic\nProfile history: %%LOCALAPPDATA%%\\MouseSuiteHistory",
                       L"%ls | PID %04X\n%ls\n固件信息：%ls\nDPI 档位表：%ls\n当前档位：%ls\n回报率：%ls\n曲线：%ls\n\n未确认不等于不支持，请先刷新。\nCtrl+Shift+D 复制诊断\n配置历史：%%LOCALAPPDATA%%\\MouseSuiteHistory"),
        SUITE_NAME,(unsigned)state.pid,offline?tr(L"Simulation",L"模拟数据"):tr(L"Last read",L"上次读取结果"),
        state.fwOK?yes:no,state.stagesOK?yes:no,state.activeStageOK?yes:no,state.valid[0]?yes:no,state.customCurveOK?yes:no);
    suiteBox(buf);
}
static void suiteDescribe(wchar_t *out, size_t count) {
    formatWide(out,count,L"%ls | offline=%d | PID=%04X | fwRead=%d | tableRead=%d | activeRead=%d | active=%d | rateRead=%d | Hz=%d | curveRead=%d | extension=%d",
        SUITE_NAME L" | edition=" SUITE_ID, !!offline,(unsigned)state.pid,!!state.fwOK,!!state.stagesOK,!!state.activeStageOK,
        state.activeStageOK?state.activeStage:-1,!!state.valid[0],state.valid[0]?state.value[0]:-1,!!state.customCurveOK,state.hook);
}
static void suiteDiagnostic(void){
    wchar_t out[512]; HGLOBAL mem; void *dst; int ok=0;
    if(busy) return;
    suiteDescribe(out,sizeof(out)/sizeof(out[0]));
    mem=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof out);
    if(mem){
        dst=GlobalLock(mem);
        if(dst){
            memcpy(dst,out,(wcslen(out)+1)*sizeof(wchar_t)); GlobalUnlock(mem);
            if(OpenClipboard(root)){
                if(EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem)) ok=1;
                CloseClipboard();
            }
        }
        if(!ok) GlobalFree(mem);
    }
    status(ok?tr(L"Diagnostic copied.",L"已复制脱敏诊断。"):tr(L"Clipboard unavailable.",L"剪贴板不可用。"));
}
