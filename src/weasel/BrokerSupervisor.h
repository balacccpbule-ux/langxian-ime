#pragma once
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
namespace langxian {
class BrokerSupervisor {
 public:
  BrokerSupervisor(std::filesystem::path directory, std::filesystem::path state,
                   std::wstring mutexName = L"Local\\LangXianIME.Agent")
      : directory_(std::move(directory)), state_(std::move(state)),
        mutexName_(std::move(mutexName)) {}
  ~BrokerSupervisor() { Stop(); if(child_)CloseHandle(child_); }
  BrokerSupervisor(const BrokerSupervisor&)=delete;
  BrokerSupervisor& operator=(const BrokerSupervisor&)=delete;

  // Only the monitor thread calls Poll while Start is active. No UI/Rime calls.
  void Poll(ULONGLONG now) {
    if(child_){
      if(WaitForSingleObject(child_,0)==WAIT_TIMEOUT)return;
      DWORD code=0;GetExitCodeProcess(child_,&code);Record("broker_exited",code);
      CloseHandle(child_);child_=nullptr;
    }
    HANDLE running=OpenMutexW(SYNCHRONIZE,FALSE,mutexName_.c_str());
    if(running){CloseHandle(running);backoff_=1000;return;}
    if(GetLastError()!=ERROR_FILE_NOT_FOUND)return;
    std::error_code error;
    if(std::filesystem::exists(state_/L"stop.signal",error)||error||now<nextAttempt_)return;
    nextAttempt_=now+backoff_;
    backoff_=(std::min)(backoff_*2,ULONGLONG(60000));
    wchar_t python[32768]{};
    auto config=directory_/L"agent-runtime.ini";
    DWORD length=GetPrivateProfileStringW(L"runtime",L"python",L"",python,32768,config.c_str());
    if(!length||length>=32767||!std::filesystem::is_regular_file(python,error))return;
    auto script=directory_/L"agent"/L"main.py";
    if(!std::filesystem::is_regular_file(script,error))return;
    std::wstring command=L"\""+std::wstring(python)+L"\" \""+script.wstring()+L"\" --serve";
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags=STARTF_USESHOWWINDOW;startup.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION process{};
    if(CreateProcessW(python,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                      nullptr,directory_.c_str(),&startup,&process)){
      CloseHandle(process.hThread);child_=process.hProcess;
      Record("broker_started",process.dwProcessId);
    }else{Record("broker_start_failed",GetLastError());}
  }
  void Start() {
    if(thread_.joinable())return;
    stopping_=false;
    try { thread_=std::thread([this]{
      std::unique_lock<std::mutex> lock(mutex_);
      while(!stopping_){
        lock.unlock();
        try{Poll(GetTickCount64());}catch(...){Record("monitor_error",0);}
        lock.lock();
        wake_.wait_for(lock,std::chrono::seconds(5),[this]{return stopping_;});
      }
    }); } catch(...) { Record("monitor_start_failed",0); }
  }
  void Stop() {
    {std::lock_guard<std::mutex> lock(mutex_);stopping_=true;}
    wake_.notify_all();if(thread_.joinable())thread_.join();
  }
 private:
  void Record(const char* event,DWORD value) noexcept {
    try{
      std::error_code error;std::filesystem::create_directories(state_,error);
      if(error)return;
      auto path=state_/L"broker-recovery.log";
      auto size=std::filesystem::file_size(path,error);
      std::ofstream out(path,(!error&&size>65536)?std::ios::trunc:std::ios::app);
      out<<GetTickCount64()<<' '<<event<<' '<<value<<'\n';
    }catch(...){}
  }
  std::filesystem::path directory_,state_;
  std::wstring mutexName_;
  HANDLE child_=nullptr;
  ULONGLONG nextAttempt_=0,backoff_=1000;
  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable wake_;
  bool stopping_=false;
};
}
