#include "Shared.h"
#include <uiautomation.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <bit>
#pragma comment(lib,"advapi32.lib")
using Microsoft::WRL::ComPtr;

struct Handle {
    HANDLE h;
    ~Handle(){if(h) CloseHandle(h);}
};

// Compare the RGB range inside the icon with a conservative flatness threshold.
// Do not read windows covering the taskbar or save screenshots.
int contrast(HWND bar, POINT p, int radius) {
    for(int dx:{-radius,0,radius}) for(int dy:{-radius,0,radius})
        if(GetAncestor(WindowFromPoint({p.x+dx,p.y+dy}),GA_ROOT)!=bar) return -1;
    int w=radius*2;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-w,1,32,BI_RGB};
    auto dc=GetDC(nullptr);
    if(!dc) return -1;
    auto mem=CreateCompatibleDC(dc);
    void* pixels=nullptr;
    auto bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    auto old=mem && bmp?SelectObject(mem,bmp):nullptr;
    int range=-1;
    if(old && BitBlt(mem,0,0,w,w,dc,p.x-radius,p.y-radius,SRCCOPY) && GdiFlush()){
        for(int c=0;c<3;c++){
            auto data=static_cast<BYTE*>(pixels);
            int lo=255,hi=0;
            for(int i=c;i<w*w*4;i+=4){
                lo=std::min(lo,int(data[i]));
                hi=std::max(hi,int(data[i]));
            }
            range=std::max(range,hi-lo);
        }
    }
    if(old) SelectObject(mem,old);
    if(bmp) DeleteObject(bmp);
    if(mem) DeleteDC(mem);
    ReleaseDC(nullptr,dc);
    return range;
}

std::vector<POINT> scan(IUIAutomation* ui,HWND bar,int radius,bool verbose){
    std::vector<POINT> result;
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCondition> cond;
    ComPtr<IUIAutomationElementArray> buttons;
    VARIANT name{};
    name.vt=VT_BSTR;
    name.bstrVal=SysAllocString(L"Taskbar.TaskListButtonAutomationPeer");
    auto hr=ui->CreatePropertyCondition(UIA_ClassNamePropertyId,name,&cond);
    VariantClear(&name);
    if(FAILED(hr) || FAILED(ui->ElementFromHandle(bar,&root)) ||
       FAILED(root->FindAll(TreeScope_Descendants,cond.Get(),&buttons))) return result;
    int count=0;
    buttons->get_Length(&count);
    for(int i=0;i<count && result.size()<maxIcons;i++){
        ComPtr<IUIAutomationElement> el;
        RECT box{};
        if(FAILED(buttons->GetElement(i,&el)) || FAILED(el->get_CurrentBoundingRectangle(&box)) ||
           box.right-box.left<2*radius || box.bottom-box.top<2*radius) continue;
        POINT p{(box.left+box.right)/2,(box.top+box.bottom)/2};
        int n=contrast(bar,p,radius);
        if(verbose) printf("y=%ld contrast=%d %s\n",p.y,n,n<0?"covered":n<=12?"blank?":"visible");
        if(n>=0 && n<=12) result.push_back(p);
    }
    return result;
}

HRESULT attach(DWORD pid){
    Handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid)};
    wchar_t path[MAX_PATH],windows[MAX_PATH],exe[MAX_PATH];
    DWORD size=MAX_PATH;
    if(!process.h || !QueryFullProcessImageNameW(process.h,0,path,&size) ||
       !GetWindowsDirectoryW(windows,MAX_PATH) ||
       _wcsicmp(path,(std::wstring(windows)+L"\\explorer.exe").c_str())) return E_ACCESSDENIED;
    DWORD len=GetModuleFileNameW(nullptr,exe,MAX_PATH);
    if(!len || len>=MAX_PATH) return E_FAIL;
    auto dll=std::wstring(exe);
    dll.resize(dll.find_last_of(L'\\')+1);
    dll+=L"TaskbarIconFix.dll";
    if(GetFileAttributesW(dll.c_str())==INVALID_FILE_ATTRIBUTES) return E_FAIL;
    static auto init=reinterpret_cast<decltype(&InitializeXamlDiagnosticsEx)>(
        GetProcAddress(LoadLibraryExW(L"Windows.UI.Xaml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32),
                       "InitializeXamlDiagnosticsEx"));
    if(!init) return E_FAIL;
    for(int i=1;i<=16;i++){
        auto endpoint=L"VisualDiagConnection"+std::to_wstring(i);
        HRESULT hr=init(endpoint.c_str(),pid,L"",dll.c_str(),siteId,L"");
        if(hr!=HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) return hr;
    }
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

GUID desktop(){
    GUID id{};
    DWORD size=sizeof(id);
    if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops",
                    L"CurrentVirtualDesktop",RRF_RT_REG_BINARY,nullptr,&id,&size)!=ERROR_SUCCESS ||
       size!=sizeof(id)) return GUID_NULL;
    return id;
}

