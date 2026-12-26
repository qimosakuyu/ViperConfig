/* Foreground WM_INPUT arrival timing for the selected PnP container. */
typedef struct {DWORD cb; GUID guid;DWORD flags;ULONG_PTR reserved;} InterfaceInfo;
typedef struct {GUID fmt;DWORD pid;} Property;
static int containerId(LPCWSTR path,GUID *value){
 static HMODULE lib;HANDLE set;InterfaceInfo iface={0},node={0};DWORD size=0,type=0;int ok=0;
 static const Property container={{0x8c7ed206,0x3f8a,0x4827,{0xb3,0xab,0xae,0x9e,0x1f,0xae,0xfc,0x6c}},2};
 HANDLE(WINAPI *create)(const GUID*,HWND);
 BOOL(WINAPI *open)(HANDLE,LPCWSTR,DWORD,InterfaceInfo*);
 BOOL(WINAPI *detail)(HANDLE,InterfaceInfo*,void*,DWORD,DWORD*,InterfaceInfo*);
 BOOL(WINAPI *property)(HANDLE,InterfaceInfo*,const Property*,DWORD*,BYTE*,DWORD,DWORD*,DWORD);
 BOOL(WINAPI *destroy)(HANDLE);
 if(!lib)lib=LoadLibraryExW(L"setupapi.dll",NULL,0x00000800);
 if(!lib)return 0;
 loadProc(&create,sizeof create,lib,"SetupDiCreateDeviceInfoList");loadProc(&open,sizeof open,lib,"SetupDiOpenDeviceInterfaceW");
 loadProc(&detail,sizeof detail,lib,"SetupDiGetDeviceInterfaceDetailW");loadProc(&property,sizeof property,lib,"SetupDiGetDevicePropertyW");loadProc(&destroy,sizeof destroy,lib,"SetupDiDestroyDeviceInfoList");
 if(!create||!open||!detail||!property||!destroy)return 0;
 set=create(NULL,NULL);if(set==INVALID_HANDLE_VALUE)return 0;
 iface.cb=sizeof iface;node.cb=sizeof node;
 if(open(set,path,0,&iface)){
    detail(set,&iface,NULL,0,&size,&node);
    ok=property(set,&node,&container,&type,(BYTE*)value,sizeof *value,&size,0)&&type==13&&size==sizeof *value;
 }
 destroy(set);return ok;
}
static BOOL(WINAPI *regRaw)(RAWINPUTDEVICE*,UINT,UINT);
static UINT(WINAPI *rawData)(HRAWINPUT,UINT,LPVOID,UINT*,UINT);
static UINT(WINAPI *rawName)(HANDLE,UINT,LPVOID,UINT*);
static int timing,used,head;static GUID target;static HANDLE picked,ignored[16];static int ignoredCount;
static LONGLONG arrival[16384],sortedTimes[16384];
static void stopTiming(void){
 if(timing&&regRaw){RAWINPUTDEVICE d={1,2,1,NULL};regRaw(&d,1,sizeof d);}timing=0;
}
static int startTiming(HWND window,LPCWSTR path){
 RAWINPUTDEVICE d={1,2,0,window};HMODULE lib=GetModuleHandleW(L"user32.dll");GUID zero={0};
 stopTiming();used=head=ignoredCount=0;picked=NULL;
 loadProc(&regRaw,sizeof regRaw,lib,"RegisterRawInputDevices");loadProc(&rawData,sizeof rawData,lib,"GetRawInputData");loadProc(&rawName,sizeof rawName,lib,"GetRawInputDeviceInfoW");
 if(!regRaw||!rawData||!rawName||!containerId(path,&target)||!memcmp(&target,&zero,sizeof zero))return 0;
 return timing=regRaw(&d,1,sizeof d)!=0;
}
static void sampleTiming(HRAWINPUT input){
 RAWINPUT raw;UINT len=sizeof raw;LARGE_INTEGER now;HANDLE device;GUID id;wchar_t path[512];UINT chars=512;int i;
 if(!timing)return;
 QueryPerformanceCounter(&now);
 if(rawData(input,RID_INPUT,&raw,&len,sizeof(RAWINPUTHEADER))!=(UINT)len||raw.header.dwType!=RIM_TYPEMOUSE)return;
 if(!raw.data.mouse.lLastX&&!raw.data.mouse.lLastY)return;
 device=raw.header.hDevice;if(!device||(picked&&picked!=device))return;
 if(!picked){
    for(i=0;i<ignoredCount;i++)if(ignored[i]==device)return;
    if(rawName(device,RIDI_DEVICENAME,path,&chars)==(UINT)-1||chars==0||chars>512||(path[chars<512?chars:511]=0,!containerId(path,&id))||memcmp(&id,&target,sizeof id)){
        if(ignoredCount<16)ignored[ignoredCount++]=device;
        return;
    }
    picked=device;
 }
 arrival[head]=now.QuadPart;head=(head+1)%16384;if(used<16384)used++;
}
static int compareTime(const void *a,const void *b){LONGLONG x=*(LONGLONG*)a,y=*(LONGLONG*)b;return (x>y)-(x<y);}
static void timingSummary(wchar_t *s,size_t capacity){
 int i,n=0;LARGE_INTEGER now;LONGLONG prev=0,total=0;double ms=1000.0/frequency.QuadPart;
 QueryPerformanceCounter(&now);
 for(i=0;i<used;i++){
    LONGLONG v=arrival[(head-used+i+16384)%16384];
    if(v<now.QuadPart-2*frequency.QuadPart)continue;
    if(prev){sortedTimes[n++]=v-prev;total+=v-prev;}prev=v;
 }
 if(n<2||!total){lstrcpynW(s,tr(L"Move the selected mouse continuously.",L"请连续移动所选鼠标。"),(int)capacity);return;}
 qsort(sortedTimes,n,sizeof *sortedTimes,compareTime);
 formatWide(s,capacity,L"%.0f Hz     n = %d\r\nP50  %.3f ms     P95  %.3f ms     P99  %.3f ms",(double)n*frequency.QuadPart/total,n,ms*sortedTimes[(n-1)/2],ms*sortedTimes[(n-1)*95/100],ms*sortedTimes[(n-1)*99/100]);
}