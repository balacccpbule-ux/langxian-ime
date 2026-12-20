#include "stdafx.h"
#include "WeaselTSF.h"
#include "CandidateList.h"
#include "EditSession.h"
#include <EnhancementProtocol.h>
#include <StringAlgorithm.hpp>
#include <initguid.h>
#include <inputscope.h>
#include <boost/archive/text_wiarchive.hpp>
#include <sstream>
#include <vector>

namespace {
class ScopeReader:public ITfEditSession {
 public:
  explicit ScopeReader(ITfContext* value):context(value){}
  ULONG refs=1;
  DWORD flags=weasel::ENHANCEMENT_CONTEXT_UNKNOWN;
  com_ptr<ITfContext> context;
  STDMETHODIMP QueryInterface(REFIID iid,void** out)override{
    if(!out)return E_POINTER;*out=nullptr;
    if(iid==IID_IUnknown||iid==IID_ITfEditSession){*out=this;AddRef();return S_OK;}return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef()override{return ++refs;}
  STDMETHODIMP_(ULONG) Release()override{auto n=--refs;if(!n)delete this;return n;}
  STDMETHODIMP DoEditSession(TfEditCookie cookie)override{
    TF_SELECTION selection{};ULONG fetched=0;
    if(FAILED(context->GetSelection(cookie,TF_DEFAULT_SELECTION,1,&selection,&fetched))||!fetched||!selection.range)return S_OK;
    com_ptr<ITfRange> range;range.Attach(selection.range);
    com_ptr<ITfReadOnlyProperty> property;
    if(FAILED(context->GetAppProperty(GUID_PROP_INPUTSCOPE,&property))||!property)return S_OK;
    CComVariant value;
    if(FAILED(property->GetValue(cookie,range,&value))||value.vt!=VT_UNKNOWN||!value.punkVal)return S_OK;
    com_ptr<ITfInputScope> scope;
    if(FAILED(value.punkVal->QueryInterface(&scope))||!scope)return S_OK;
    InputScope* scopes=nullptr;UINT count=0;
    if(SUCCEEDED(scope->GetInputScopes(&scopes,&count))&&scopes&&count){
      flags=weasel::ENHANCEMENT_CONTEXT_ALLOWED;
      for(UINT i=0;i<count;++i)if(scopes[i]==IS_PASSWORD||scopes[i]==IS_PRIVATE||scopes[i]==IS_NUMERIC_PASSWORD)
        flags=weasel::ENHANCEMENT_CONTEXT_BLOCKED;
    }
    CoTaskMemFree(scopes);return S_OK;
  }
};
}

LRESULT CALLBACK WeaselTSF::_EnhancementWindowProc(HWND window,UINT message,WPARAM wp,LPARAM lp){
  auto self=reinterpret_cast<WeaselTSF*>(GetWindowLongPtrW(window,GWLP_USERDATA));
  if(message==WM_NCCREATE){self=static_cast<WeaselTSF*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}
  if(message==WM_TIMER&&self){self->_PollEnhancements();return 0;}
  return DefWindowProcW(window,message,wp,lp);
}
void WeaselTSF::_InitEnhancements(){
  WNDCLASSW wc{};wc.hInstance=g_hInst;wc.lpfnWndProc=_EnhancementWindowProc;wc.lpszClassName=L"Weasel.Flash.Timer.0.7";
  RegisterClassW(&wc);
  _enhancementWindow=CreateWindowExW(0,wc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,g_hInst,this);
  if(_enhancementWindow)SetTimer(_enhancementWindow,1,100,nullptr);
  _enhancementFocused=true;
}
void WeaselTSF::_InvalidateEnhancements(){
  _ClearOwnedLearning();
  ++_enhancementEpoch;_enhancementFlags=weasel::ENHANCEMENT_CONTEXT_UNKNOWN;
  _enhancementContext=nullptr;_enhancementView.clear();_capsPending=false;_capsStatus.Hide();
  m_client.SetEnhancementContext(_enhancementFlags,_enhancementEpoch);
}
void WeaselTSF::_StopEnhancements(){
  _InvalidateEnhancements();_enhancementFocused=false;
  if(_enhancementWindow){KillTimer(_enhancementWindow,1);DestroyWindow(_enhancementWindow);_enhancementWindow=nullptr;}
  _capsStatus.Reset();
}
void WeaselTSF::_RefreshEnhancementContext(ITfContext* context){
  DWORD flags=weasel::ENHANCEMENT_CONTEXT_UNKNOWN;
  if(_enhancementContext!=context){_ClearOwnedLearning();++_enhancementEpoch;_enhancementContext=context;}
  com_ptr<ITfDocumentMgr> doc;com_ptr<ITfContext> current;
  bool same=_pThreadMgr&&SUCCEEDED(_pThreadMgr->GetFocus(&doc))&&doc&&SUCCEEDED(doc->GetTop(&current))&&current==context;
  HWND focus=GetFocus();wchar_t name[64]{};GetClassNameW(focus,name,64);
  bool password=(wcsstr(name,L"Edit")||wcsstr(name,L"EDIT"))&&(GetWindowLongPtrW(focus,GWL_STYLE)&ES_PASSWORD);
  if(!_enhancementFocused||!same||(_activateFlags&TF_TMAE_SECUREMODE)||_IsKeyboardDisabled()||password)
    flags=weasel::ENHANCEMENT_CONTEXT_BLOCKED;
  else if(context){
    com_ptr<ScopeReader> reader;reader.Attach(new ScopeReader(context));HRESULT result=E_FAIL;
    if(SUCCEEDED(context->RequestEditSession(_tfClientId,reader,TF_ES_SYNC|TF_ES_READ,&result))&&SUCCEEDED(result))flags=reader->flags;
  }
  _enhancementFlags=flags;m_client.SetEnhancementContext(flags,_enhancementEpoch);
  if(flags!=weasel::ENHANCEMENT_CONTEXT_ALLOWED)_ClearOwnedLearning();
}
void WeaselTSF::_PollEnhancements(){
  if(_enhancementBusy||!_pThreadMgr||!_enhancementFocused)return;
  if(_capsPending){_capsPending=false;_capsStatus.Show(g_hInst,GetFocus(),!!(GetKeyState(VK_CAPITAL)&1));}
  _PollOwnedLearning();
  if(!_enhancementContext||!_status.composing||!_IsComposing()||_async_edit)return;
  _enhancementBusy=true;
  try{
    _RefreshEnhancementContext(_enhancementContext);
    if(_enhancementFlags==weasel::ENHANCEMENT_CONTEXT_ALLOWED){
      const DWORD epoch=_enhancementEpoch;
      m_client.PollEnhancements(epoch,[&](LPWSTR buffer,DWORD length){
        std::wstring archive;
        if(!weasel::ParseEnhancementCandidates(buffer,length,epoch,archive))return false;
        weasel::CandidateInfo next;std::wistringstream input(archive);boost::archive::text_wiarchive in(input);in>>next;
        if(next.candies.size()>6||next.labels.size()!=next.candies.size()||next.comments.size()!=next.candies.size())return false;
        for(auto& text:next.candies)text.str=unescape_string(text.str);
        for(auto& text:next.labels)text.str=unescape_string(text.str);
        for(auto& text:next.comments)text.str=unescape_string(text.str);
        const auto& previous=_enhancementView.cinfo.candies;
        if(next.candies.size()<previous.size())return false;
        for(size_t i=0;i<previous.size();++i)if(previous[i].str!=next.candies[i].str)return false;
        if(epoch!=_enhancementEpoch||!_enhancementFocused)return false;
        next.highlighted=_enhancementView.cinfo.highlighted;
        _enhancementView.cinfo=std::move(next);_cand->UpdateUI(_enhancementView,_status);
        return true;
      });
    }
  }catch(...){/* Optional cloud candidates must never interrupt typing. */}
  _enhancementBusy=false;
}

namespace {
class OwnedLearningReader:public CEditSession {
public:
  OwnedLearningReader(WeaselTSF* service,ITfContext* context):CEditSession(service,context){}
  STDMETHODIMP DoEditSession(TfEditCookie cookie)override{_pTextService->_ReadOwnedLearning(cookie);return S_OK;}
};
bool ReadOwned(TfEditCookie cookie,ITfRange* range,std::wstring& text){
  wchar_t value[65]{};ULONG size=0;
  if(!range||FAILED(range->GetText(cookie,0,value,65,&size))||size>64)return false;
  text.assign(value,size);return true;
}
}
void WeaselTSF::_ClearOwnedLearning(){_ownedRange=nullptr;_ownedContext=nullptr;_ownedLearning.Clear();}
void WeaselTSF::_TrackOwnedCommit(TfEditCookie cookie,ITfContext* context,ITfRange* range,const std::wstring& text,const std::wstring& raw){
  try{
    if(!_enhancementFocused||_enhancementFlags!=weasel::ENHANCEMENT_CONTEXT_ALLOWED||context!=_enhancementContext||!langxian::RecompositionLearning::Enabled()||!langxian::RecompositionLearning::Chinese(text)){_ClearOwnedLearning();return;}
    const auto now=GetTickCount64();bool appended=false;
    if(_ownedRange&&_ownedContext==context&&now<_ownedLearning.started+30000){
      LONG start=0,end=0;
      if(SUCCEEDED(_ownedRange->CompareEnd(cookie,range,TF_ANCHOR_START,&start))&&start>=0&&
         SUCCEEDED(_ownedRange->CompareEnd(cookie,range,TF_ANCHOR_END,&end))&&end<=0){
        com_ptr<ITfRange> combined;_ownedRange->Clone(&combined);
        if(combined&&SUCCEEDED(combined->ShiftEndToRange(cookie,range,TF_ANCHOR_END))){
          std::wstring actual;
          if(ReadOwned(cookie,combined,actual)&&actual.size()>=text.size()&&actual.compare(actual.size()-text.size(),text.size(),text)==0&&
             _ownedLearning.Observe(actual.substr(0,actual.size()-text.size()),now)&&_ownedLearning.Append(text,raw,now)){
            _ownedRange=combined;appended=true;
          }
        }
      }
    }
    if(!appended){
      _ClearOwnedLearning();if(!_ownedLearning.Append(text,raw,now))return;
      range->Clone(&_ownedRange);_ownedContext=context;
    }
    if(_ownedRange)_ownedRange->SetGravity(cookie,TF_GRAVITY_BACKWARD,TF_GRAVITY_FORWARD);
  }catch(...){_ClearOwnedLearning();}
}
void WeaselTSF::_ReadOwnedLearning(TfEditCookie cookie){
  try{
    if(!_ownedRange||!_ownedContext||_enhancementFlags!=weasel::ENHANCEMENT_CONTEXT_ALLOWED)return;
    TF_SELECTION selected{};ULONG fetched=0;LONG a=0,b=0;
    if(FAILED(_ownedContext->GetSelection(cookie,TF_DEFAULT_SELECTION,1,&selected,&fetched))||!fetched||!selected.range){_ClearOwnedLearning();return;}
    com_ptr<ITfRange> selection;selection.Attach(selected.range);
    if(FAILED(_ownedRange->CompareStart(cookie,selection,TF_ANCHOR_START,&a))||a>0||
       FAILED(_ownedRange->CompareEnd(cookie,selection,TF_ANCHOR_END,&b))||b<0){_ClearOwnedLearning();return;}
    std::wstring text;auto now=GetTickCount64();
    if(!ReadOwned(cookie,_ownedRange,text)||!_ownedLearning.Observe(text,now)){_ClearOwnedLearning();return;}
    if(_ownedLearning.Due(now))_ownedLearning.Publish();
  }catch(...){_ClearOwnedLearning();}
}
void WeaselTSF::_PollOwnedLearning(){
  if(!_ownedRange||!_ownedContext||_IsComposing()||_status.composing||_async_edit)return;
  if(!langxian::RecompositionLearning::Enabled()||GetTickCount64()>_ownedLearning.started+30000){_ClearOwnedLearning();return;}
  auto context=_ownedContext;_RefreshEnhancementContext(context);
  if(!_ownedRange||_enhancementFlags!=weasel::ENHANCEMENT_CONTEXT_ALLOWED)return;
  com_ptr<OwnedLearningReader> reader;reader.Attach(new OwnedLearningReader(this,context));HRESULT result=E_FAIL;
  if(FAILED(context->RequestEditSession(_tfClientId,reader,TF_ES_SYNC|TF_ES_READ,&result))||FAILED(result))return;
}
