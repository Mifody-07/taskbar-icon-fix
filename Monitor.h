#pragma once
// One narrow screen read for the whole batch, on the host process only.
// Never count a covered or unreadable button as blank or repaired.
struct Sample {
    ULONGLONG readable{}, blank{};
};
inline Sample sample(HWND bar,Request const& r,ULONGLONG filter){
    RECT bounds{};
    if(!GetWindowRect(bar,&bounds) || bounds.right-bounds.left>512 ||
       bounds.bottom-bounds.top>16384) return {};
    const int radius=std::clamp(MulDiv(8,GetDpiForWindow(bar),96),6,48);
    RECT area{};
    ULONGLONG mask=0;
    int count=std::clamp(int(r.inspected),0,maxIcons);
    for(int i=0;i<count;++i){
        if(!(filter&(1ull<<i))) continue;
        POINT p=r.centers[i];
        if(!PtInRect(&bounds,p)) continue;
        RECT box{p.x-radius,p.y-radius,p.x+radius,p.y+radius};
        if(box.left<bounds.left || box.right>bounds.right || box.top<bounds.top ||
           box.bottom>bounds.bottom) continue;
        if(GetAncestor(WindowFromPoint(p),GA_ROOT)!=bar ||
           GetAncestor(WindowFromPoint({box.left,box.top}),GA_ROOT)!=bar ||
           GetAncestor(WindowFromPoint({box.right-1,box.bottom-1}),GA_ROOT)!=bar) continue;
        UnionRect(&area,&area,&box);
        mask|=1ull<<i;
    }
    if(!mask) return {};
    int w=area.right-area.left,h=area.bottom-area.top;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
    auto dc=GetDC(nullptr);
    if(!dc) return {};
    auto mem=CreateCompatibleDC(dc);
    void* pixels=nullptr;
    auto bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    auto old=mem && bmp?SelectObject(mem,bmp):nullptr;
    Sample out;
    if(old && BitBlt(mem,0,0,w,h,dc,area.left,area.top,SRCCOPY) && GdiFlush()){
        auto data=static_cast<BYTE*>(pixels);
        for(int i=0;i<count;++i){
            auto bit=1ull<<i;
            if(!(mask&bit)) continue;
            POINT p=r.centers[i];
            if(p.x<area.left+radius || p.x>area.right-radius ||
               p.y<area.top+radius || p.y>area.bottom-radius ||
               GetAncestor(WindowFromPoint(p),GA_ROOT)!=bar) continue;
            int left=p.x-area.left-radius,top=p.y-area.top-radius;
            int range=0;
            for(int c=0;c<3 && range<=12;++c){
                int lo=255,hi=0;
                for(int y=0;y<radius*2;++y){
                    auto row=data+4*((top+y)*w+left)+c;
                    for(int x=0;x<radius*2;++x){
                        lo=std::min(lo,int(row[4*x]));
                        hi=std::max(hi,int(row[4*x]));
                    }
                }
                range=std::max(range,hi-lo);
            }
            out.readable|=bit;
            if(range<=12) out.blank|=bit;
        }
    }
    if(old) SelectObject(mem,old);
    if(bmp) DeleteObject(bmp);
    if(mem) DeleteDC(mem);
    ReleaseDC(nullptr,dc);
    return out;
}

struct Monitor {
    Request* r;
    HANDLE wake;
    HWND bar;
    enum Phase { Idle, Inventory, Confirm, Verify, WaitForBar };
    Phase phase=Inventory;
    static constexpr DWORD settle=400;
    ULONGLONG due=GetTickCount64()+settle, candidates=0;
    bool busy=false;

    DWORD timeout(ULONGLONG now) const {
        return busy || phase==Idle?INFINITE:now<due?DWORD(due-now):0;
    }
    void cancel(){
        InterlockedIncrement(&r->sequence);
        candidates=0;
        phase=Inventory;
        due=GetTickCount64()+settle;
    }
    void send(ULONGLONG selected){
        r->ticket=r->sequence;
        r->selected=selected;
        busy=true;
        SetEvent(wake);
    }
    void finish(){
        phase=Idle;
        printf("event=%ld inspected=%ld covered=%ld targets=%ld verified_total=%ld remaining=%ld errors=%ld\n",
               r->sequence,r->inspected,r->covered,r->changed,r->verified,r->pending,r->errors);
        fflush(stdout);
    }
    void reply(GUID const& last){
        busy=false;
        if(r->completed!=r->sequence || desktop()!=last) return;
        if(phase==Confirm){
            candidates&=r->selected;
            if(!candidates){finish();return;}
            phase=Verify;
            due=GetTickCount64()+230;
            return;
        }
        auto first=sample(bar,*r,~0ull);
        r->covered=r->inspected-std::popcount(first.readable);
        candidates=first.blank;
        r->pending=std::popcount(candidates);
        if(!first.readable && r->inspected>0){
            phase=WaitForBar;
            due=GetTickCount64()+2000;
            return;
        }
        if(!candidates){finish();return;}
        phase=Confirm;
        due=GetTickCount64()+110;
    }
    void tick(GUID const& last){
        if(desktop()!=last){phase=Idle;return;}
        if(phase==WaitForBar){
            // While occluded, check window ownership only, never read pixels.
            if(GetAncestor(WindowFromPoint(r->centers[0]),GA_ROOT)!=bar){
                due=GetTickCount64()+2000;
                return;
            }
            phase=Inventory;
            due=GetTickCount64()+settle;
            return;
        }
        if(phase==Inventory){send(0);return;}
        auto result=sample(bar,*r,candidates);
        r->pending=std::popcount(result.blank);
        if(phase==Confirm){
            candidates&=result.blank;
            if(candidates && desktop()==last){send(candidates);return;}
        }else if(phase==Verify && desktop()==last){
            r->verified+=std::popcount(candidates & result.readable & ~result.blank);
        }
        finish();
    }
};