int run(bool inspect,bool one,bool soft=false){
    auto before=desktop();
    auto bar=FindWindowW(L"Shell_TrayWnd",nullptr);
    DWORD pid=0;
    RECT rect{};
    if(!bar || !GetWindowThreadProcessId(bar,&pid) || !GetWindowRect(bar,&rect) ||
       rect.right-rect.left>=rect.bottom-rect.top) return 2;
    ComPtr<IUIAutomation> ui;
    if(FAILED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&ui)))) return 2;
    int radius=std::clamp(MulDiv(7,GetDpiForWindow(bar),96),5,40);
    auto points=scan(ui.Get(),bar,radius,true);
    if(inspect || points.empty()) return 0;
    Sleep(350);
    auto again=scan(ui.Get(),bar,radius,false);
    if(desktop()!=before || FindWindowW(L"Shell_TrayWnd",nullptr)!=bar) return 0;
    Handle map{CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Request),channel)};
    if(!map.h || GetLastError()==ERROR_ALREADY_EXISTS) return 3;
    auto r=static_cast<Request*>(MapViewOfFile(map.h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Request)));
    if(!r) return 3;
    r->pid=pid;
    r->soft=soft;
    for(auto p:points){
        if(std::any_of(again.begin(),again.end(),[p](POINT q){return p.x==q.x && p.y==q.y;})){
            r->centers[r->count++]=p;
            if(one) break;
        }
    }
    int code=0;
    if(r->count){
        auto hr=attach(pid);
        for(int i=0;SUCCEEDED(hr) && i<40 && InterlockedCompareExchange(&r->restored,0,0)<r->count;i++) Sleep(50);
        Sleep(300);
        printf("attach=%08lX requested=%d matched=%ld restored=%ld errors=%ld\n",
               hr,r->count,r->matched,r->restored,r->errors);
        if(FAILED(hr) || r->restored!=r->count || r->errors) code=4;
        for(int i=0;i<maxIcons && i<r->count;i++){
            auto p=r->centers[i];
            int n=contrast(bar,p,radius);
            printf("after y=%ld contrast=%d\n",p.y,n);
            if(n<=12) code=5;
        }
    }
    UnmapViewOfFile(r);
    return code;
}

constexpr wchar_t stopName[]=L"Local\\TaskbarIconFix.Stop.1";
#include "Monitor.h"
int sessionLoop(HANDLE stop,HANDLE shell,Request* r,HANDLE wake,HANDLE done){
    Handle changed{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    if(!changed.h) return 3;
    HANDLE events[]{stop,shell,changed.h,done};
    HKEY key=nullptr;
    GUID last=desktop();
    Monitor monitor{r,wake,FindWindowW(L"Shell_TrayWnd",nullptr)};
    bool armed=false;
    int resultCode=0;
    for(;;){
        if(!key && RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops",
                               0,KEY_NOTIFY,&key)!=ERROR_SUCCESS) return 2;
        if(!armed){
            armed=RegNotifyChangeKeyValue(key,FALSE,REG_NOTIFY_CHANGE_LAST_SET,changed.h,TRUE)==ERROR_SUCCESS;
            if(!armed){RegCloseKey(key);return 2;}
        }
        auto now=GetTickCount64();
        DWORD result=WaitForMultipleObjects(4,events,FALSE,monitor.timeout(now));
        if(result==WAIT_OBJECT_0) break;
        if(result==WAIT_OBJECT_0+1 || result==WAIT_FAILED || r->state==3){resultCode=4;break;}
        if(result==WAIT_OBJECT_0+2){
            armed=false;
            auto id=desktop();
            if(id!=last){
                last=id;
                InterlockedExchange64(&r->switchAt,LONG64(GetTickCount64()));
                monitor.cancel();
            }
            continue;
        }
        if(result==WAIT_OBJECT_0+3) monitor.reply(last);
        else monitor.tick(last);
    }
    if(key) RegCloseKey(key);
    return resultCode;
}

