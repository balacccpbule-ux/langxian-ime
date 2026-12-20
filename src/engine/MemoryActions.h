#pragma once
#include "UserDataRoot.h"
#include "PinyinEngine.h"
#include <objbase.h>
#include <fstream>
namespace langxian {
inline bool RequestMemoryAction(int action,const std::wstring& raw,const std::wstring& text) noexcept {
    try {
        const char* actions[]={"","pin","unpin","forget","undo"};
        if(action<1||action>4)return false;
        GUID guid{};if(FAILED(CoCreateGuid(&guid)))return false;
        wchar_t id[64]{};StringFromGUID2(guid,id,64);
        auto folder=UserDataRoot()/L"memory-actions";std::filesystem::create_directories(folder);
        auto target=folder/(std::wstring(id)+L".json"),tmp=folder/(std::wstring(id)+L".tmp");
        auto quote=[](const std::wstring& value){std::string out="\"";for(unsigned char c:ToUtf8(value)){if(c=='"'||c=='\\')out+='\\';if(c>=32)out+=static_cast<char>(c);}return out+'"';};
        {std::ofstream file(tmp,std::ios::binary);file<<"{\"action\":\""<<actions[action]<<"\",\"input\":"<<quote(action==4?L"":raw)<<",\"text\":"<<quote(action==4?L"":text)<<"}";if(!file)return false;}
        return MoveFileExW(tmp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING)!=FALSE;
    } catch(...){return false;}
}
}
