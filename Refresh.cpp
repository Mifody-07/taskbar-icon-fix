#include "Shared.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.Threading.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <memory>
#include <vector>
#include <algorithm>

namespace x=winrt::Windows::UI::Xaml;
namespace c=x::Controls;
using Tree=x::Media::VisualTreeHelper;

struct View {
    HANDLE file;
    Request* data=file?static_cast<Request*>(MapViewOfFile(file,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(Request))):nullptr;
    ~View(){ if(data) UnmapViewOfFile(data); if(file) CloseHandle(file); }
    explicit View(PCWSTR name=channel):file(OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,FALSE,name)){}
};

// Ask the compositor for a new frame without changing size or visibility.
winrt::fire_and_forget pulse(c::Image icon,std::shared_ptr<View> view) {
    auto r=view->data;
    try {
        auto dispatcher=icon.Dispatcher();
        if(!icon.IsLoaded() || icon.Opacity()!=1) co_return;
        auto prop=x::UIElement::OpacityProperty();
        if(icon.GetBindingExpression(prop)) co_return;
        bool local=icon.ReadLocalValue(prop)!=x::DependencyProperty::UnsetValue();
        constexpr double level=0.999;
        icon.Opacity(level);
        co_await winrt::resume_after(std::chrono::milliseconds(35));
        co_await winrt::resume_foreground(dispatcher);
        if(std::abs(icon.Opacity()-level)<0.00001 && !icon.GetBindingExpression(prop)){
            if(local) icon.Opacity(1);
            else icon.ClearValue(prop);
            InterlockedIncrement(&r->restored);
        }
    } catch(...) { InterlockedIncrement(&r->errors); }
}

// Keep the element on its own dispatcher and restore the original local value.
winrt::fire_and_forget redraw(c::Image icon, std::shared_ptr<View> view,LONG ticket=-1) {
    auto r=view->data;
    bool hidden=false, local=false;
    try {
        auto dispatcher=icon.Dispatcher();
        if(ticket<0) co_await winrt::resume_foreground(dispatcher);
        else if(r->state!=1 || ticket!=r->sequence) co_return;
        if(!icon.IsLoaded() || icon.Visibility()!=x::Visibility::Visible) co_return;
        if(r->soft){pulse(icon,view);co_return;}
        auto prop=x::UIElement::VisibilityProperty();
        if(icon.GetBindingExpression(prop)) co_return;
        local=icon.ReadLocalValue(prop)!=x::DependencyProperty::UnsetValue();
        icon.Visibility(x::Visibility::Collapsed);
        hidden=true;
        co_await winrt::resume_after(std::chrono::milliseconds(65));
        co_await winrt::resume_foreground(dispatcher);
    } catch(...) { InterlockedIncrement(&r->errors); }
    if(hidden) try {
        if(local) icon.Visibility(x::Visibility::Visible);
        else icon.ClearValue(x::UIElement::VisibilityProperty());
        InterlockedIncrement(&r->restored);
    } catch(...) { InterlockedIncrement(&r->errors); }
}

#include "Recycling.h"
#include "Session.h"

