#pragma once
// Work only on the primary vertical task list. Never edit a shared animation
// collection: multiple buttons can refer to the same instance.
namespace comp=winrt::Windows::UI::Composition;
using Preview=x::Hosting::ElementCompositionPreview;
using Element=x::FrameworkElement;

struct Fade {
    winrt::weak_ref<Element> element;
    comp::ImplicitAnimationCollection saved{nullptr};

    void park(Element const& el,Request* r){
        if(!el) return;
        auto visual=Preview::GetElementVisual(el);
        auto animations=visual.ImplicitAnimations();
        if(!animations || animations.Size()!=1 || !animations.HasKey(L"Opacity")) return;
        auto fade=animations.Lookup(L"Opacity").try_as<comp::ScalarKeyFrameAnimation>();
        if(!fade || fade.Target()!=L"Opacity" || fade.Duration().count()/10000!=83 ||
           fade.DelayTime().count()!=0) return;
        element=winrt::make_weak(el);
        saved=animations;
        visual.ImplicitAnimations(nullptr);
        InterlockedIncrement(&r->suppressed);
    }
    void restore(){
        if(!saved) return;
        if(auto el=element.get()){
            auto visual=Preview::GetElementVisual(el);
            if(!visual.ImplicitAnimations()) visual.ImplicitAnimations(saved);
        }
        saved=nullptr;
    }
    void visible(Element const& el){
        if(!saved) return;
        // Visible rows have no parked fade. Let Explorer own any new collection.
        if(el && el==element.get() && el.Opacity()==1 && el.Visibility()==x::Visibility::Visible){
            auto visual=Preview::GetElementVisual(el);
            if(!visual.ImplicitAnimations() && visual.Opacity()==1)
                visual.StopAnimation(L"Opacity");
        }
        saved=nullptr;
    }
};

struct Recycling : std::enable_shared_from_this<Recycling> {
    struct Row {
        winrt::weak_ref<Element> button;
        Fade outer,inner;
        bool parked=false;
    };
    std::vector<Row> rows;
    winrt::weak_ref<Element> list;
    winrt::event_token token{};
    std::shared_ptr<View> session;
    bool inside=false;

    static c::Image image(Element const& button){
        if(!Tree::GetChildrenCount(button)) return nullptr;
        auto panel=Tree::GetChild(button,0).try_as<c::Grid>();
        if(!panel || panel.Name()!=L"IconPanel") return nullptr;
        int count=Tree::GetChildrenCount(panel);
        for(int i=0;i<count;++i){
            auto img=Tree::GetChild(panel,i).try_as<c::Image>();
            if(img && img.Name()==L"Icon") return img;
        }
        return nullptr;
    }
    void update(){
        auto r=session->data;
        auto root=list.get();
        if(!root || !root.IsLoaded() || root.ActualHeight()<=root.ActualWidth()) return;
        auto start=std::chrono::steady_clock::now();
        std::erase_if(rows,[](auto const& row){return !row.button.get();});
        const int count=std::min(Tree::GetChildrenCount(root),maxIcons*2);
        for(int i=0;i<count;++i){
            auto btn=Tree::GetChild(root,i).try_as<Element>();
            if(!btn || btn.Name()!=L"TaskListButton" || !btn.IsLoaded()) continue;
            auto point=btn.TransformToVisual(root).TransformPoint({0,0});
            bool parked=point.X<=-10000 && point.Y<=-10000;
            auto it=std::find_if(rows.begin(),rows.end(),[&](auto const& row){return row.button.get()==btn;});
            if(parked){
                if(it==rows.end()){
                    if(rows.size()>=maxIcons*2) continue;
                    rows.push_back({winrt::make_weak(btn)});
                    it=rows.end()-1;
                }
                if(!it->parked){
                    it->parked=true;
                    InterlockedIncrement(&r->parked);
                }
                if(!it->outer.saved) it->outer.park(btn,r);
                if(!it->inner.saved) it->inner.park(image(btn),r);
            } else if(it!=rows.end() && it->parked && point.Y>=0 && point.Y<root.ActualHeight()){
                it->parked=false;
                it->outer.visible(btn);
                it->inner.visible(image(btn));
                InterlockedIncrement(&r->returned);
            }
        }
        InterlockedIncrement(&r->layouts);
        LONG us=LONG(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-start).count());
        if(us>r->peakUs) InterlockedExchange(&r->peakUs,us);
    }
    void start(Element const& root,std::shared_ptr<View> const& view){
        session=view;
        list=winrt::make_weak(root);
        token=root.LayoutUpdated([weak=weak_from_this()](auto&&,auto&&) noexcept {
            auto self=weak.lock();
            if(!self || self->inside || self->session->data->state!=1) return;
            self->inside=true;
            try {self->update();} catch(...){InterlockedIncrement(&self->session->data->errors);}
            self->inside=false;
        });
        update();
    }
    void stop() noexcept {
        try{if(auto root=list.get()) root.LayoutUpdated(token);}catch(...){}
        for(auto& row:rows){
            try{row.outer.restore();}catch(...){}
            try{row.inner.restore();}catch(...){}
        }
        rows.clear();
    }
};
