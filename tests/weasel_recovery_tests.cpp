#define NOMINMAX
#include <windows.h>
#include <WeaselUtility.h>
#include "../src/weasel/BrokerSupervisor.h"
#include <fstream>
#include <iostream>
#include <string>

static int failures=0;
static void check(bool ok,const char* name){std::cout<<name<<'='<<ok<<'\n';if(!ok)++failures;}
static bool waitMutex(const std::wstring& name,bool present){
  for(int n=0;n<100;++n){HANDLE h=OpenMutexW(SYNCHRONIZE,FALSE,name.c_str());bool found=h!=nullptr;if(h)CloseHandle(h);if(found==present)return true;Sleep(20);}return false;
}
int run(int argc,wchar_t** argv){
  // A real child process provides the broker's existing single-instance contract.
  if(argc==3&&std::wstring(argv[2])==L"--serve"){
    wchar_t name[160]{};GetEnvironmentVariableW(L"LANGXIAN_RECOVERY_TEST_MUTEX",name,160);
    HANDLE mutex=CreateMutexW(nullptr,FALSE,name);
    auto root=fs::path(argv[1]).parent_path().parent_path();
    {std::ofstream out(root/L"starts.txt",std::ios::app);out<<GetCurrentProcessId()<<'\n';}
    HANDLE stop=OpenEventW(SYNCHRONIZE,FALSE,(std::wstring(name)+L".stop").c_str());
    WaitForSingleObject(stop,10000);CloseHandle(stop);CloseHandle(mutex);return 0;
  }
  wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);
  auto root=fs::path(self).parent_path()/(L"weasel-recovery-"+std::to_wstring(GetCurrentProcessId()));
  fs::create_directories(root/L"agent");
  SetEnvironmentVariableW(L"USERPROFILE",root.c_str());SetEnvironmentVariableW(L"LANGXIAN_DATA_DIR",nullptr);
  SetEnvironmentVariableW(L"WEASEL_USER_DATA_DIR",nullptr);
  // Redirect HKCU for this test process only; never change the user's Rime key.
  auto keyName=L"Software\\LangXianRecoveryTest-"+std::to_wstring(GetCurrentProcessId());
  HKEY sandbox=nullptr;RegCreateKeyExW(HKEY_CURRENT_USER,keyName.c_str(),0,nullptr,0,KEY_ALL_ACCESS,nullptr,&sandbox,nullptr);
  RegOverridePredefKey(HKEY_CURRENT_USER,sandbox);
  HKEY legacy=nullptr;RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Rime\\Weasel",0,nullptr,0,KEY_ALL_ACCESS,nullptr,&legacy,nullptr);
  auto wrong=(root/L"original-rime").wstring();
  RegSetValueExW(legacy,L"RimeUserDir",0,REG_SZ,(BYTE*)wrong.c_str(),DWORD((wrong.size()+1)*sizeof(wchar_t)));RegCloseKey(legacy);
  check(WeaselUserDataPath()==root/L".langxian-ime"/L"weasel","original_Rime_registry_cannot_redirect_enhanced_data");
  auto isolated=root/L"isolated";SetEnvironmentVariableW(L"WEASEL_USER_DATA_DIR",isolated.c_str());
  check(WeaselUserDataPath()==isolated,"explicit_test_data_override_still_works");
  RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);RegCloseKey(sandbox);RegDeleteTreeW(HKEY_CURRENT_USER,keyName.c_str());
  auto name=L"Local\\LangXianRecoveryTest-"+std::to_wstring(GetCurrentProcessId());
  SetEnvironmentVariableW(L"LANGXIAN_RECOVERY_TEST_MUTEX",name.c_str());
  HANDLE stop=CreateEventW(nullptr,TRUE,FALSE,(name+L".stop").c_str());
  WritePrivateProfileStringW(L"runtime",L"python",self,(root/L"agent-runtime.ini").c_str());
  {std::ofstream script(root/L"agent"/L"main.py");script<<"synthetic process fixture";}
  langxian::BrokerSupervisor supervisor(root,root/L"state",name);
  supervisor.Poll(1000);
  bool started=waitMutex(name,true);check(started,"missing_broker_is_started_hidden");
  supervisor.Poll(2000);Sleep(100);
  auto starts=[&](){std::ifstream in(root/L"starts.txt");std::string line;int n=0;while(std::getline(in,line))++n;return n;};
  auto waitStarts=[&](int expected){for(int n=0;n<100;++n){if(starts()==expected)return true;Sleep(20);}return false;};
  check(starts()==1,"running_broker_not_duplicated");
  SetEvent(stop);check(waitMutex(name,false),"fixture_broker_exits");Sleep(100);ResetEvent(stop);
  supervisor.Poll(10000);check(waitMutex(name,true)&&waitStarts(2),"exited_broker_restarts");
  SetEvent(stop);waitMutex(name,false);Sleep(100);ResetEvent(stop);
  fs::create_directories(root/L"state");{std::ofstream signal(root/L"state"/L"stop.signal");signal<<"stop";}
  supervisor.Poll(20000);Sleep(100);check(starts()==2,"maintenance_stop_signal_suppresses_restart");
  fs::remove(root/L"state"/L"stop.signal");
  {langxian::BrokerSupervisor background(root,root/L"state",name);background.Start();check(waitMutex(name,true),"background_monitor_starts_broker");background.Stop();}
  SetEvent(stop);waitMutex(name,false);Sleep(100);CloseHandle(stop);
  // Only remove the test directory under this build directory, named by our PID.
  fs::remove_all(root);
  std::cout<<"failures="<<failures<<'\n';return failures?1:0;
}
int wmain(int argc,wchar_t** argv){std::cout<<std::unitbuf;try{return run(argc,argv);}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 2;}}
