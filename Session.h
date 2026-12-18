#pragma once
// Included from Refresh.cpp. Keep only weak references between desktop changes:
// the repeater can recycle a button, its image, or its source independently.
struct Seen {
    winrt::weak_ref<c::Image> image;
    winrt::weak_ref<x::Media::ImageSource> source;
    int row;
};

inline void refreshChanged(x::FrameworkElement const& list, std::vector<Seen>& previous,
                           std::shared_ptr<View> const& session) {
    auto r=session->data;
    auto start=std::chrono::steady_clock::now();
    std::vector<Seen> current;
    int changed=0;
    auto height=list.ActualHeight();
    const int count=std::min(Tree::GetChildrenCount(list),maxIcons*2);
    current.reserve(count);
    for(int i=0;i<count;++i){
        auto btn=Tree::GetChild(list,i).try_as<x::FrameworkElement>();
        if(!btn || btn.Name()!=L"TaskListButton" || !btn.IsLoaded() ||
           btn.Visibility()!=x::Visibility::Visible || !Tree::GetChildrenCount(btn)) continue;
        auto y=btn.TransformToVisual(list).TransformPoint({0,0}).Y;
        if(y<0 || y>=height) continue;
        auto panel=Tree::GetChild(btn,0).try_as<c::Grid>();
        if(!panel || panel.Name()!=L"IconPanel") continue;
        const int children=Tree::GetChildrenCount(panel);
        for(int j=0;j<children;++j){
            auto img=Tree::GetChild(panel,j).try_as<c::Image>();
            if(!img || img.Name()!=L"Icon" || img.Visibility()!=x::Visibility::Visible) continue;
            auto src=img.Source();
            if(!src || !src.try_as<x::Media::Imaging::BitmapSource>()) break;
            int row=int(y);
            bool same=std::any_of(previous.begin(),previous.end(),[&](auto const& old){
                return old.row==row && old.image.get()==img && old.source.get()==src;
            });
            current.push_back({winrt::make_weak(img),winrt::make_weak(src),row});
            if(!same){
                ++changed;
                pulse(img,session);
            }
            break;
        }
    }
    previous.swap(current);
    r->inspected=int(previous.size());
    r->changed=changed;
    r->micros=LONG(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-start).count());
}

// No timer on the shell thread. Wait off-thread and let user input go first.
inline winrt::fire_and_forget listen(std::shared_ptr<View> session,
    winrt::weak_ref<x::FrameworkElement> weak,winrt::Windows::UI::Core::CoreDispatcher dispatcher){
    auto r=session->data;
    winrt::handle wake{OpenEventW(SYNCHRONIZE,FALSE,wakeName)};
    winrt::handle done{OpenEventW(EVENT_MODIFY_STATE,FALSE,doneName)};
    winrt::handle owner{OpenProcess(SYNCHRONIZE,FALSE,r->owner)};
    try {
        std::vector<Seen> previous;
        if(wake && done && owner){
            while(InterlockedCompareExchange(&r->state,1,1)==1){
                co_await winrt::resume_background();
                bool signaled=co_await winrt::resume_on_signal(wake.get(),std::chrono::seconds(30));
                if(WaitForSingleObject(owner.get(),0)!=WAIT_TIMEOUT || r->state!=1) break;
                if(!signaled) continue;
                auto seq=InterlockedCompareExchange(&r->sequence,0,0);
                co_await winrt::resume_foreground(dispatcher,winrt::Windows::UI::Core::CoreDispatcherPriority::Low);
                if(r->state!=1) break;
                auto list=weak.get();
                if(!list || !list.IsLoaded()) break;
                if(seq!=InterlockedCompareExchange(&r->sequence,0,0)) continue;
                refreshChanged(list,previous,session);
                SetEvent(done.get());
            }
        }
    } catch(...) {InterlockedIncrement(&r->errors);}
    InterlockedExchange(&r->state,3);
    if(done) SetEvent(done.get());
}
