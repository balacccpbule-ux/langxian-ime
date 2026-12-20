#include "../vendor/weasel/WeaselUI/stdafx.h"
#include <RimeWithWeasel.h>
#include <WeaselIPC.h>
#include <iostream>
#include <fstream>
#include <map>
#include <set>
CAppModule _Module;
struct ObservedHandler:RimeWithWeaselHandler {
  using RimeWithWeaselHandler::RimeWithWeaselHandler;
  unsigned flagsSeen[3]{},polls=0,invalidMetadata=0;
  unsigned stressMetadata=0;
  DWORD owner=GetCurrentThreadId();unsigned wrongThread=0;
  std::map<DWORD,DWORD> stressWorkers;
  std::set<DWORD> stressEpochs;
  void SetEnhancementContext(DWORD flags,DWORD epoch,DWORD session)override{
    wrongThread+=GetCurrentThreadId()!=owner;
    if(flags<3)++flagsSeen[flags];
    if(epoch==0)++invalidMetadata;
    if(epoch>=1000000){
      ++stressMetadata;
      auto worker=epoch/1000000;
      auto inserted=stressWorkers.emplace(session,worker);
      if(worker<1||worker>4||epoch%1000000>=60||flags!=(worker-1)%2+1||
         (!inserted.second&&inserted.first->second!=worker)||!stressEpochs.insert(epoch).second)++invalidMetadata;
    }
    RimeWithWeaselHandler::SetEnhancementContext(flags,epoch,session);
  }
  bool PollEnhancements(DWORD epoch,DWORD session,EatLine eat)override{++polls;return RimeWithWeaselHandler::PollEnhancements(epoch,session,eat);}
  ~ObservedHandler(){wchar_t root[MAX_PATH]{};GetEnvironmentVariableW(L"LOCALAPPDATA",root,MAX_PATH);std::ofstream out(fs::path(root)/L"context-stats.txt");out<<"unknown="<<flagsSeen[0]<<" allowed="<<flagsSeen[1]<<" blocked="<<flagsSeen[2]<<" polls="<<polls<<" invalid_metadata="<<invalidMetadata<<" stress_metadata="<<stressMetadata<<" stress_sessions="<<stressWorkers.size()<<" stress_epochs="<<stressEpochs.size()<<" wrong_thread="<<wrongThread;}
};
int main(){
  if(weasel::GetInstanceSuffix().empty())return 2;
  SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
  auto name=L"LangXianRenderTest-"+std::to_wstring(GetCurrentProcessId());
  auto desktop=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
  if(!desktop||!SetThreadDesktop(desktop))return 5;
  CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);_Module.Init(nullptr,GetModuleHandle(nullptr));
  weasel::UI ui;ObservedHandler handler(&ui);handler.Initialize();
  weasel::Server server;server.SetRequestHandler(&handler);
  if(!server.Start())return 3;
  ui.Create(server.GetHWnd());
  server.Run();ui.Destroy();handler.Finalize();_Module.Term();CoUninitialize();return 0;
}
