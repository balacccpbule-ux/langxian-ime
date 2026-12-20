#pragma once
#include "PinyinEngine.h"
#include <cstdint>
#include <functional>
struct rime_api_t;
namespace langxian {
// Adapter owns a private session. Runtime files never use the system Rime user
// directory; dictionary learning remains disabled in the bundled schema.
class RimeEngine {
public:
    explicit RimeEngine(const std::filesystem::path& binaryDirectory);
    // The owner must outlive this adapter and serialize calls on its Rime API.
    explicit RimeEngine(rime_api_t* borrowedApi);
    ~RimeEngine();
    bool Available() const { return session_!=0; }
    std::vector<Candidate> Query(const std::string& input,size_t limit,const std::function<bool(const std::wstring&)>& knownWord={});
private:
    uintptr_t session_=0;
    rime_api_t* borrowed_=nullptr;
};
}
