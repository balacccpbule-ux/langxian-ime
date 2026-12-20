#include "../vendor/weasel/WeaselUI/stdafx.h"
#include <RimeWithWeasel.h>
#include <ResponseParser.h>
#include <EnhancementProtocol.h>
#include <filesystem>
#include <fstream>
#include <iostream>
CAppModule _Module;
namespace fs=std::filesystem;
int run(){
  std::cout<<std::unitbuf;
  SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);_Module.Init(nullptr,GetModuleHandle(nullptr));
  wchar_t path[MAX_PATH]{};GetModuleFileNameW(nullptr,path,MAX_PATH);auto root=fs::path(path).parent_path();
  auto local=root/(L"local-"+std::to_wstring(GetCurrentProcessId()));
  fs::create_directories(root/L"user");fs::create_directories(local/L"LangXianIME"/L"ipc");fs::create_directories(root/L"logs");
  wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);auto logs=fs::path(temp)/L"weasel-fork-isolated-tests";fs::create_directories(logs);
  SetEnvironmentVariableW(L"WEASEL_USER_DATA_DIR",(root/L"user").c_str());SetEnvironmentVariableW(L"LOCALAPPDATA",local.c_str());SetEnvironmentVariableW(L"LANGXIAN_DATA_DIR",(local/L"LangXianIME").c_str());SetEnvironmentVariableW(L"TEMP",logs.c_str());
  {std::ofstream ini(local/L"LangXianIME"/L"settings.ini");ini<<"[ai]\nenabled=0\n[logging]\nenabled=1\n[learning]\nenabled=1\n";}
  std::cout<<"initializing_isolated_backend\n";
  weasel::UI ui;RimeWithWeaselHandler handler(&ui);handler.Initialize();
  std::cout<<"backend_initialized\n";
  wchar_t client[]=L"action=session\nsession.client_app=isolated-weasel-test.exe\nsession.client_type=tsf\n.\n";
  DWORD session=handler.AddSession(client);handler.FocusIn(0,session);
  int failures=0;auto check=[&](bool ok,const char* name){std::cout<<name<<'='<<ok<<'\n';if(!ok)++failures;};
  check(session!=0,"native_session_created");
  weasel::Context context;weasel::Status status;std::wstring commit;
  auto key=[&](UINT value,UINT mask=0){
    std::wstring response;bool eaten=handler.ProcessKeyEvent(weasel::KeyEvent(value,mask),session,[&](std::wstring& line){response+=line;return true;});
    context=weasel::Context();status.reset();commit.clear();
    weasel::Config config;weasel::ResponseParser parser(&commit,&context,&status,&config);parser(response.data(),static_cast<UINT>(response.size()));return eaten;
  };
  auto type=[&](const char* value){handler.ClearComposition(session);for(auto c:std::string(value))key(c);};
  auto contains=[&](const wchar_t* value){for(const auto& c:context.cinfo.candies)if(c.str==value)return true;return false;};
  type("zhuhuihua");check(!context.cinfo.candies.empty()&&context.cinfo.candies[0].str==L"主会话","quality_main_conversation_first");
  key('1');check(commit==L"主会话"&&!status.composing,"digit_matches_displayed_candidate");
  type("shandiaoba");check(context.cinfo.candies.size()==1&&context.cinfo.candies[0].str==L"删掉吧","terminal_particle_not_meaningless_combination");
  key('1');check(commit==L"删掉吧"&&!status.composing,"filtered_candidate_commits_exactly");
  type("duofupan");check(context.cinfo.candies.size()==1&&context.cinfo.candies[0].str==L"多复盘","generated_alternatives_do_not_pad_display");
  type("zmzhizuochuzuihaowanddoi");
  check(!context.cinfo.candies.empty()&&std::all_of(context.cinfo.comments.begin(),context.cinfo.comments.end(),[](const weasel::Text& t){return t.str.empty();}),"partial_sentence_candidates_have_no_long_spelling_hints");
  type("langxian");check(contains(L"狼筅"),"rare_word_langxian");
  key(ibus::Return);check(commit==L"langxian","enter_commits_raw_letters");
  for(const auto& sample:std::vector<std::pair<std::string,std::wstring>>{{"zhanlue",L"战略"},{"lue",L"略"},{"nue",L"虐"},{"hulue",L"忽略"}}){
    type(sample.first.c_str());bool matches=!context.cinfo.candies.empty()&&context.cinfo.candies[0].str==sample.second;
    key('1');check(matches&&commit==sample.second&&!status.composing,"umlaut_e_alias_display_and_commit");
  }
  type("wsygdsb");check(!context.cinfo.candies.empty(),"initials_have_complete_candidates");
  type("woshiygdsb");check(!context.cinfo.candies.empty(),"mixed_pinyin_has_complete_candidates");
  type("yin");check(contains(L"应"),"in_includes_ing");
  type("lan");check(!contains(L"狼"),"an_ang_remain_distinct");
  type("nihao");auto selected=context.cinfo.candies[0].str;
  check(!key('v',ibus::CONTROL_MASK),"ctrl_v_passes_through_while_composing");
  check(!key('c',ibus::CONTROL_MASK),"ctrl_c_passes_through_while_composing");
  key('1');check(commit==selected,"shortcuts_do_not_change_candidate_selection");
  auto eventCount=[&](){size_t n=0;for(auto& item:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(item.path().extension()==L".event")++n;return n;};
  check(eventCount()==0,"unknown_scope_never_records");
  handler.SetEnhancementContext(weasel::ENHANCEMENT_CONTEXT_ALLOWED,10,session);
  type("zhuhuihua");key('1');check(eventCount()>0,"allowed_explicit_choice_is_logged");
  auto ini=local/L"LangXianIME"/L"settings.ini";
  WritePrivateProfileStringW(L"ai",L"enabled",L"1",ini.c_str());
  type("zmzhizuochuzuihaowanddoi");auto rescueOriginal=context.cinfo.candies;
  check(!ui.memoryMenu()(0),"native_prefix_cannot_be_pinned_as_whole_input");
  Sleep(520);handler.PollEnhancements(10,session,[](std::wstring&){return true;});
  fs::path rescueRequest;for(auto& item:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(item.path().extension()==L".req")rescueRequest=item.path();
  check(!rescueRequest.empty(),"AI_can_rescue_input_without_complete_local_candidate");
  if(!rescueRequest.empty()){
    std::ifstream file(rescueRequest);std::string payload((std::istreambuf_iterator<char>(file)),{});auto start=payload.find("\"id\":\"")+6;auto id=payload.substr(start,payload.find('"',start)-start);
    auto response=rescueRequest;response.replace_extension(L".res");
    {std::ofstream out(response);out<<id<<"\nAI\t"<<langxian::ToUtf8(L"怎么制作出最好玩的doi")<<'\n';}
    std::wstring update;handler.PollEnhancements(10,session,[&](std::wstring& line){update+=line;return true;});
    weasel::Config config;weasel::ResponseParser parser(nullptr,&context,nullptr,&config);parser(update.data(),static_cast<UINT>(update.size()));
    bool stable=context.cinfo.candies.size()==rescueOriginal.size()+1;
    for(size_t i=0;i<rescueOriginal.size()&&stable;++i)stable=context.cinfo.candies[i].str==rescueOriginal[i].str;
    check(stable&&rescueOriginal.size()<=3,"AI_rescue_preserves_native_prefix_slots_without_noise_padding");
    check(!key(ibus::Tab,ibus::CONTROL_MASK)&&commit.empty(),"ctrl_tab_remains_application_shortcut");
    check(key(ibus::Tab)&&commit==L"怎么制作出最好玩的doi"&&!status.composing,"Tab_selects_exact_complete_AI_rescue_sentence");
  }
  type("zmzhizuochuzuihaowanddoi");key('1');
  check(status.composing,"partial_candidate_selection_keeps_remaining_input");
  type("wsygdsb");auto original=context.cinfo.candies;
  check(!context.cinfo.comments.empty()&&context.cinfo.comments[0].str==L"AI等待","AI_pending_state_visible_before_response");
  Sleep(520);handler.PollEnhancements(10,session,[](std::wstring&){return true;});
  fs::path request;for(auto& item:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(item.path().extension()==L".req")request=item.path();
  check(!request.empty(),"safe_abbreviated_input_submits_debounced_request");
  if(!request.empty()){
    std::ifstream file(request,std::ios::binary);std::string payload((std::istreambuf_iterator<char>(file)),{});
    auto start=payload.find("\"id\":\"")+6;auto end=payload.find('"',start);auto id=payload.substr(start,end-start);
    const std::wstring aiText=contains(L"我是一个大帅比")?L"我是一个大手笔":L"我是一个大帅比";
    auto response=request;response.replace_extension(L".res");
    {std::ofstream out(response,std::ios::binary);out<<id<<"\nAI\t"<<langxian::ToUtf8(aiText)<<'\n';}
    std::wstring update;
    bool arrived=handler.PollEnhancements(10,session,[&](std::wstring& line){update+=line;return true;});
    check(arrived&&update.find(L"commit=")==std::wstring::npos&&update.find(L"ctx.preedit=")==std::wstring::npos,"ai_poll_only_updates_candidates");
    if(arrived){
      std::wstring encoded;check(weasel::ParseEnhancementCandidates(update.data(),update.size(),10,encoded),"real_AI_response_passes_strict_TSF_parser");
      weasel::Config config;weasel::ResponseParser parser(nullptr,&context,nullptr,&config);parser(update.data(),static_cast<UINT>(update.size()));
      bool stable=context.cinfo.candies.size()==original.size()+1;
      for(size_t i=0;i<original.size()&&stable;++i)stable=context.cinfo.candies[i].str==original[i].str;
      check(stable,"ai_append_preserves_existing_slots");
      key(static_cast<UINT>('1'+original.size()));check(commit==aiText,"ai_number_commits_displayed_sentence");
    }
  }
  type("wsygdsb");original=context.cinfo.candies;
  Sleep(520);handler.PollEnhancements(10,session,[](std::wstring&){return true;});
  request.clear();for(auto& item:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(item.path().extension()==L".req")request=item.path();
  if(!request.empty()&&!original.empty()){
    std::ifstream file(request);std::string payload((std::istreambuf_iterator<char>(file)),{});auto start=payload.find("\"id\":\"")+6;auto id=payload.substr(start,payload.find('"',start)-start);
    auto response=request;response.replace_extension(L".res");{std::ofstream out(response);out<<id<<"\nAI\t"<<langxian::ToUtf8(original[0].str)<<'\n';}
    std::wstring update;bool changed=handler.PollEnhancements(10,session,[&](std::wstring& line){update+=line;return true;});
    weasel::Config config;weasel::ResponseParser parser(nullptr,&context,nullptr,&config);parser(update.data(),static_cast<UINT>(update.size()));
    check(changed&&context.cinfo.candies.size()==original.size()&&std::equal(original.begin(),original.end(),context.cinfo.candies.begin(),[](const weasel::Text& a,const weasel::Text& b){return a.str==b.str;})&&context.cinfo.comments[0].str==L"AI校对","AI_agreement_is_visible_without_duplicate_or_reorder");
  }else check(false,"AI_agreement_is_visible_without_duplicate_or_reorder");
  WritePrivateProfileStringW(L"ai",L"enabled",L"0",ini.c_str());
  type("zhuhuihua");
  auto commands=local/L"LangXianIME"/L"memory-actions";
  auto commandCount=[&](){size_t n=0;if(fs::exists(commands))for(auto& p:fs::directory_iterator(commands))if(p.path().extension()==L".json")++n;return n;};
  auto menu=ui.memoryMenu()(0);check(static_cast<bool>(menu),"safe_candidate_memory_menu_available");
  auto commandBefore=commandCount();if(menu)menu(1);
  check(commandCount()==commandBefore+1,"candidate_menu_pin_writes_command_without_commit");
  auto staleMenu=ui.memoryMenu()(0);type("langxian");commandBefore=commandCount();if(staleMenu)staleMenu(3);
  check(commandCount()==commandBefore,"stale_candidate_menu_cannot_change_new_input_memory");
  type("zhuhuihua");key(ibus::space);
  bool ordinary=false;for(auto& p:fs::directory_iterator(local/L"LangXianIME"/L"ipc"))if(p.path().extension()==L".event"){
    std::ifstream f(p.path());std::string body((std::istreambuf_iterator<char>(f)),{});
    if(body.find("\"action\":\"commit\"")!=std::string::npos&&body.find("\"explicit\":false")!=std::string::npos)ordinary=true;
  }
  check(ordinary,"space_first_candidate_is_provisional_learning");
  auto before=eventCount();handler.SetEnhancementContext(weasel::ENHANCEMENT_CONTEXT_BLOCKED,11,session);
  type("zhuhuihua");check(!ui.memoryMenu()(0),"private_scope_has_no_memory_menu");
  type("nihao");key('1');check(eventCount()==before,"blocked_scope_never_records");
  std::wstring poll;check(!handler.PollEnhancements(10,session,[&](std::wstring& line){poll+=line;return true;})&&poll.empty(),"stale_poll_has_no_commit_side_effect");
  handler.RemoveSession(session);handler.Finalize();_Module.Term();CoUninitialize();
  std::cout<<"failures="<<failures<<'\n';return failures?1:0;
}
int main(){try{return run();}catch(const std::exception& e){std::cerr<<"exception="<<e.what()<<'\n';return 2;}catch(...){std::cerr<<"unknown_exception\n";return 3;}}
