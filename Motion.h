#pragma once

// Only seek animations already owned by Windows. Do not write visual offsets:
// the repeater still needs to move rows during drag and layout.
struct Motion {
    static bool recent(LONG64 now,LONG64 stamp){
        return stamp>0 && stamp<=now && now-stamp<=220;
    }
    static bool finish(comp::CompositionObject const& target,PCWSTR name,LONG& counter){
        auto controller=target.TryGetAnimationController(name);
        if(!controller) return false;
        controller.Progress(1.0f);
        InterlockedIncrement(&counter);
        return true;
    }
    static void seek(Element const& el,Request* r) noexcept {
        if(!el) return;
        try {
            auto v=Preview::GetElementVisual(el);
            if(!finish(v,L"Offset",r->offsets))
                finish(v,L"Offset.X",r->offsets);
            finish(v,L"TransformMatrix._41",r->matrices);
            auto properties=v.Properties();
            winrt::Windows::Foundation::Numerics::float3 translation{};
            if(properties.TryGetVector3(L"Translation",translation)==comp::CompositionGetValueStatus::Succeeded &&
               !finish(properties,L"Translation",r->translations))
                finish(properties,L"Translation.X",r->translations);
        } catch(...) {InterlockedIncrement(&r->motionErrors);}
    }
    static void apply(Element const& btn,Request* r){
        if(!btn.IsLoaded() || btn.Visibility()!=x::Visibility::Visible || !Tree::GetChildrenCount(btn)) return;
        auto panel=Tree::GetChild(btn,0).try_as<c::Grid>();
        if(!panel || panel.Name()!=L"IconPanel") return;
        InterlockedIncrement(&r->candidates);
        seek(btn,r);
        seek(panel,r);
        int n=Tree::GetChildrenCount(panel);
        for(int j=0;j<n;++j){
            auto img=Tree::GetChild(panel,j).try_as<c::Image>();
            if(img && img.Name()==L"Icon"){seek(img,r);break;}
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
            // Retry once after the compositor has had a chance to start the slide.
            for(int pass=0;pass<2;++pass){
                if(pass) co_await winrt::resume_after(std::chrono::milliseconds(32));
                co_await winrt::resume_foreground(dispatcher);
                if(r->state!=1) co_return;
                if(!recent(LONG64(GetTickCount64()),InterlockedCompareExchange64(&r->switchAt,0,0))) continue;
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
