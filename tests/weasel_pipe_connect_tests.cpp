#include "../vendor/weasel/WeaselIPC/stdafx.h"
#include <PipeChannel.h>
#include <iostream>
// Force a real client to connect between the two server API calls. The
// production implementation below must accept ERROR_PIPE_CONNECTED as success.
static HANDLE earlyClient=INVALID_HANDLE_VALUE,createdServer=INVALID_HANDLE_VALUE;
static HANDLE CreatePipeWithEarlyClient(LPCWSTR name,DWORD access,DWORD mode,DWORD instances,DWORD output,DWORD input,DWORD timeout,LPSECURITY_ATTRIBUTES security){
  createdServer=CreateNamedPipeW(name,access,mode,instances,output,input,timeout,security);
  if(createdServer!=INVALID_HANDLE_VALUE)earlyClient=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
  return createdServer;
}
#undef CreateNamedPipe
#define CreateNamedPipe CreatePipeWithEarlyClient
#include "../vendor/weasel/WeaselIPC/PipeChannel.cpp"
#undef CreateNamedPipe
struct TestChannel:weasel::PipeChannelBase {
  TestChannel():PipeChannelBase(std::wstring(L"test"),4096,nullptr){}
  using PipeChannelBase::_ConnectServerPipe;
};
int main(){
  bool passed=true;TestChannel channel;
  for(int n=0;n<16;++n){
    std::wstring name=L"\\\\.\\pipe\\LangXian-connect-race-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(n);
    HANDLE server=INVALID_HANDLE_VALUE;
    try{server=channel._ConnectServerPipe(name);}catch(DWORD error){std::cout<<"connect_error="<<error<<'\n';passed=false;}
    bool ok=server!=INVALID_HANDLE_VALUE&&earlyClient!=INVALID_HANDLE_VALUE;
    if(ok){DWORD sent=0,received=0,payload=42,value=0;ok=WriteFile(earlyClient,&payload,sizeof(payload),&sent,nullptr)&&ReadFile(server,&value,sizeof(value),&received,nullptr)&&value==42&&sent==sizeof(payload)&&received==sizeof(value);}
    passed=passed&&ok;
    if(earlyClient!=INVALID_HANDLE_VALUE)CloseHandle(earlyClient);
    if(createdServer!=INVALID_HANDLE_VALUE){DisconnectNamedPipe(createdServer);CloseHandle(createdServer);}
    earlyClient=createdServer=INVALID_HANDLE_VALUE;
  }
  std::cout<<"early_client_connection_delivers_payload_16_times="<<passed<<'\n';return passed?0:1;
}
