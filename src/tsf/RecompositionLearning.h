#pragma once
#include <windows.h>
#include <objbase.h>
#include <string>
#include <vector>
#include <fstream>
#include "../engine/UserDataRoot.h"

namespace langxian {
// Holds only short, contiguous commits made by this IME in one focused context.
// The caller supplies the text of its owned TSF range; no document-wide scan.
class RecompositionLearning {
public:
    struct Fragment {std::wstring input,text;};
    std::vector<Fragment> fragments;
    std::wstring current,published;
    ULONGLONG started=0,changed=0;
    bool edited=false;
    std::string session;
    unsigned sequence=0;
    static bool Chinese(const std::wstring& s){return !s.empty()&&s.size()<=64&&AllChinese(s);}
    static bool AllChinese(const std::wstring& s){for(auto c:s)if(c<0x4e00||c>0x9fff)return false;return true;}
    static bool Enabled(){try{auto ini=UserDataRoot()/L"settings.ini";return GetPrivateProfileIntW(L"learning",L"enabled",0,ini.c_str())&&GetPrivateProfileIntW(L"learning",L"recompose",0,ini.c_str());}catch(...){return false;}}
    void Clear(){fragments.clear();current.clear();published.clear();started=changed=0;edited=false;session.clear();sequence=0;}
    bool Append(const std::wstring& text,const std::wstring& raw,ULONGLONG now){
        if(!Chinese(text)||current.size()+text.size()>64||fragments.size()>=9)return false;
        if(fragments.empty())started=now;
        std::wstring input;
        for(auto c:raw){if((c>=L'a'&&c<=L'z')||c==L' '||c==L'\'')input+=c;else{input.clear();break;}}
        if(input.size()>240)input.clear();
        fragments.push_back({input,text});current+=text;changed=now;return true;
    }
    bool Observe(const std::wstring& text,ULONGLONG now){
        if(text==current)return true;
        if(!Chinese(text)||text.size()>current.size())return false;
        size_t i=0;for(auto c:current)if(i<text.size()&&c==text[i])++i;
        if(i!=text.size())return false;
        current=text;changed=now;edited=true;return true;
    }
    bool Due(ULONGLONG now)const{return fragments.size()>=2&&current.size()>=2&&now>=changed+800&&now<started+30000&&current!=published;}
    static std::string Id(){GUID g{};if(FAILED(CoCreateGuid(&g)))return {};auto p=reinterpret_cast<unsigned char*>(&g);std::string s;for(int i=0;i<16;++i){s+="0123456789abcdef"[p[i]>>4];s+="0123456789abcdef"[p[i]&15];}return s;}
    static std::string Quote(const std::wstring& value){
        int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0,nullptr,nullptr);
        std::string raw(n,0);if(n)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),raw.data(),n,nullptr,nullptr);
        std::string out="\"";for(unsigned char c:raw){if(c=='"'||c=='\\')out+='\\';if(c>=32)out+=static_cast<char>(c);}return out+'"';
    }
    void Publish() noexcept {try{
        if(!Enabled())return;auto root=UserDataRoot();auto ipc=root/L"ipc";std::error_code ec;
        if(std::filesystem::exists(root/L"clear-memory.signal")||std::filesystem::exists(root/L"clear-logs.signal"))return;
        size_t count=0;for(const auto& f:std::filesystem::directory_iterator(ipc,ec))if(f.path().extension()==L".event"&&++count>=256)return;if(ec)return;
        if(session.empty())session=Id();auto id=Id();if(id.empty()||session.empty())return;
        std::string data="{\"action\":\"recompose\",\"source\":\"recompose\",\"sensitive\":false,\"explicit\":"+std::string(edited?"true":"false")+",\"session\":\""+session+"\",\"event_id\":\""+id+"\",\"sequence\":"+std::to_string(++sequence)+",\"input\":\"\",\"selected\":"+Quote(current)+",\"position\":0,\"candidates\":[],\"fragments\":[";
        for(size_t i=0;i<fragments.size();++i){if(i)data+=',';data+="{\"input\":"+Quote(fragments[i].input)+",\"text\":"+Quote(fragments[i].text)+"}";}data+="]}";
        auto tmp=ipc/(id+".event.tmp"),target=ipc/(id+".event");
        {std::ofstream out(tmp,std::ios::binary);out<<data;if(!out)return;}
        if(MoveFileExW(tmp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING))published=current;else std::filesystem::remove(tmp,ec);
    }catch(...){} }
};
}
