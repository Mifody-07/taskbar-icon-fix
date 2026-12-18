#pragma once

// The taskbar's item entrance uses the XAML Translation facade, which is
// separate from the hand-out Visual's Offset and its property set.
struct Motion {
    static bool recent(LONG64 now,LONG64 stamp){
        return stamp>0 && stamp<=now && now-stamp<=220;
    }
    static void seek(Element const& el,Request* r,LONG& counter) noexcept {
        if(!el) return;
        try {
            auto pos=el.Translation();
            if(pos.y!=0 || pos.z!=0 || !(std::abs(pos.x)>0.1f && std::abs(pos.x)<=128)) return;
            el.Translation({0,0,0});
            InterlockedIncrement(&counter);
        } catch(...) {InterlockedIncrement(&r->motionErrors);}
    }
    static void apply(Element const& btn,Request* r){
        if(!btn.IsLoaded() || btn.Visibility()!=x::Visibility::Visible || !Tree::GetChildrenCount(btn)) return;
        auto panel=Tree::GetChild(btn,0).try_as<c::Grid>();
        if(!panel || panel.Name()!=L"IconPanel") return;
        InterlockedIncrement(&r->candidates);
        seek(btn,r,r->rowSlides);
        seek(panel,r,r->rowSlides);
        int n=Tree::GetChildrenCount(panel);
        for(int j=0;j<n;++j){
            auto child=Tree::GetChild(panel,j).try_as<Element>();
            if(!child || child.Visibility()!=x::Visibility::Visible) continue;
            if(child.Name()==L"Icon") seek(child,r,r->iconSlides);
            else seek(child,r,r->otherSlides);
        }
    }
    using Batch=std::vector<winrt::weak_ref<Element>>;
    static winrt::fire_and_forget returned(Batch rows,winrt::weak_ref<Element> list,
                                          std::shared_ptr<View> view){
        auto r=view->data;
        try{
            auto root=list.get();
            if(!root) co_return;
            auto dispatcher=root.Dispatcher();
            root=nullptr;
            // Layout and the registry notification can arrive in either order.
            // The shell may queue the entrance after the first layout.
            for(int pass=0;pass<3;++pass){
                if(pass) co_await winrt::resume_after(std::chrono::milliseconds(pass==1?24:64));
                co_await winrt::resume_foreground(dispatcher);
                if(r->state!=1) co_return;
                if(!recent(LONG64(GetTickCount64()),InterlockedCompareExchange64(&r->switchAt,0,0))) continue;
                if(GetAsyncKeyState(VK_LBUTTON)&0x8000) co_return;
                auto parent=list.get();
                if(!parent || !parent.IsLoaded()) co_return;
                for(auto const& row:rows){
                    auto btn=row.get();
                    if(!btn || Tree::GetParent(btn)!=parent) continue;
                    auto p=btn.TransformToVisual(parent).TransformPoint({0,0});
                    if(p.Y>=0 && p.Y<parent.ActualHeight()) apply(btn,r);
                }
            }
        }catch(...){InterlockedIncrement(&r->motionErrors);}
    }
};
