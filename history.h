/* Snapshot of last read profile fields only; never save pending edits here. */
static int saveReadProfile(void){
    wchar_t base[MAX_PATH],dir[MAX_PATH],file[MAX_PATH];
    SYSTEMTIME t; DWORD n;
    int needActive=V3_ONLY;
#if !V3_ONLY
    needActive=state.hasDpiStages;
#endif
    int complete=state.stagesOK && state.table[2]>=1 && state.table[2]<=5 &&
        (!needActive || (state.activeStageOK && state.activeStage>=1 && state.activeStage<=state.table[2]));
    if(offline || busy || !state.fwOK || (job.stagesChanged && !complete)) return 0;
    if ((job.changed[1] || job.changed[10]) &&
        (!state.valid[1] || (state.value[1]==3 && !state.valid[10]))) return 0;
    n=GetEnvironmentVariableW(L"LOCALAPPDATA",base,MAX_PATH);
    if(!n || n>MAX_PATH-100) return 0;
    formatArray(dir,L"%ls\\MouseSuiteHistory",base);
    if(!CreateDirectoryW(dir,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return 0;
    GetSystemTime(&t);
    formatArray(file,L"%ls\\%ls-%04X-%04u%02u%02u-%02u%02u%02u-%03u-%lu.%ls",dir,
        SUITE_NAME,(unsigned)state.pid,t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,
        t.wMilliseconds,(unsigned long)GetCurrentProcessId(),SUITE_EXT);
    if(GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES) return 0;
    return writeProfile(file,complete?1:2)==1;
}
