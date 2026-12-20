#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
namespace langxian {
inline std::filesystem::path UserDataRoot() {
    wchar_t path[32768]{};
    DWORD size=GetEnvironmentVariableW(L"LANGXIAN_DATA_DIR",path,32768);
    if(size>0&&size<32768)return std::filesystem::path(path);
    size=GetEnvironmentVariableW(L"USERPROFILE",path,32768);
    if(!size||size>=32768)throw std::runtime_error("Windows user profile unavailable");
    return std::filesystem::path(path)/L".langxian-ime";
}
}
