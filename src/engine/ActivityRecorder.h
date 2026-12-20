#pragma once
#include <windows.h>
#include <objbase.h>
#include <fstream>
#include "PinyinEngine.h"
#include "UserDataRoot.h"
namespace langxian {
// Only the active IME composition is supplied by TSF. No keyboard hook or
// surrounding document text is read. The broker protects and rotates logs.
class ActivityRecorder {
    std::string session_;
    ULONGLONG started_=0;
    unsigned sequence_=0;
    bool blocked_=false;
    static std::string Id() {
        GUID value{};if(FAILED(CoCreateGuid(&value)))return {};
        const auto bytes=reinterpret_cast<const unsigned char*>(&value);
        const char* hex="0123456789abcdef";std::string result;
        for(int i=0;i<16;++i){result+=hex[bytes[i]>>4];result+=hex[bytes[i]&15];}return result;
    }
    static std::string Quote(const std::wstring& value) {
        std::string out="\"";
        for(unsigned char c:ToUtf8(value)){if(c=='"'||c=='\\')out+='\\';if(c>=32)out+=static_cast<char>(c);}return out+'"';
    }
public:
    void Reset(){session_.clear();blocked_=false;sequence_=0;started_=0;}
    void Record(const char* action,const std::wstring& input,const std::vector<Candidate>& candidates,
                const std::wstring& selected,const wchar_t* source,bool safe,unsigned position=0,bool explicitChoice=true) noexcept {
        try {
            if(!safe){blocked_=true;return;}
            if(blocked_||input.size()>240||selected.size()>240)return;
            auto root=UserDataRoot();
            bool logging=GetPrivateProfileIntW(L"logging",L"enabled",0,(root/L"settings.ini").c_str())!=0;
            bool learning=GetPrivateProfileIntW(L"learning",L"enabled",0,(root/L"settings.ini").c_str())!=0;
            if(!logging && !(learning && std::string(action)=="commit" && position>0))return;
            if(std::filesystem::exists(root/L"clear-logs.signal"))return;
            auto ipc=root/L"ipc";std::error_code error;
            unsigned count=0;
            for(const auto& file:std::filesystem::directory_iterator(ipc,error))
                if(file.path().extension()==L".event"&&++count>=256)return;
            if(error)return;
            if(session_.empty()){session_=Id();started_=GetTickCount64();sequence_=0;}
            auto id=Id();if(session_.empty()||id.empty())return;
            std::string payload="{\"session\":\""+session_+"\",\"event_id\":\""+id+"\",\"position\":"+std::to_string(position)+",\"action\":\""+action+"\",\"sensitive\":false,\"sequence\":"+std::to_string(++sequence_)+
                ",\"elapsed_ms\":"+std::to_string(GetTickCount64()-started_)+",\"explicit\":"+(explicitChoice?"true":"false")+",\"input\":"+Quote(input)+",\"selected\":"+Quote(selected)+",\"source\":"+Quote(source)+",\"candidates\":[";
            for(size_t i=0;i<candidates.size()&&i<9;++i){if(i)payload+=',';payload+=Quote(candidates[i].text.substr(0,160));}payload+="]}";
            auto tmp=ipc/(id+".event.tmp"),target=ipc/(id+".event");
            {std::ofstream file(tmp,std::ios::binary|std::ios::trunc);file<<payload;if(!file){std::filesystem::remove(tmp,error);return;}}
            if(!MoveFileExW(tmp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING))std::filesystem::remove(tmp,error);
        }catch(...){/* Logging must never prevent typing. */}
    }
};
}
