// Minimal application-owned TSF text store for isolated integration tests.
#pragma once
#include <windows.h>
#include <msctf.h>
#include <textstor.h>
#include <initguid.h>
#include <inputscope.h>
#include <algorithm>
#include <string>
class TestStore final : public ITextStoreACP, public ITfContextOwnerCompositionSink, public ITfInputScope {
    ULONG refs_=1; ITextStoreACPSink* sink_=nullptr; DWORD lock_=0,pending_=0;
public:
    std::wstring text; TS_SELECTION_ACP selection{0,0,{TS_AE_END,FALSE}};
    HWND window=nullptr; bool composing=false,wantScope=false;InputScope scope=IS_DEFAULT;int scopeReads=0;
    ~TestStore(){if(sink_)sink_->Release();}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
        *out=nullptr;
        if(id==IID_IUnknown||id==IID_ITextStoreACP)*out=static_cast<ITextStoreACP*>(this);
        else if(id==IID_ITfContextOwnerCompositionSink)*out=static_cast<ITfContextOwnerCompositionSink*>(this);
        else if(id==IID_ITfInputScope)*out=static_cast<ITfInputScope*>(this);
        if(!*out)return E_NOINTERFACE;AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs_;}
    ULONG STDMETHODCALLTYPE Release() override{auto n=--refs_;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE AdviseSink(REFIID id,IUnknown* obj,DWORD) override {
        if(id!=IID_ITextStoreACPSink)return E_INVALIDARG;
        if(sink_)sink_->Release();sink_=nullptr;return obj->QueryInterface(IID_PPV_ARGS(&sink_));
    }
    HRESULT STDMETHODCALLTYPE UnadviseSink(IUnknown*) override {if(sink_)sink_->Release();sink_=nullptr;return S_OK;}
    HRESULT STDMETHODCALLTYPE RequestLock(DWORD flags,HRESULT* session) override {
        if(!sink_)return E_UNEXPECTED;
        if(lock_){if(flags&TS_LF_SYNC){*session=TS_E_SYNCHRONOUS;return S_OK;}pending_|=flags;*session=TS_S_ASYNC;return S_OK;}
        lock_=flags;*session=sink_->OnLockGranted(flags);lock_=0;
        while(pending_){auto next=pending_;pending_=0;lock_=next;sink_->OnLockGranted(next);lock_=0;}return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStatus(TS_STATUS* s) override{*s={0,TS_SS_NOHIDDENTEXT};return S_OK;}
    HRESULT STDMETHODCALLTYPE QueryInsert(LONG a,LONG b,ULONG,LONG* x,LONG* y) override {if(a<0||b<a||b>(LONG)text.size())return TS_E_INVALIDPOS;*x=a;*y=b;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetSelection(ULONG,ULONG n,TS_SELECTION_ACP* s,ULONG* fetched) override{*fetched=n?1:0;if(n)*s=selection;return S_OK;}
    HRESULT STDMETHODCALLTYPE SetSelection(ULONG n,const TS_SELECTION_ACP* s) override {if(n)selection=*s;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetText(LONG a,LONG b,WCHAR* out,ULONG capacity,ULONG* copied,TS_RUNINFO* runs,ULONG runCapacity,ULONG* runCount,LONG* next) override {
        if(b==-1)b=(LONG)text.size();if(a<0||b<a||b>(LONG)text.size())return TS_E_INVALIDPOS;
        *copied=std::min<ULONG>(capacity,b-a);if(*copied)memcpy(out,text.data()+a,*copied*sizeof(WCHAR));
        *runCount=runCapacity?1:0;if(runCapacity)*runs={*copied,TS_RT_PLAIN};*next=a+*copied;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetText(DWORD,LONG a,LONG b,const WCHAR* value,ULONG n,TS_TEXTCHANGE* change) override {
        if(a<0||b<a||b>(LONG)text.size())return TS_E_INVALIDPOS;
        text.replace(a,b-a,value,n);*change={a,b,a+(LONG)n};selection.acpStart=selection.acpEnd=a+n;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFormattedText(LONG,LONG,IDataObject**) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetEmbedded(LONG,REFGUID,REFIID,IUnknown**) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE QueryInsertEmbedded(const GUID*,const FORMATETC*,BOOL* ok) override{*ok=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE InsertEmbedded(DWORD,LONG,LONG,IDataObject*,TS_TEXTCHANGE*) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE InsertTextAtSelection(DWORD flags,const WCHAR* value,ULONG n,LONG* a,LONG* b,TS_TEXTCHANGE* change) override {
        LONG begin=selection.acpStart,end=selection.acpEnd;if(a)*a=begin;if(b)*b=end;
        if(flags&TS_IAS_QUERYONLY)return S_OK;
        TS_TEXTCHANGE local{};auto hr=SetText(0,begin,end,value,n,change?change:&local);if(b)*b=begin+n;return hr;
    }
    HRESULT STDMETHODCALLTYPE InsertEmbeddedAtSelection(DWORD,IDataObject*,LONG*,LONG*,TS_TEXTCHANGE*) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE RequestSupportedAttrs(DWORD,ULONG count,const TS_ATTRID* attrs) override{for(ULONG i=0;i<count;++i)if(attrs[i]==GUID_PROP_INPUTSCOPE)wantScope=true;return S_OK;}
    HRESULT STDMETHODCALLTYPE RequestAttrsAtPosition(LONG,ULONG count,const TS_ATTRID* attrs,DWORD flags) override{return RequestSupportedAttrs(flags,count,attrs);}
    HRESULT STDMETHODCALLTYPE RequestAttrsTransitioningAtPosition(LONG,ULONG,const TS_ATTRID*,DWORD) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE FindNextAttrTransition(LONG,LONG end,ULONG,const TS_ATTRID*,DWORD,LONG* next,BOOL* found,LONG* offset) override{*next=end;*found=FALSE;*offset=0;return S_OK;}
    HRESULT STDMETHODCALLTYPE RetrieveRequestedAttrs(ULONG count,TS_ATTRVAL* attrs,ULONG* fetched) override{*fetched=0;if(count&&wantScope){attrs->idAttr=GUID_PROP_INPUTSCOPE;attrs->dwOverlapId=0;VariantInit(&attrs->varValue);attrs->varValue.vt=VT_UNKNOWN;attrs->varValue.punkVal=static_cast<ITfInputScope*>(this);AddRef();*fetched=1;wantScope=false;}return S_OK;}
    HRESULT STDMETHODCALLTYPE GetEndACP(LONG* end) override{*end=(LONG)text.size();return S_OK;}
    HRESULT STDMETHODCALLTYPE GetActiveView(TsViewCookie* view) override{*view=1;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetACPFromPoint(TsViewCookie,const POINT*,DWORD,LONG* pos) override{*pos=0;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetTextExt(TsViewCookie,LONG,LONG,RECT* rect,BOOL* clipped) override{*rect={20,20,40,45};*clipped=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetScreenExt(TsViewCookie,RECT* rect) override{*rect={0,0,800,600};return S_OK;}
    HRESULT STDMETHODCALLTYPE GetWnd(TsViewCookie,HWND* hwnd) override{*hwnd=window;return S_OK;}
    HRESULT STDMETHODCALLTYPE OnStartComposition(ITfCompositionView*,BOOL* ok) override{composing=true;*ok=TRUE;return S_OK;}
    HRESULT STDMETHODCALLTYPE OnUpdateComposition(ITfCompositionView*,ITfRange*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE OnEndComposition(ITfCompositionView*) override{composing=false;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetInputScopes(InputScope** values,UINT* count) override{++scopeReads;*count=1;*values=static_cast<InputScope*>(CoTaskMemAlloc(sizeof(InputScope)));if(!*values)return E_OUTOFMEMORY;**values=scope;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetPhrase(BSTR** phrases,UINT* count) override{*phrases=nullptr;*count=0;return S_FALSE;}
    HRESULT STDMETHODCALLTYPE GetRegularExpression(BSTR* text) override{*text=nullptr;return S_FALSE;}
    HRESULT STDMETHODCALLTYPE GetSRGS(BSTR* text) override{*text=nullptr;return S_FALSE;}
    HRESULT STDMETHODCALLTYPE GetXML(BSTR* text) override{*text=nullptr;return S_FALSE;}
    void SetScope(InputScope value){scope=value;const TS_ATTRID attr=GUID_PROP_INPUTSCOPE;if(sink_)sink_->OnAttrsChange(0,(LONG)text.size(),1,&attr);}
    void AppEdit(LONG start,LONG end,const std::wstring& replacement){
        TS_TEXTCHANGE change{};SetText(0,start,end,replacement.data(),static_cast<ULONG>(replacement.size()),&change);
        if(sink_){sink_->OnTextChange(0,&change);sink_->OnSelectionChange();}
    }
    void AppSelect(LONG start,LONG end){selection.acpStart=start;selection.acpEnd=end;if(sink_)sink_->OnSelectionChange();}
};

class HiddenCandidateUI final : public ITfUIElementSink {
    ULONG refs_=1;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override{*out=nullptr;if(id!=IID_IUnknown&&id!=IID_ITfUIElementSink)return E_NOINTERFACE;*out=static_cast<ITfUIElementSink*>(this);AddRef();return S_OK;}
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs_;}
    ULONG STDMETHODCALLTYPE Release() override{auto n=--refs_;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE BeginUIElement(DWORD,BOOL* show) override{*show=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE UpdateUIElement(DWORD) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE EndUIElement(DWORD) override{return S_OK;}
};
