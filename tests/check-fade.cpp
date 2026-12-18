// The test runs in its own XAML host and never connects to Explorer.
#include "../Refresh.cpp"
#include <cassert>
#include <cstdio>
int main(){
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    try {
        puts("start XAML");
        auto manager=x::Hosting::WindowsXamlManager::InitializeForCurrentThread();
        puts("create visuals");
        {
            c::Image image,peer;
            auto v=Preview::GetElementVisual(image);
            auto other=Preview::GetElementVisual(peer);
            auto compositor=v.Compositor();
            auto make=[&](int ms){
                auto a=compositor.CreateScalarKeyFrameAnimation();
                a.Target(L"Opacity");
                a.Duration(std::chrono::milliseconds(ms));
                a.InsertExpressionKeyFrame(1.0f,L"this.FinalValue");
                auto result=compositor.CreateImplicitAnimationCollection();
                result.Insert(L"Opacity",a);
                return result;
            };
            Request r{};
            Fade fade;
            puts("configure animations");
            auto target=make(83), unrelated=make(150);
            other.ImplicitAnimations(target);
            v.ImplicitAnimations(unrelated);
            fade.park(image,&r);
            assert(r.suppressed==0 && v.ImplicitAnimations()==unrelated);
            v.ImplicitAnimations(target);
            fade.park(image,&r);
            assert(r.suppressed==1 && !v.ImplicitAnimations());
            assert(other.ImplicitAnimations()==target && target.Size()==1);
            fade.restore();
            assert(v.ImplicitAnimations()==target);
            fade.park(image,&r);
            v.ImplicitAnimations(unrelated);
            fade.restore();
            assert(v.ImplicitAnimations()==unrelated);
            v.ImplicitAnimations(target);
            fade.park(image,&r);
            fade.visible(image);
            assert(!fade.saved && !v.ImplicitAnimations() && v.Opacity()==1);
            puts("PASS: nonmatching fade, suppression, isolation, undo, replacement, reuse");
            assert(!Motion::recent(150,0) && !Motion::recent(400,100) && Motion::recent(140,100));
            Motion::seek(image,&r);
            assert(!r.motionErrors && !r.offsets && !r.translations && !r.matrices);
            auto slide=compositor.CreateScalarKeyFrameAnimation();
            slide.Duration(std::chrono::milliseconds(200));
            slide.InsertKeyFrame(0,-48);
            slide.InsertKeyFrame(1,0);
            v.StartAnimation(L"Offset.Y",slide);
            Motion::seek(image,&r);
            assert(!r.offsets && !r.motionErrors);
            v.StopAnimation(L"Offset.Y");
            v.StartAnimation(L"Offset.X",slide);
            Motion::seek(image,&r);
            if(r.offsets!=1 || r.motionErrors) return 2;
            v.StopAnimation(L"Offset.X");
            v.Properties().InsertVector3(L"Translation",{0,0,0});
            v.Properties().StartAnimation(L"Translation.X",slide);
            Motion::seek(image,&r);
            if(r.translations!=1 || r.motionErrors) return 3;
            v.Properties().StopAnimation(L"Translation.X");
            puts("PASS: desktop time window, idle visual, Offset.Y ignored, Offset.X and Translation.X");
            image.Source(x::Media::Imaging::WriteableBitmap(32,32));
            auto prop=x::UIElement::VisibilityProperty();
            OffscreenReset reset;
            assert(reset.hide(image) && image.Visibility()==x::Visibility::Collapsed);
            reset.restore(&r,true);
            reset.restore(&r,false);
            assert(r.early==1 && r.resetDone==1 && image.Visibility()==x::Visibility::Visible);
            assert(image.ReadLocalValue(prop)==x::DependencyProperty::UnsetValue());
            image.Visibility(x::Visibility::Visible);
            OffscreenReset local;
            assert(local.hide(image));
            local.restore(&r,false);
            assert(r.resetDone==2 && image.Visibility()==x::Visibility::Visible);
            assert(image.ReadLocalValue(prop)!=x::DependencyProperty::UnsetValue());
            image.Visibility(x::Visibility::Collapsed);
            assert(!local.hide(image));
            puts("PASS: offscreen reset, early return, duplicate restore, local and inherited visibility");
        }
        manager.Close();
        return 0;
    }catch(winrt::hresult_error const& e){
        printf("HRESULT %08lX\n",long(e.code()));
        return 1;
    }
}
