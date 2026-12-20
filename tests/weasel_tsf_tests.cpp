// Test actual source-built TSF and IPC in a hidden application-owned text store.
#define NOMINMAX
#include "tsf_store.h"
#include <ctffunc.h>
#include <WeaselIPC.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
#include <thread>
#include <atomic>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"oleaut32.lib")
#pragma comment(lib,"uuid.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
namespace fs=std::filesystem;
static const CLSID clsid={0xa3f4cded,0xb1e9,0x41ee,{0x9c,0xa6,0x7b,0x4d,0x0d,0xe6,0xcb,0x0a}};
static int failures=0;
static void check(bool ok,const char* name){std::cout<<name<<'='<<ok<<'\n';if(!ok)++failures;}
static void require(HRESULT hr,const char* name){if(FAILED(hr)){std::cerr<<name<<"=0x"<<std::hex<<hr<<'\n';throw std::runtime_error(name);}}
static void pump(unsigned ms){auto end=GetTickCount64()+ms;do{MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(2);}while(GetTickCount64()<end);}
static HWND capsWindow(){HWND found=nullptr;EnumThreadWindows(GetCurrentThreadId(),[](HWND w,LPARAM p)->BOOL{wchar_t name[128]{};GetClassNameW(w,name,128);if(wcscmp(name,L"LangXian.CapsLockStatus")==0){*reinterpret_cast<HWND*>(p)=w;return FALSE;}return TRUE;},reinterpret_cast<LPARAM>(&found));return found;}
int run(const fs::path& root){
  auto local=root/(L"local-"+std::to_wstring(GetCurrentProcessId()));
  fs::create_directories(local/L"LangXianIME"/L"ipc");fs::create_directories(local/L"user");
  SetEnvironmentVariableW(L"LOCALAPPDATA",local.c_str());SetEnvironmentVariableW(L"LANGXIAN_DATA_DIR",(local/L"LangXianIME").c_str());
  SetEnvironmentVariableW(L"WEASEL_USER_DATA_DIR",(local/L"user").c_str());
  SetEnvironmentVariableW(L"WEASEL_INSTANCE_SUFFIX",(L"tsf-test-"+std::to_wstring(GetCurrentProcessId())).c_str());
  {std::ofstream f(local/L"LangXianIME"/L"settings.ini");f<<"[ai]\nenabled=0\n[logging]\nenabled=1\n";}
  STARTUPINFOW startup{sizeof startup};startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
  PROCESS_INFORMATION process{};auto serverPath=root/L"server.exe";
  if(!CreateProcessW(serverPath.c_str(),nullptr,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,root.c_str(),&startup,&process))throw std::runtime_error("test server launch");
  CloseHandle(process.hThread);
  struct Cleanup{HANDLE process;~Cleanup(){weasel::Client c;if(c.Connect())c.ShutdownServer();if(WaitForSingleObject(process,3000)!=WAIT_OBJECT_0)TerminateProcess(process,4);CloseHandle(process);}} cleanup{process.hProcess};
  weasel::Client control;bool ready=false;
  for(int n=0;n<100&&!ready;++n){ready=control.Connect();if(!ready)Sleep(100);}
  if(!ready)throw std::runtime_error("isolated server not ready");
  check(weasel::GetPipeName().find(L"tsf-test-")!=std::wstring::npos,"isolated_pipe");
  require(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
  HMODULE dll=LoadLibraryW((root/L"weaselx64.dll").c_str());if(!dll)throw std::runtime_error("load TSF");
  auto getClass=reinterpret_cast<HRESULT(WINAPI*)(REFCLSID,REFIID,void**)>(GetProcAddress(dll,"DllGetClassObject"));
  IClassFactory* factory=nullptr;require(getClass(clsid,IID_PPV_ARGS(&factory)),"factory");
  ITfTextInputProcessorEx* service=nullptr;require(factory->CreateInstance(nullptr,IID_PPV_ARGS(&service)),"service");factory->Release();
  ITfThreadMgr* manager=nullptr;require(CoCreateInstance(CLSID_TF_ThreadMgr,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&manager)),"manager");
  TfClientId app=0;require(manager->Activate(&app),"activate thread");
  ITfInputProcessorProfileMgr* profiles=nullptr;
  require(CoCreateInstance(CLSID_TF_InputProcessorProfiles,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&profiles)),"profiles");
  const GUID profile={0x3d02cab6,0x2b8e,0x4781,{0xba,0x20,0x1c,0x92,0x67,0x52,0x94,0x67}};
  require(profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x0804,clsid,profile,nullptr,TF_IPPMF_FORPROCESS),"activate process-local Weasel profile");profiles->Release();
  ITfClientId* ids=nullptr;require(manager->QueryInterface(IID_PPV_ARGS(&ids)),"client IDs");TfClientId client=0;require(ids->GetClientId(clsid,&client),"service client");ids->Release();
  ITfKeystrokeMgr* route=nullptr;require(manager->QueryInterface(IID_PPV_ARGS(&route)),"route");route->UnadviseKeyEventSink(client);route->Release();
  ITfLangBarItemMgr* languageBar=nullptr;require(manager->QueryInterface(IID_PPV_ARGS(&languageBar)),"language bar");
  const GUID inputButton={0x2c77a81e,0x41cc,0x4178,{0xa3,0xa7,0x5f,0x8a,0x98,0x75,0x68,0xe6}};
  ITfLangBarItem* automaticButton=nullptr;
  if(SUCCEEDED(languageBar->GetItem(inputButton,&automaticButton))&&automaticButton){languageBar->RemoveItem(automaticButton);automaticButton->Release();}
  languageBar->Release();
  auto begin=GetTickCount64();require(service->ActivateEx(manager,client,0),"activate source-built DLL");
  std::cout<<"activate_ms="<<GetTickCount64()-begin<<'\n';
  HWND foreground=GetForegroundWindow();
  auto store=new TestStore;store->window=CreateWindowExW(WS_EX_NOACTIVATE,L"EDIT",L"Synthetic TSF host",WS_POPUP,20,20,800,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
  SetFocus(store->window);
  ITfDocumentMgr* doc=nullptr;ITfContext* context=nullptr;TfEditCookie cookie=0;
  require(manager->CreateDocumentMgr(&doc),"document");require(doc->CreateContext(app,0,static_cast<ITextStoreACP*>(store),&context,&cookie),"context");require(doc->Push(context),"push");
  ITfSource* source=nullptr;require(manager->QueryInterface(IID_PPV_ARGS(&source)),"source");auto hidden=new HiddenCandidateUI;DWORD uiCookie=0;require(source->AdviseSink(IID_ITfUIElementSink,hidden,&uiCookie),"hide UI");
  require(manager->SetFocus(doc),"focus");ITfKeyEventSink* keys=nullptr;require(service->QueryInterface(IID_PPV_ARGS(&keys)),"keys");keys->OnSetFocus(TRUE);
  ITfUIElementMgr* ui=nullptr;require(manager->QueryInterface(IID_PPV_ARGS(&ui)),"UI manager");
  BYTE initial[256]{};GetKeyboardState(initial);BYTE state[256]{};
  auto press=[&](UINT key,int mode=0){SetKeyboardState(state);BOOL query=FALSE,eaten=FALSE;
    if(mode!=1){require(keys->OnTestKeyDown(context,key,1,&query),"query key");if(mode==2){SetKeyboardState(state);require(keys->OnTestKeyDown(context,key,1,&query),"repeat query");}}
    SetKeyboardState(state);require(keys->OnKeyDown(context,key,1,&eaten),"key down");SetKeyboardState(state);BOOL up=FALSE;require(keys->OnKeyUp(context,key,0xC0000001,&up),"key up");pump(5);return eaten!=FALSE;};
  auto type=[&](const char* raw,int mode=0){for(auto c:std::string(raw))press(c-32,mode);};
  auto candidates=[&](){std::vector<std::wstring> result;IEnumTfUIElements* e=nullptr;ui->EnumUIElements(&e);if(!e)return result;ITfUIElement* item=nullptr;ULONG got=0;
    while(e->Next(1,&item,&got)==S_OK){ITfCandidateListUIElement* list=nullptr;if(SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&list)))){UINT count=0;list->GetCount(&count);for(UINT i=0;i<count;++i){BSTR s=nullptr;list->GetString(i,&s);result.emplace_back(s?s:L"");SysFreeString(s);}list->Release();}item->Release();}e->Release();return result;};
  auto integrated=[&](){ITfIntegratableCandidateListUIElement* result=nullptr;IEnumTfUIElements* e=nullptr;ui->EnumUIElements(&e);if(!e)return result;ITfUIElement* item=nullptr;ULONG got=0;while(e->Next(1,&item,&got)==S_OK){if(!result)item->QueryInterface(IID_PPV_ARGS(&result));item->Release();}e->Release();return result;};
  type("zhuhuihua");auto menu=candidates();check(store->composing&&!menu.empty()&&menu[0]==L"主会话","actual_TSF_candidates");
  press('1');check(!store->composing&&store->text==L"主会话","actual_TSF_commit_once");
  {
    keys->OnSetFocus(FALSE);keys->OnSetFocus(TRUE);
    auto personal=local/L"LangXianIME"/L"user.tsv";
    {std::ofstream f(personal);f<<u8"yu\t雨\t1000000\nyufa\t愈发\t1000000\nda\t大\t1000000\n";}
    type("yu");press('1');type("yufa");press('1');type("da");press('1');
    bool assembled=store->text.size()>=4&&store->text.substr(store->text.size()-4)==L"雨愈发大";
    check(assembled,"owned_fragments_are_committed_by_actual_TSF");
    if(assembled)store->AppEdit(static_cast<LONG>(store->text.size()-2),static_cast<LONG>(store->text.size()-1),L"");
    store->AppSelect(static_cast<LONG>(store->text.size()),static_cast<LONG>(store->text.size()));
    pump(1300);
    size_t edited=0;for(const auto& f:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(f.path().extension()==L".event"){
      std::ifstream in(f.path());std::string body((std::istreambuf_iterator<char>(in)),{});
      if(body.find("\"action\":\"recompose\"")!=std::string::npos&&body.find(u8"\"selected\":\"雨愈大\"")!=std::string::npos)++edited;
    }
    check(edited==1,"edited_owned_range_emits_exactly_one_learning_event");
    wchar_t python[32768]{};GetEnvironmentVariableW(L"LANGXIAN_TEST_PYTHON",python,32768);
    std::wstring command=L"\""+std::wstring(*python?python:L"python.exe")+L"\" -X utf8 tests/consume_recomposition.py";
    STARTUPINFOW s{sizeof s};s.dwFlags=STARTF_USESHOWWINDOW;s.wShowWindow=SW_HIDE;PROCESS_INFORMATION p{};DWORD exitCode=1;
    if(CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&s,&p)){
      CloseHandle(p.hThread);auto until=GetTickCount64()+45000;
      while(WaitForSingleObject(p.hProcess,0)==WAIT_TIMEOUT&&GetTickCount64()<until)pump(50);
      GetExitCodeProcess(p.hProcess,&exitCode);CloseHandle(p.hProcess);
    }
    check(exitCode==0,"actual_broker_learning_consumes_native_recomposition_event");
    fs::remove(personal);keys->OnSetFocus(FALSE);keys->OnSetFocus(TRUE);
    type("yuyuda");auto learned=candidates();check(!learned.empty()&&learned[0]==L"雨愈大","corrected_phrase_is_first_on_next_full_input");press(VK_ESCAPE);
    type("yyd");learned=candidates();check(!learned.empty()&&learned[0]==L"雨愈大","corrected_phrase_transfers_to_initials");press(VK_ESCAPE);
    keys->OnSetFocus(FALSE);keys->OnSetFocus(TRUE);
    auto recomposedCount=[&](){size_t count=0;for(const auto& f:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(f.path().extension()==L".event"){
      std::ifstream in(f.path());std::string body((std::istreambuf_iterator<char>(in)),{});if(body.find("\"action\":\"recompose\"")!=std::string::npos)++count;}return count;};
    {std::ofstream f(personal);f<<u8"yu\t雨\t1000000\nyufa\t愈发\t1000000\n";}
    auto before=recomposedCount();type("yu");press('1');type("yufa");press('1');
    store->AppEdit(static_cast<LONG>(store->text.size()),static_cast<LONG>(store->text.size()),L"外部内容");pump(1100);
    check(recomposedCount()==before,"foreign_application_insertion_is_not_learned");
    keys->OnSetFocus(FALSE);keys->OnSetFocus(TRUE);type("yu");press('1');type("yufa");press('1');
    store->SetScope(IS_PASSWORD);pump(1100);
    check(recomposedCount()==before,"recomposition_stops_when_scope_becomes_private");
    store->SetScope(IS_DEFAULT);keys->OnSetFocus(FALSE);keys->OnSetFocus(TRUE);
    type("yu");press('1');type("yufa");press('1');keys->OnSetFocus(FALSE);pump(1100);
    check(recomposedCount()==before,"recomposition_does_not_learn_after_focus_loss");
    keys->OnSetFocus(TRUE);
    type("yu");press('1');type("yufa");press('1');
    store->AppEdit(static_cast<LONG>(store->text.size()-1),static_cast<LONG>(store->text.size()),L"");
    type("da");press('1');pump(1100);
    check(recomposedCount()==before+1,"delete_before_next_fragment_keeps_learning_chain");
    keys->OnSetFocus(FALSE);keys->OnSetFocus(TRUE);fs::remove(personal);
  }
  {
    bool valid=true;
    for(int repeat=0;repeat<8;++repeat){
      auto prefix=store->text;
      type("jintianxiawuwoxiangqubowuguankanmingdaishiyongdelangxianranhouhuijiazhengliziliaoxieyipianxiangxidecanguanbiji");
      auto choices=candidates();valid=valid&&store->composing&&!choices.empty();
      if(!choices.empty()){press('1');valid=valid&&!store->composing&&store->text==prefix+choices[0];}else press(VK_ESCAPE);
    }
    check(valid,"long_sentences_render_and_commit_exactly_repeatedly");
  }
  auto prefix=store->text;type("langxian",1);press(VK_RETURN,1);check(store->text==prefix+L"langxian"&&!store->composing,"QQ_down_only_route");
  prefix=store->text;type("yin",2);press(VK_RETURN,2);check(store->text==prefix+L"yin"&&!store->composing,"repeated_test_callback_deduplicated");
  type("nihao");menu=candidates();auto text=store->text;state[VK_CONTROL]=0x80;
  check(!press('C')&&!press('V')&&store->text==text&&store->composing&&candidates()==menu,"copy_paste_pass_through_in_composition");
  auto integratedUI=integrated();BOOL uiEaten=TRUE;
  if(integratedUI){SetKeyboardState(state);integratedUI->OnKeyDown('V',1,&uiEaten);integratedUI->Release();}
  check(integratedUI&&!uiEaten&&store->text==text&&store->composing,"integrated_host_does_not_swallow_paste");
  state[VK_CONTROL]=0;press(VK_ESCAPE);
  prefix=store->text;type("yin");menu=candidates();integratedUI=integrated();
  ITfCandidateListUIElementBehavior* behavior=nullptr;
  if(integratedUI){integratedUI->QueryInterface(IID_PPV_ARGS(&behavior));integratedUI->Release();}
  if(behavior&&menu.size()>1){behavior->SetSelection(1);behavior->Finalize();pump(30);}
  check(behavior&&menu.size()>1&&!store->composing&&store->text==prefix+menu[1],"integrated_selection_commits_displayed_candidate");if(behavior)behavior->Release();press(VK_ESCAPE);
  WritePrivateProfileStringW(L"ai",L"enabled",L"1",(local/L"LangXianIME"/L"settings.ini").c_str());
  prefix=store->text;type("wsygdsb");menu=candidates();text=store->text;pump(750);
  fs::path request;for(const auto& file:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(file.path().extension()==L".req")request=file.path();
  check(!request.empty(),"TSF_timer_submits_AI_request");
  if(!request.empty()){
    std::ifstream in(request,std::ios::binary);std::string payload((std::istreambuf_iterator<char>(in)),{});
    auto start=payload.find("\"id\":\"")+6;auto end=payload.find('"',start);auto id=payload.substr(start,end-start);
    bool already=std::find(menu.begin(),menu.end(),L"我是一个大帅比")!=menu.end();
    auto response=request;response.replace_extension(L".res");
    {std::ofstream out(response,std::ios::binary);out<<id<<"\nAI\t"<<(already?u8"我是一个大手笔":u8"我是一个大帅比")<<'\n';}
    pump(250);auto updated=candidates();
    bool append=updated.size()==menu.size()+1&&std::equal(menu.begin(),menu.end(),updated.begin());
    check(append&&store->text==text&&store->composing,"TSF_AI_refresh_keeps_document_and_candidate_slots");
    if(append){press(static_cast<UINT>('1'+menu.size()));check(store->text==prefix+(already?L"我是一个大手笔":L"我是一个大帅比")&&!store->composing,"TSF_AI_number_selects_visible_sentence");}
  }
  press(VK_ESCAPE);
  prefix=store->text;type("zmzhizuochuzuihaowanddoi");menu=candidates();text=store->text;pump(750);
  request.clear();for(const auto& file:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(file.path().extension()==L".req")request=file.path();
  check(!request.empty(),"TSF_requests_AI_when_local_complete_decoding_fails");
  if(!request.empty()){
    std::ifstream in(request);std::string payload((std::istreambuf_iterator<char>(in)),{});auto start=payload.find("\"id\":\"")+6;auto id=payload.substr(start,payload.find('"',start)-start);
    auto response=request;response.replace_extension(L".res");
    {std::ofstream out(response);out<<id<<"\nAI\t"<<u8"怎么制作出最好玩的doi"<<'\n';}
    pump(250);auto updated=candidates();
    bool stable=updated.size()==menu.size()+1&&std::equal(menu.begin(),menu.end(),updated.begin());
    check(stable&&store->text==text&&store->composing,"TSF_AI_rescue_leaves_document_and_prefix_choices_stable");
    press(VK_TAB);check(store->text==prefix+L"怎么制作出最好玩的doi"&&!store->composing,"TSF_Tab_selects_complete_AI_sentence_exactly_once");
  }
  press(VK_ESCAPE);
  WritePrivateProfileStringW(L"ai",L"enabled",L"0",(local/L"LangXianIME"/L"settings.ini").c_str());
  keys->OnSetFocus(FALSE);manager->SetFocus(nullptr);pump(20);manager->SetFocus(doc);keys->OnSetFocus(TRUE);type("langxian");menu=candidates();check(store->composing&&!menu.empty(),"Chinese_input_after_focus_restore");press(VK_ESCAPE);
  state[VK_CAPITAL]=1;SetKeyboardState(state);BOOL eaten=FALSE;keys->OnKeyDown(context,VK_CAPITAL,1,&eaten);pump(180);
  HWND caps=capsWindow();wchar_t title[80]{};if(caps)GetWindowTextW(caps,title,80);
  check(caps&&!IsWindowVisible(caps)&&wcscmp(title,L"大写锁定：开")==0,"Caps_notice_tracks_hidden_host");
  pump(1250);check(caps&&!IsWindowVisible(caps),"Caps_notice_expires");state[VK_CAPITAL]=0;SetKeyboardState(state);keys->OnKeyDown(context,VK_CAPITAL,1,&eaten);pump(150);if(caps)GetWindowTextW(caps,title,80);check(caps&&wcscmp(title,L"大写锁定：关")==0,"Caps_off_notice");
  check(store->scopeReads>0,"TSF_reads_real_input_scope");
  check(GetForegroundWindow()==foreground,"test_never_changes_foreground_window");
  keys->OnSetFocus(FALSE);manager->SetFocus(nullptr);keys->Release();ui->Release();source->UnadviseSink(uiCookie);source->Release();hidden->Release();doc->Pop(TF_POPF_ALL);context->Release();doc->Release();DestroyWindow(store->window);store->Release();
  require(service->Deactivate(),"deactivate");check(!capsWindow(),"deactivate_destroys_Caps_notice");
  for(int n=0;n<3;++n){auto start=GetTickCount64();require(service->ActivateEx(manager,client,0),"reactivate source-built DLL");std::cout<<"reactivate_ms="<<GetTickCount64()-start<<'\n';require(service->Deactivate(),"deactivate again");}
  service->Release();manager->Deactivate();manager->Release();SetKeyboardState(initial);CoUninitialize();
  // Multiple applications can send metadata while another connection is
  // serializing candidates. Each pipe must retain its own incoming body.
  std::atomic<int> connectionErrors{0};std::vector<std::thread> clients;
  for(int worker=0;worker<4;++worker)clients.emplace_back([worker,&connectionErrors](){
    weasel::Client c;if(!c.Connect()){++connectionErrors;return;}c.StartSession();
    DWORD flags=worker%2+1;
    for(unsigned i=0;i<60;++i){c.SetEnhancementContext(flags,(worker+1)*1000000+i);c.ProcessKeyEvent(weasel::KeyEvent(i%2?'h':'z',0));if(!c.Echo())++connectionErrors;if(i%4==3)c.ClearComposition();}
    c.EndSession();c.Disconnect();
  });
  for(auto& clientThread:clients)clientThread.join();
  check(connectionErrors==0,"four_concurrent_IPC_clients_complete");
  // Module lifetime follows the host process because WTL owns window classes.
  std::cout<<"failures="<<failures<<'\n';return failures?1:0;
}
int wmain(){std::cout<<std::unitbuf;SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);try{wchar_t exe[MAX_PATH]{};GetModuleFileNameW(nullptr,exe,MAX_PATH);auto root=fs::path(exe).parent_path();int result=run(root);std::ifstream file(root/(L"local-"+std::to_wstring(GetCurrentProcessId()))/L"context-stats.txt");std::string stats((std::istreambuf_iterator<char>(file)),{});check(stats.find("invalid_metadata=0 ")!=std::string::npos,"concurrent_context_bodies_never_cross_connections");check(stats.find("stress_metadata=240 stress_sessions=4 stress_epochs=240")!=std::string::npos,"every_concurrent_context_arrives_once_in_its_session");check(stats.find("wrong_thread=0")!=std::string::npos,"all_IPC_handlers_run_on_UI_thread");std::cout<<stats<<'\n';return result||failures?1:0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}}