struct Observer : winrt::implements<Observer,IVisualTreeServiceCallback2,winrt::non_agile> {
    winrt::com_ptr<IXamlDiagnostics> diagnostics;
    std::shared_ptr<View> view=std::make_shared<View>();
    std::shared_ptr<View> session=std::make_shared<View>(watchChannel);
    HWND bar=FindWindowW(L"Shell_TrayWnd",nullptr);
    DWORD thread=GetWindowThreadProcessId(bar,nullptr);
    bool used[maxIcons]{};
    explicit Observer(winrt::com_ptr<IXamlDiagnostics> d):diagnostics(std::move(d)){}
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle,VisualElementState,LPCWSTR) noexcept override {return S_OK;}
    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation,VisualElement e,VisualMutationType op) noexcept override {
        auto r=view->data;
        if(op!=Add || GetCurrentThreadId()!=thread || !e.Type) return S_OK;
        auto s=session->data;
        bool listening=s && s->pid==GetCurrentProcessId() && !s->state && wcsstr(e.Type,L"ItemsRepeater");
        if(!listening && (!r || !wcsstr(e.Type,L"Image") || r->pid!=GetCurrentProcessId())) return S_OK;
        try {
            winrt::Windows::Foundation::IInspectable obj{nullptr};
            winrt::check_hresult(diagnostics->GetIInspectableFromHandle(e.Handle,
                reinterpret_cast<::IInspectable**>(winrt::put_abi(obj))));
            if(listening){
                auto list=obj.try_as<x::FrameworkElement>();
                if(list && list.Name()==L"TaskbarFrameRepeater" && list.ActualHeight()>list.ActualWidth() &&
                   InterlockedCompareExchange(&s->state,1,0)==0)
                    listen(session,winrt::make_weak(list),list.Dispatcher());
                return S_OK;
            }
            auto img=obj.try_as<c::Image>();
            if(!img || img.Name()!=L"Icon" || !img.IsLoaded() || img.Visibility()!=x::Visibility::Visible ||
               img.Opacity()!=1 || img.ActualHeight()<8 || img.ActualWidth()<8) return S_OK;
            auto panel=Tree::GetParent(img).try_as<c::Grid>();
            if(!panel || panel.Name()!=L"IconPanel") return S_OK;
            auto btn=Tree::GetParent(panel);
            if(!btn || winrt::get_class_name(btn)!=L"Taskbar.TaskListButton") return S_OK;
            auto bmp=img.Source().try_as<x::Media::Imaging::BitmapSource>();
            if(!bmp || !bmp.PixelWidth() || !bmp.PixelHeight()) return S_OK;
            auto pt=img.TransformToVisual(nullptr).TransformPoint(
                {float(img.ActualWidth()/2),float(img.ActualHeight()/2)});
            auto scale=img.XamlRoot().RasterizationScale();
            RECT rect{};
            if(!GetWindowRect(bar,&rect)) return S_OK;
            for(int i=0;i<maxIcons && i<r->count;i++){
                auto p=r->centers[i];
                if(used[i] || !PtInRect(&rect,p) || std::abs(rect.left+pt.X*scale-p.x)>3 ||
                   std::abs(rect.top+pt.Y*scale-p.y)>3 || GetAncestor(WindowFromPoint(p),GA_ROOT)!=bar) continue;
                used[i]=true;
                InterlockedIncrement(&r->matched);
                redraw(img,view);
                break;
            }
        } catch(...) { InterlockedIncrement(listening?&s->errors:&r->errors); }
        return S_OK;
    }
};

// One inventory per request. No permanent Explorer callbacks.
struct Site : winrt::implements<Site,IObjectWithSite> {
    winrt::com_ptr<IUnknown> site;
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* value) noexcept override {
        try {
            site.copy_from(value);
            if(!value) return S_OK;
            auto service=site.as<IVisualTreeService3>();
            auto observer=winrt::make_self<Observer>(site.as<IXamlDiagnostics>());
            winrt::Windows::System::Threading::ThreadPool::RunAsync([service,observer](auto&&) noexcept {
                if(SUCCEEDED(service->AdviseVisualTreeChange(observer.get())))
                    service->UnadviseVisualTreeChange(observer.get());
            });
            return S_OK;
        } catch(...) {return winrt::to_hresult();}
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID id,void** result) noexcept override {
        return site?site->QueryInterface(id,result):E_FAIL;
    }
};
struct Factory : winrt::implements<Factory,IClassFactory> {
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer,REFIID id,void** result) noexcept override {
        if(outer) return CLASS_E_NOAGGREGATION;
        try{return winrt::make_self<Site>()->QueryInterface(id,result);}
        catch(...){return winrt::to_hresult();}
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override {return S_OK;}
};
#pragma comment(linker,"/EXPORT:DllGetClassObject=IconFactory,PRIVATE")
extern "C" HRESULT WINAPI IconFactory(REFCLSID cls,REFIID id,void** result) noexcept {
    if(cls!=siteId) return CLASS_E_CLASSNOTAVAILABLE;
    try{return winrt::make_self<Factory>()->QueryInterface(id,result);}
    catch(...){return winrt::to_hresult();}
}
