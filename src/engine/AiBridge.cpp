#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include "AiBridge.h"
#include "UserDataRoot.h"
namespace langxian {
static std::string randomId(){
    GUID guid{};if(FAILED(CoCreateGuid(&guid))) return {};
    const auto* bytes=reinterpret_cast<const unsigned char*>(&guid);const char* hex="0123456789abcdef";std::string out;
    for(int i=0;i<16;++i){out+=hex[bytes[i]>>4];out+=hex[bytes[i]&15];}return out;
}
static std::string quoted(const std::wstring& text){
    std::string out="\"";
    for(unsigned char ch:ToUtf8(text)){if(ch=='"'||ch=='\\')out+='\\';if(ch>=32)out+=(char)ch;}
    return out+'"';
}
static void removeFile(const std::filesystem::path& path){std::error_code ec;if(!path.empty())std::filesystem::remove(path,ec);}
AiBridge::AiBridge(const std::filesystem::path& root):root_(root){
    if(root_.empty())root_=UserDataRoot();
    instance_=randomId();request_=root_/L"ipc"/(instance_+".req");response_=root_/L"ipc"/(instance_+".res");
}
AiBridge::~AiBridge(){Cancel();}
void AiBridge::Cancel(){
    removeFile(request_);removeFile(response_);raw_.clear();context_.clear();id_.clear();payload_.clear();results_.clear();status_.clear();submitted_=false;received_=false;
}
void AiBridge::Update(const std::wstring& raw,const std::vector<Candidate>& local,bool allowed){
    try {
        auto ini=root_/L"settings.ini";
        if(!allowed || !GetPrivateProfileIntW(L"ai",L"enabled",0,ini.c_str()) || instance_.empty()){Cancel();return;}
        const auto key=Normalize(raw);
        const auto threshold=std::clamp<UINT>(GetPrivateProfileIntW(L"ai",L"min_chars",8,ini.c_str()),2,80);
        unsigned syllables=0,abbreviated=0;
        for(const auto& candidate:local)if(candidate.syllables>syllables){syllables=candidate.syllables;abbreviated=candidate.abbreviated;}
        bool compressed=threshold==8&&key.size()>=4&&syllables>=4&&syllables<=240&&abbreviated>=2&&abbreviated<=syllables;
        if(key.size()<threshold&&!compressed){Cancel();return;}
        if(!local.empty()&&(local.front().trusted||local.front().label==L"个人")&&
           GetPrivateProfileIntW(L"ai",L"local_fast_path",1,ini.c_str())&&
           !GetPrivateProfileIntW(L"ai",L"continuation",0,ini.c_str())){Cancel();return;}
        if(raw==raw_)return;
        removeFile(request_);removeFile(response_);results_.clear();submitted_=false;received_=false;
        if(context_.empty())context_=randomId();
        raw_=raw;id_=instance_+"-"+std::to_string(++serial_);
        status_=L"AI等待";
        payload_="{\"id\":\""+id_+"\",\"context_id\":\""+context_+"\",\"input\":"+quoted(raw)+",\"local_candidates\":[";
        for(size_t i=0;i<local.size()&&i<5;++i){if(i)payload_+=',';payload_+=quoted(local[i].text);}
        payload_+="],\"input_syllables\":"+std::to_string(syllables)+",\"abbreviated_syllables\":"+std::to_string(abbreviated)+"}";
        UINT delay=std::clamp<UINT>(GetPrivateProfileIntW(L"ai",L"delay_ms",450,ini.c_str()),200,2000);
        if(delay==450&&GetPrivateProfileIntW(L"ai",L"adaptive_delay",1,ini.c_str())&&(key.size()>=24||abbreviated>=2))delay=280;
        due_=GetTickCount64()+delay;
    } catch(...){Cancel();}
}
bool AiBridge::Poll(){
    try {
        if(raw_.empty()||received_)return false;
        if(!GetPrivateProfileIntW(L"ai",L"enabled",0,(root_/L"settings.ini").c_str())){Cancel();return false;}
        if(!submitted_ && GetTickCount64()>=due_){
            // The agent/installer creates this folder with current-user-only ACLs.
            if(!std::filesystem::is_directory(root_/L"ipc")){status_=L"AI离线";return false;}
            auto tmp=request_;tmp+=L".tmp";
            {std::ofstream f(tmp,std::ios::binary|std::ios::trunc);f<<payload_;if(!f)return false;}
            if(!MoveFileExW(tmp.c_str(),request_.c_str(),MOVEFILE_REPLACE_EXISTING))return false;
            submitted_=true;
            status_=L"AI生成中";
        }
        if(submitted_&&GetTickCount64()>due_+12000){received_=true;status_=L"AI超时";removeFile(request_);return false;}
        std::error_code ec;
        if(!submitted_||!std::filesystem::is_regular_file(response_,ec)||std::filesystem::file_size(response_,ec)>4096)return false;
        std::ifstream f(response_,std::ios::binary);std::string line;
        if(!std::getline(f,line))return false;
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line!=id_)return false;
        std::vector<Candidate> next;
        std::wstring completion=L"AI无匹配";
        while(std::getline(f,line)&&next.size()<4){
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            auto split=line.find('\t');if(split==std::string::npos)continue;
            auto label=FromUtf8(line.substr(0,split));auto text=FromUtf8(line.substr(split+1));
            if(label==L"STATUS"){
                if(text==L"key_missing")completion=L"AI未配置";
                else if(text==L"key_unavailable")completion=L"AI密钥不可读";
                else if(text!=L"no_result")completion=L"AI离线";
                continue;
            }
            if((label==L"AI"||label==L"续写")&&!text.empty()&&text.size()<=160&&text.find_first_of(L"\r\n\t") == std::wstring::npos)next.push_back({text,0,label});
        }
        results_=std::move(next);received_=true;status_=results_.empty()?completion:L"";removeFile(response_);return !results_.empty();
    } catch(...){return false;}
}
}
