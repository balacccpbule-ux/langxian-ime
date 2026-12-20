#include "../vendor/weasel/WeaselUI/stdafx.h"
#include <WeaselIPC.h>
#include <ResponseParser.h>
#include <EnhancementProtocol.h>
#include <iostream>
CAppModule _Module;
int main(int argc,char** argv){
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);_Module.Init(nullptr,GetModuleHandle(nullptr));
  const bool shutdown=argc==2&&std::string(argv[1])=="--shutdown";
  weasel::Client client;if(!client.Connect()){std::cout<<"server_connected=0\n";return shutdown?0:1;}
  if(shutdown){client.ShutdownServer();std::cout<<"shutdown_sent=1\n";return 0;}
  client.StartSession();client.FocusIn();client.SetEnhancementContext(weasel::ENHANCEMENT_CONTEXT_BLOCKED,1);
  if(!client.Echo()){std::cout<<"server_session=0\n";return 2;}
  auto start=GetTickCount64();weasel::Context context;weasel::Status status;weasel::Config config;
  const bool spelling=argc==2&&std::string(argv[1])=="--spelling";
  if(spelling||(argc==2&&std::string(argv[1])=="--quality")){
    bool passed=true;
    const auto samples=spelling?std::vector<std::pair<std::string,std::wstring>>{{"zhanlue",L"战略"},{"zhanlve",L"战略"},{"lue",L"略"},{"lve",L"略"},{"hulue",L"忽略"},{"nue",L"虐"},{"nve",L"虐"}}:std::vector<std::pair<std::string,std::wstring>>{{"shandiaoba",L"删掉吧"},{"qudiaoba",L"去掉吧"},{"jixuba",L"继续吧"},{"duofupan",L"多复盘"},{"zhuhuihua",L"主会话"}};
    for(const auto& sample:samples){
      client.ClearComposition();context.clear();std::wstring commit;
      for(char c:sample.first){client.ProcessKeyEvent(weasel::KeyEvent(c,0));weasel::ResponseParser parser(nullptr,&context,&status,&config);client.GetResponseData(std::ref(parser));}
      bool correct=!context.cinfo.candies.empty()&&(spelling||context.cinfo.candies.size()==1)&&context.cinfo.candies[0].str==sample.second;
      client.ProcessKeyEvent(weasel::KeyEvent('1',0));weasel::ResponseParser parser(&commit,&context,&status,&config);client.GetResponseData(std::ref(parser));
      correct=correct&&commit==sample.second&&status.schema_id==L"langxian";passed=passed&&correct;
      std::cout<<sample.first<<"_display_and_commit="<<correct<<'\n';
    }
    client.ClearComposition();client.EndSession();client.Disconnect();_Module.Term();CoUninitialize();return passed?0:3;
  }
  for(char c:std::string("zhuhuihua")){client.ProcessKeyEvent(weasel::KeyEvent(c,0));weasel::ResponseParser parser(nullptr,&context,&status,&config);client.GetResponseData(std::ref(parser));}
  bool correct=!context.cinfo.candies.empty()&&context.cinfo.candies[0].str==L"主会话";
  std::cout<<"ascii_mode="<<status.ascii_mode<<" disabled="<<status.disabled<<" candidates="<<context.cinfo.candies.size()<<'\n';
  std::wcout<<L"schema_id="<<status.schema_id<<L'\n';
  client.ClearComposition();client.EndSession();client.Disconnect();_Module.Term();CoUninitialize();
  std::cout<<"server_connected=1 main_conversation_first="<<correct<<" query_ms="<<GetTickCount64()-start<<'\n';return correct?0:3;
}
