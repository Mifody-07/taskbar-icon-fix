#pragma once
// The EXE sees only screen coordinates. Weak references remain on the XAML
// thread so a recycled row cannot turn a stale measurement into a repair.
struct Candidate {
    winrt::weak_ref<c::Image> image;
    winrt::weak_ref<x::Media::ImageSource> source;
    POINT center;
};

inline bool locate(c::Image const& img,RECT const& bar,POINT& p){
    if(!img || !img.IsLoaded() || img.Visibility()!=x::Visibility::Visible ||
       img.Opacity()!=1 || img.ActualWidth()<8 || img.ActualHeight()<8) return false;
    auto pt=img.TransformToVisual(nullptr).TransformPoint(
        {float(img.ActualWidth()/2),float(img.ActualHeight()/2)});
    auto scale=img.XamlRoot().RasterizationScale();
    p={bar.left+LONG(std::lround(pt.X*scale)),bar.top+LONG(std::lround(pt.Y*scale))};
    return PtInRect(&bar,p);
}

inline void inventory(x::FrameworkElement const& list,RECT const& bar,
                      std::vector<Candidate>& rows,Request* r){
    rows.clear();
    const int count=std::min(Tree::GetChildrenCount(list),maxIcons*2);
    for(int i=0;i<count && rows.size()<maxIcons;++i){
        auto btn=Tree::GetChild(list,i).try_as<x::FrameworkElement>();
        if(!btn || btn.Name()!=L"TaskListButton" || !btn.IsLoaded() ||
           btn.Visibility()!=x::Visibility::Visible || !Tree::GetChildrenCount(btn)) continue;
        auto panel=Tree::GetChild(btn,0).try_as<c::Grid>();
        if(!panel || panel.Name()!=L"IconPanel") continue;
        const int children=Tree::GetChildrenCount(panel);
        for(int j=0;j<children;++j){
            auto img=Tree::GetChild(panel,j).try_as<c::Image>();
            POINT p{};
            if(!img || img.Name()!=L"Icon" || !locate(img,bar,p)) continue;
            auto src=img.Source();
            auto bmp=src.try_as<x::Media::Imaging::BitmapSource>();
            if(!bmp || !bmp.PixelWidth() || !bmp.PixelHeight()) break;
            r->centers[rows.size()]=p;
            rows.push_back({winrt::make_weak(img),winrt::make_weak(src),p});
            break;
        }
    }
    r->inspected=int(rows.size());
    r->changed=0;
}

inline void repair(HWND hwnd,RECT const& bar,std::vector<Candidate> const& rows,
                   std::shared_ptr<View> const& session,LONG ticket){
    auto r=session->data;
    ULONGLONG accepted=0;
    for(size_t i=0;i<rows.size();++i){
        if(!(r->selected & (1ull<<i))) continue;
        auto const& row=rows[i];
        auto icon=row.image.get();
        POINT p{};
        if(!locate(icon,bar,p) || p.x!=row.center.x || p.y!=row.center.y ||
           !icon.Source() || row.source.get()!=icon.Source() ||
           GetAncestor(WindowFromPoint(p),GA_ROOT)!=hwnd) continue;
        redraw(icon,session,ticket);
        accepted|=1ull<<i;
        ++r->changed;
    }
    r->selected=accepted;
}

inline winrt::fire_and_forget listen(std::shared_ptr<View> session,
    winrt::weak_ref<x::FrameworkElement> weak,winrt::Windows::UI::Core::CoreDispatcher dispatcher){
    auto r=session->data;
    winrt::handle wake{OpenEventW(SYNCHRONIZE,FALSE,wakeName)};
    winrt::handle done{OpenEventW(EVENT_MODIFY_STATE,FALSE,doneName)};
    winrt::handle owner{OpenProcess(SYNCHRONIZE,FALSE,r->owner)};
    std::shared_ptr<Recycling> guard;
    try {
        std::vector<Candidate> rows;
        LONG inventoryTicket=-1;
        auto hwnd=FindWindowW(L"Shell_TrayWnd",nullptr);
        if(wake && done && owner){
            if(r->guard){
                co_await winrt::resume_foreground(dispatcher);
                if(auto list=weak.get()){
                    guard=std::make_shared<Recycling>();
                    guard->start(list,session);
                }
            }
            while(InterlockedCompareExchange(&r->state,1,1)==1){
                co_await winrt::resume_background();
                bool signaled=co_await winrt::resume_on_signal(wake.get(),std::chrono::seconds(30));
                if(WaitForSingleObject(owner.get(),0)!=WAIT_TIMEOUT || r->state!=1) break;
                if(!signaled) continue;
                co_await winrt::resume_foreground(dispatcher,winrt::Windows::UI::Core::CoreDispatcherPriority::Low);
                if(r->state!=1) break;
                auto list=weak.get();
                RECT bar{};
                if(!list || !list.IsLoaded() || !GetWindowRect(hwnd,&bar) ||
                   bar.right-bar.left>=bar.bottom-bar.top) break;
                auto start=std::chrono::steady_clock::now();
                LONG ticket=r->ticket;
                if(ticket==InterlockedCompareExchange(&r->sequence,0,0)){
                    if(!r->selected){
                        inventory(list,bar,rows,r);
                        inventoryTicket=ticket;
                    } else if(inventoryTicket==ticket){
                        repair(hwnd,bar,rows,session,ticket);
                        inventoryTicket=-1;
                    }
                }
                r->micros=LONG(std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now()-start).count());
                InterlockedExchange(&r->completed,ticket);
                SetEvent(done.get());
            }
        }
    } catch(...) {InterlockedIncrement(&r->errors);}
    if(guard) try {
        co_await winrt::resume_foreground(dispatcher);
        guard->stop();
        guard.reset();
    } catch(...){InterlockedIncrement(&r->errors);}
    InterlockedExchange(&r->state,3);
    if(done) SetEvent(done.get());
}
