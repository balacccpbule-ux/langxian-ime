#pragma once
#include "PinyinEngine.h"
#include <cstdint>
namespace langxian {
class AiBridge {
public:
    explicit AiBridge(const std::filesystem::path& root = {});
    ~AiBridge();
    void Update(const std::wstring& raw,const std::vector<Candidate>& local,bool allowed);
    void Cancel();
    bool Poll();
    const std::vector<Candidate>& Results() const { return results_; }
    std::filesystem::path RequestPath() const { return request_; }
    const std::wstring& StatusLabel() const { return status_; }
private:
    std::filesystem::path root_,request_,response_;
    std::string instance_,context_,id_,payload_;
    std::vector<Candidate> results_;
    std::wstring raw_;
    std::wstring status_;
    uint64_t due_=0,serial_=0;
    bool submitted_=false,received_=false;
};
}
