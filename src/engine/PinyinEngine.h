#pragma once
#include <string>
#include <vector>
#include <map>
#include <filesystem>
#include <memory>
struct rime_api_t;
namespace langxian {
struct Candidate { std::wstring text; double score = 0; std::wstring label; unsigned syllables=0; unsigned abbreviated=0; bool trusted=false; };
class RimeEngine;
class CandidateQuality;
std::string Normalize(const std::wstring& input);
std::wstring FromUtf8(const std::string& input);
std::string ToUtf8(const std::wstring& input);
class PinyinEngine {
public:
    PinyinEngine();
    ~PinyinEngine();
    bool Load(const std::filesystem::path& path, rime_api_t* borrowedApi=nullptr);
    void SetUserDictionary(const std::filesystem::path& path);
    void SetPreferences(const std::filesystem::path& path);
    std::vector<Candidate> Query(const std::wstring& input, size_t limit = 9);
    std::vector<Candidate> Hints(const std::wstring& input, size_t limit = 24);
    size_t Size() const { return count_; }
    bool UsingRime() const;
private:
    struct Entry { std::wstring text; double frequency; };
    using Lexicon = std::map<std::string, std::vector<Entry>>;
    struct DictionarySnapshot;
    std::shared_ptr<const DictionarySnapshot> dictionary_;
    Lexicon users_;
    struct Personal {std::wstring text;double frequency;std::vector<std::string> reading;};
    std::vector<Personal> personal_;
    std::filesystem::path userPath_;
    std::filesystem::file_time_type userStamp_{};
    struct Preference {std::wstring text;unsigned count;std::vector<std::string> reading;unsigned priority=0;unsigned long long expires=0;bool confirmed=true;};
    std::filesystem::path preferencePath_;
    std::filesystem::file_time_type preferenceStamp_{};
    std::map<std::string,std::vector<Preference>> preferences_;
    std::map<char,std::vector<Preference>> canonicalPreferences_;
    size_t count_ = 0;
    std::unique_ptr<RimeEngine> rime_;
    void ReloadUser();
    void ApplyPreferences(const std::string&,std::vector<Candidate>&,size_t);
    bool ExactReading(const std::string&,const std::wstring&) const;
    static size_t Read(const std::filesystem::path&, Lexicon&,CandidateQuality* quality=nullptr);
};
}