int session(HANDLE stop,bool guard){
    HWND bar=FindWindowW(L"Shell_TrayWnd",nullptr);
    DWORD pid=0;
    RECT rect{};
    if(!bar || !GetWindowThreadProcessId(bar,&pid) || !GetWindowRect(bar,&rect) ||
       rect.right-rect.left>=rect.bottom-rect.top) return 2;
    Handle shell{OpenProcess(SYNCHRONIZE,FALSE,pid)};
    Handle wake{CreateEventW(nullptr,FALSE,FALSE,wakeName)};
    Handle done{CreateEventW(nullptr,FALSE,FALSE,doneName)};
    if(!shell.h || !wake.h || !done.h) return 3;
    Handle map{CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Request),watchChannel)};
    if(!map.h || GetLastError()==ERROR_ALREADY_EXISTS) return 3;
    auto r=static_cast<Request*>(MapViewOfFile(map.h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Request)));
    if(!r) return 3;
    r->pid=pid;
    r->owner=GetCurrentProcessId();
    r->guard=guard;
    auto hr=attach(pid);
    for(int i=0;SUCCEEDED(hr) && i<80 && !InterlockedCompareExchange(&r->state,0,0);i++)
        if(WaitForSingleObject(stop,25)!=WAIT_TIMEOUT) break;
    printf("attach=%08lX state=%ld errors=%ld\n",hr,r->state,r->errors);
    fflush(stdout);
    int status=r->state==1?sessionLoop(stop,shell.h,r,wake.h,done.h):4;
    if(InterlockedExchange(&r->state,2)==1){
        SetEvent(wake.h);
        while(InterlockedCompareExchange(&r->state,2,2)==2 &&
              WaitForSingleObject(done.h,1000)==WAIT_OBJECT_0){}
    }
    UnmapViewOfFile(r);
    return status;
}
int watch(bool guard){
    Handle stop{CreateEventW(nullptr,TRUE,FALSE,stopName)};
    if(!stop.h || GetLastError()==ERROR_ALREADY_EXISTS) return 3;
    DWORD retry=15000;
    while(session(stop.h,guard)!=0){
        if(WaitForSingleObject(stop.h,retry)!=WAIT_TIMEOUT) break;
        retry=std::min(300000ul,retry*2);
    }
    return 0;
}

int status(){
    Handle map{OpenFileMappingW(FILE_MAP_READ,FALSE,watchChannel)};
    if(!map.h){puts("No active session");return 3;}
    auto r=static_cast<const Request*>(MapViewOfFile(map.h,FILE_MAP_READ,0,0,sizeof(Request)));
    if(!r) return 3;
    printf("host=%lu explorer=%lu state=%ld switches=%ld visible=%ld changed=%ld "
           "dispatch_us=%ld restored_total=%ld verified_total=%ld remaining=%ld covered=%ld errors=%ld\n",
           r->owner,r->pid,r->state,r->sequence,r->inspected,r->changed,r->micros,r->restored,
           r->verified,r->pending,r->covered,r->errors);
    printf("guard=%ld layouts=%ld parked=%ld suppressed=%ld returned=%ld peak_us=%ld\n",
           r->guard,r->layouts,r->parked,r->suppressed,r->returned,r->peakUs);
    printf("offscreen=%ld early_return=%ld reset_done=%ld\n",r->recycled,r->early,r->resetDone);
    printf("motion_rows=%ld row_slides=%ld icon_slides=%ld other_slides=%ld motion_errors=%ld\n",
           r->candidates,r->rowSlides,r->iconSlides,r->otherSlides,r->motionErrors);
    UnmapViewOfFile(r);
    return 0;
}
int wmain(int argc,wchar_t** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc==2 && !wcscmp(argv[1],L"--status")) return status();
    if(argc==2 && !wcscmp(argv[1],L"--stop")){
        Handle stop{OpenEventW(EVENT_MODIFY_STATE,FALSE,stopName)};
        return stop.h && SetEvent(stop.h)?0:3;
    }
    bool guard=argc==2 && !wcscmp(argv[1],L"--guard");
    bool monitor=guard || (argc==2 && !wcscmp(argv[1],L"--watch"));
    DWORD processes[2]{};
    if(monitor && GetConsoleProcessList(processes,2)==1){
        // Only detach a private console, never hide a user's existing terminal.
        FreeConsole();
    }
    bool soft=argc==2 && !wcscmp(argv[1],L"--soft");
    if(argc!=2 || (!monitor && !soft && wcscmp(argv[1],L"--check") && wcscmp(argv[1],L"--one") && wcscmp(argv[1],L"--fix"))){
        puts("TaskbarIconFix --check | --one | --soft | --fix | --watch | --guard | --status | --stop");
        return 1;
    }
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return 2;
    int code=monitor?watch(guard):run(!wcscmp(argv[1],L"--check"),soft || !wcscmp(argv[1],L"--one"),soft);
    CoUninitialize();
    return code;
}
