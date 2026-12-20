#include "stdafx.h"
#include <filesystem>
#include <string>
#include <WeaselUtility.h>
#include "../../../src/engine/UserDataRoot.h"

fs::path WeaselUserDataPath() {
  WCHAR _path[MAX_PATH] = {0};
  // Explicit per-process override for isolated tests and portable distributions.
  DWORD overrideLength=GetEnvironmentVariableW(L"WEASEL_USER_DATA_DIR",_path,_countof(_path));
  if(overrideLength>0&&overrideLength<_countof(_path))return fs::path(_path);
  // This fork owns a separate scheme and must not follow the original Weasel
  // installer's shared registry value back into the user's original Rime data.
  return langxian::UserDataRoot()/L"weasel";
}

fs::path WeaselSharedDataPath() {
  wchar_t _path[MAX_PATH] = {0};
  GetModuleFileNameW(NULL, _path, _countof(_path));
  return fs::path(_path).remove_filename().append("data");
}

std::string GetCustomResource(const char* name, const char* type) {
  const HINSTANCE module = 0;  // main executable
  HRSRC hRes = FindResourceA(module, name, type);
  if (hRes) {
    HGLOBAL hData = LoadResource(module, hRes);
    if (hData) {
      const char* data = (const char*)::LockResource(hData);
      size_t size = ::SizeofResource(module, hRes);

      if (data && size) {
        if (data[size - 1] == '\0')  // null-terminated string
          size--;
        return std::string(data, size);
      }
    }
  }

  return std::string();
}
