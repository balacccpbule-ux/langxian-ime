#define NOMINMAX
#include <windows.h>
#include "PinyinEngine.h"
#include "RimeEngine.h"
#include "CandidateQuality.h"
#include <fstream>
#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <functional>
#include <mutex>
#include <chrono>
#pragma comment(lib,"normaliz.lib")
namespace langxian {
// One nasal-final substitution at a syllable boundary. Bounded expansion is
// also used twice for whole-word lookup; no other spelling mistakes are folded.
static std::vector<std::string> NasalVariants(const std::string& key) {
    std::vector<std::string> out;
    for(size_t i=1;i<key.size() && out.size()<12;++i) {
        if(key[i]!='n' || key[i-1]!='i') continue;
        bool back=i+1<key.size() && key[i+1]=='g';
        size_t end=i+1+(back?1:0);
        if(end<key.size() && std::string("aeiouv").find(key[end])!=std::string::npos) continue;
        auto variant=key;
        if(back) variant.erase(i+1,1); else variant.insert(i+1,"g");
        out.push_back(std::move(variant));
    }
    return out;
}
std::wstring FromUtf8(const std::string& s) {
    if(s.empty()) return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0);
    if(n<=0) return {};
    std::wstring out(n,0); MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),out.data(),n); return out;
}
std::string ToUtf8(const std::wstring& s) {
    if(s.empty()) return {};
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);
    if(n<=0) return {};
    std::string out(n,0); WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),(int)s.size(),out.data(),n,nullptr,nullptr); return out;
}
std::string Normalize(const std::wstring& input) {
    if(input.empty() || input.size()>240) return {};
    int n=NormalizeString(NormalizationKD,input.data(),(int)input.size(),nullptr,0);
    if(n<=0) return {};
    std::wstring text(n,0); n=NormalizeString(NormalizationKD,input.data(),(int)input.size(),text.data(),n);
    if(n<=0) return {};
    std::string key; bool tone=false;
    for(int i=0;i<n;++i) {
        wchar_t ch=text[i];
        if(ch>=L'A' && ch<=L'Z') ch+=32;
        if(ch>=L'a' && ch<=L'z') { key+=(char)ch; tone=false; }
        else if(ch==0x308 && !key.empty() && key.back()=='u') key.back()='v';
        else if(ch>=0x300 && ch<=0x36f) continue;
        else if(ch==L':' && !key.empty() && key.back()=='u') key.back()='v';
        else if(ch>=L'1' && ch<=L'5') { if(key.empty() || tone) return {}; tone=true; }
        else if(ch==L' ' || ch==L'\'' || ch==L'-') continue;
        else return {};
    }
    return key;
}
size_t PinyinEngine::Read(const std::filesystem::path& path, Lexicon& output,CandidateQuality* quality) {
    std::ifstream f(path,std::ios::binary); std::string line; size_t count=0;
    while(std::getline(f,line)) {
        if(line.size()>4096 || line.empty() || line[0]=='#') continue;
        auto a=line.find('\t'), b=line.find('\t',a==std::string::npos?0:a+1);
        if(a==std::string::npos) continue;
        auto key=line.substr(0,a);
        // Generated dictionaries already contain canonical ASCII keys. Avoid
        // two Win32 Unicode passes for every row; imported variants still use
        // the same full normalizer as before.
        if(key.size()>240||key.find_first_not_of("abcdefghijklmnopqrstuvwxyz")!=std::string::npos)
            key=Normalize(FromUtf8(key));
        auto text=FromUtf8(line.substr(a+1,b==std::string::npos?std::string::npos:b-a-1));
        if(key.empty() || text.empty() || text.size()>120 || text.find_first_of(L"\r\n\t")!=std::wstring::npos) continue;
        double freq=100; if(b!=std::string::npos) { try { freq=std::stod(line.substr(b+1)); } catch(...) {} }
        if(!std::isfinite(freq)) freq=100;
        if(quality)quality->Observe(text,std::clamp(freq,1.0,1e9));
        output[key].push_back({text,std::clamp(freq,1.0,1e9)}); ++count;
    }
    for(auto& pair:output) std::stable_sort(pair.second.begin(),pair.second.end(),[](const Entry& a,const Entry& b){return a.frequency>b.frequency;});
    return count;
}
struct PinyinEngine::DictionarySnapshot {
    Lexicon words;
    std::map<wchar_t,std::vector<std::string>> characters;
    CandidateQuality quality;
    size_t count=0;
};
PinyinEngine::PinyinEngine()=default;
PinyinEngine::~PinyinEngine()=default;
bool PinyinEngine::UsingRime() const {return rime_&&rime_->Available();}
bool PinyinEngine::Load(const std::filesystem::path& path, rime_api_t* borrowedApi) {
    // TSF can destroy/recreate the engine on each language switch. Keep one
    // immutable bundled dictionary per module; personal data stays per engine.
    // A changed/missing file never reuses the previous snapshot.
    struct Cache {
        std::mutex mutex;
        std::filesystem::path path;
        std::filesystem::file_time_type stamp{};
        uintmax_t bytes=0;
        std::shared_ptr<const DictionarySnapshot> data;
    };
    static Cache cache;
    std::error_code error;
    auto canonical=std::filesystem::weakly_canonical(path,error);
    if(error){dictionary_.reset();rime_.reset();count_=0;return false;}
    auto stamp=std::filesystem::last_write_time(path,error);
    if(error){dictionary_.reset();rime_.reset();count_=0;return false;}
    auto bytes=std::filesystem::file_size(path,error);
    if(error){dictionary_.reset();rime_.reset();count_=0;return false;}
    {
        std::lock_guard<std::mutex> guard(cache.mutex);
        if(!cache.data||cache.path!=canonical||cache.stamp!=stamp||cache.bytes!=bytes){
            auto next=std::make_shared<DictionarySnapshot>();
            next->count=Read(path,next->words,&next->quality);
            if(!next->count){dictionary_.reset();rime_.reset();count_=0;return false;}
            for(const auto& pair:next->words)if(pair.first.size()<=7)
                for(const auto& word:pair.second)if(word.text.size()==1)next->characters[word.text[0]].push_back(pair.first);
            cache.path=canonical;cache.stamp=stamp;cache.bytes=bytes;cache.data=std::move(next);
        }
        dictionary_=cache.data;count_=dictionary_->count;
    }
    try {rime_=borrowedApi?std::make_unique<RimeEngine>(borrowedApi):std::make_unique<RimeEngine>(path.parent_path());}catch(...){rime_.reset();}
    return true;
}
void PinyinEngine::SetUserDictionary(const std::filesystem::path& path) {
    if(userPath_==path)return;
    userPath_=path;userStamp_={};users_.clear();personal_.clear();ReloadUser();
    SetPreferences(path.empty()?std::filesystem::path{}:path.parent_path()/L"preferences.tsv");
}
void PinyinEngine::SetPreferences(const std::filesystem::path& path){auto next=path.empty()?std::filesystem::path{}:std::filesystem::absolute(path);if(next==preferencePath_)return;preferencePath_=std::move(next);preferenceStamp_={};preferences_.clear();canonicalPreferences_.clear();}
// Validate canonical syllables again in each native process. A stored lang
// reading must never match lan, even if it came from an older broad rule.
static bool MatchReading(const std::string& key,const std::vector<std::string>& tokens,unsigned& abbreviated){
    std::map<size_t,unsigned> positions{{0,0}};
    for(const auto& token:tokens){
        std::vector<std::pair<std::string,unsigned>> spellings{{token,0},{token.substr(0,1),1}};
        if(token=="lve"||token=="nve")spellings.push_back({token.substr(0,1)+"ue",0});
        if(token.size()>=3 && token.compare(token.size()-3,3,"ing")==0)spellings.push_back({token.substr(0,token.size()-1),0});
        else if(token.size()>=2 && token.compare(token.size()-2,2,"in")==0)spellings.push_back({token+"g",0});
        if(token.substr(0,2)=="zh"||token.substr(0,2)=="ch"||token.substr(0,2)=="sh")spellings.push_back({token.substr(0,2),1});
        std::map<size_t,unsigned> next;
        for(const auto& pos:positions)for(const auto& spelling:spellings)
            if(key.compare(pos.first,spelling.first.size(),spelling.first)==0){
                auto end=pos.first+spelling.first.size();auto count=pos.second+spelling.second;
                auto found=next.find(end);if(found==next.end()||found->second>count)next[end]=count;
            }
        positions=std::move(next);if(positions.empty())return false;
    }
    auto found=positions.find(key.size());if(found==positions.end())return false;
    abbreviated=found->second;return true;
}
void PinyinEngine::ApplyPreferences(const std::string& key,std::vector<Candidate>& result,size_t limit){
    if(preferencePath_.empty())return;
    if(!GetPrivateProfileIntW(L"learning",L"enabled",0,(preferencePath_.parent_path()/L"settings.ini").c_str()))return;
    if(std::filesystem::exists(preferencePath_.parent_path()/L"clear-memory.signal"))return;
    std::error_code error;auto stamp=std::filesystem::last_write_time(preferencePath_,error);
    if(error){preferences_.clear();canonicalPreferences_.clear();preferenceStamp_={};return;}
    if(stamp!=preferenceStamp_){
        std::map<std::string,std::vector<Preference>> next;
        if(std::filesystem::file_size(preferencePath_,error)>16*1024*1024||error)return;
        // Readers allow rename/delete so the broker can atomically publish
        // while several applications have the previous snapshot open.
        HANDLE handle=CreateFileW(preferencePath_.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE)return;
        LARGE_INTEGER size{};bool readable=GetFileSizeEx(handle,&size)&&size.QuadPart>=0&&size.QuadPart<=16*1024*1024;
        std::string snapshot;if(readable)snapshot.resize(static_cast<size_t>(size.QuadPart));
        DWORD received=0;if(readable&&!snapshot.empty())readable=ReadFile(handle,snapshot.data(),static_cast<DWORD>(snapshot.size()),&received,nullptr)&&received==snapshot.size();
        CloseHandle(handle);if(!readable)return;
        std::istringstream file(snapshot);std::string line;
        if(!std::getline(file,line))return;
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        const bool extended=line=="# in-ing-v3";
        const bool ordered=line=="# in-ing-v2"||extended;
        if(!ordered&&line!="# in-ing-v1"){preferences_.clear();canonicalPreferences_.clear();preferenceStamp_=stamp;return;}
        size_t rows=0;
        while(rows++<10000&&std::getline(file,line)){
            if(line.size()>4096)continue;
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            std::istringstream row(line);std::string raw,text,count,reading,priority;
            if(!std::getline(row,raw,'\t')||!std::getline(row,text,'\t')||!std::getline(row,count,'\t')||!std::getline(row,reading,'\t'))continue;
            unsigned rank=0;if(ordered){if(!std::getline(row,priority,'\t')||(priority!="0"&&priority!="1"&&priority!="2"))continue;rank=static_cast<unsigned>(priority[0]-'0');}
            unsigned long long expires=0;bool confirmed=true;
            if(extended){std::string expiry,state;if(!std::getline(row,expiry,'\t')||!std::getline(row,state)||(state!="0"&&state!="1"))continue;
                try{size_t end=0;expires=std::stoull(expiry,&end);if(end!=expiry.size())continue;}catch(...){continue;}confirmed=state=="1";}
            auto normalized=Normalize(FromUtf8(raw));auto word=FromUtf8(text);unsigned frequency=0;
            try{size_t end=0;frequency=std::stoul(count,&end);if(end!=count.size())continue;}catch(...){continue;}
            if(normalized.empty()||word.empty()||word.size()>120||!frequency||frequency>255||std::any_of(word.begin(),word.end(),[](wchar_t c){return c<0x4e00||c>0x9fff;}))continue;
            std::istringstream syllables(reading);std::string token;std::vector<std::string> tokens;
            while(syllables>>token){if(token.size()>7||token.find_first_not_of("abcdefghijklmnopqrstuvwxyz")!=std::string::npos){tokens.clear();break;}tokens.push_back(token);}
            unsigned abbreviated=0;if(tokens.empty()||tokens.size()!=word.size()||!MatchReading(normalized,tokens,abbreviated))continue;
            next[normalized].push_back({word,frequency,std::move(tokens),rank,expires,confirmed});
        }
        if(file.bad())return;preferences_=std::move(next);preferenceStamp_=stamp;
        canonicalPreferences_.clear();
        for(const auto& entry:preferences_)for(const auto& item:entry.second){
            std::string full;for(const auto& token:item.reading)full+=token;
            if(full==entry.first&&item.reading.size()>=2)canonicalPreferences_[full[0]].push_back(item);
        }
    }
    auto found=preferences_.find(key);std::vector<Preference> alternatives;
    if(found==preferences_.end()){
        auto possible=canonicalPreferences_.find(key[0]);
        if(possible!=canonicalPreferences_.end())for(const auto& item:possible->second){
            if(key.size()<item.reading.size())continue;unsigned abbreviated=0;
            if(MatchReading(key,item.reading,abbreviated))alternatives.push_back(item);
        }
        if(alternatives.empty())return;
    }
    // Promote at most one choice, by at most four positions. Nasal alternatives
    // keep a fully spelled exact first candidate ahead of them.
    const Preference* best=nullptr;
    const auto now=static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    for(const auto& item:found==preferences_.end()?alternatives:found->second){if(!item.confirmed&&item.expires<=now)continue;
        if(!best||item.priority>best->priority||(item.priority==best->priority&&item.count>best->count))best=&item;}
    if(!best)return;unsigned abbreviated=0;if(!MatchReading(key,best->reading,abbreviated))return;
    auto existing=std::find_if(result.begin(),result.end(),[&](const Candidate& item){return item.text==best->text;});
    size_t original=existing==result.end()?result.size():static_cast<size_t>(existing-result.begin());
    size_t steps=std::min<unsigned>(4,best->count);size_t destination=original>steps?original-steps:0;
    if(best->priority)destination=0;
    std::string full;for(const auto& token:best->reading)full+=token;
    if(!best->priority&&!abbreviated&&full!=key&&!result.empty())destination=std::max<size_t>(1,destination);
    if(existing==result.end())destination=std::min(destination,limit>1?limit-1:0);
    Candidate choice=existing==result.end()?Candidate{best->text,0,L"记忆",static_cast<unsigned>(best->reading.size()),abbreviated}:*existing;
    if(existing!=result.end())result.erase(existing);choice.label=!best->confirmed?L"暂记":best->priority==2?L"置顶":best->priority==1?L"最近选择":L"记忆";
    choice.trusted=best->priority==2||(best->confirmed&&best->count>=3);
    result.insert(result.begin()+std::min(destination,result.size()),std::move(choice));
    if(result.size()>limit)result.resize(limit);
}
void PinyinEngine::ReloadUser() {
    if(userPath_.empty()) return;
    std::error_code ec; auto stamp=std::filesystem::last_write_time(userPath_,ec);
    if(ec) { users_.clear();personal_.clear();userStamp_={};return; }
    if(stamp==userStamp_) return;
    Lexicon next; Read(userPath_,next); users_=std::move(next); userStamp_=stamp;
    personal_.clear();
    if(!dictionary_)return;
    for(const auto& pair:users_)for(const auto& word:pair.second){
        if(personal_.size()>=10000)return;
        std::vector<std::string> tokens;std::set<std::pair<size_t,size_t>> failed;
        std::function<bool(size_t,size_t)> split=[&](size_t ch,size_t pos){
            if(ch==word.text.size())return pos==pair.first.size();
            if(pos>=pair.first.size()||failed.count({ch,pos}))return false;
            auto found=dictionary_->characters.find(word.text[ch]);
            if(found!=dictionary_->characters.end())for(const auto& token:found->second){
                auto typed=token;if(typed=="lve"||typed=="nve")typed[1]='u';
                if(pair.first.compare(pos,token.size(),token)!=0&&pair.first.compare(pos,typed.size(),typed)!=0)continue;
                tokens.push_back(token);if(split(ch+1,pos+token.size()))return true;tokens.pop_back();
            }
            failed.insert({ch,pos});return false;
        };
        if(split(0,0))personal_.push_back({word.text,word.frequency,std::move(tokens)});
    }
}
bool PinyinEngine::ExactReading(const std::string& key,const std::wstring& text) const {
    if(!dictionary_)return false;
    // These are equivalent spellings of one syllable, not nasal corrections.
    // Keep the raw input unchanged for composition, AI requests and memory.
    auto umlaut=key;
    for(const auto* alias:{"lue","nue"})
        for(size_t pos=umlaut.find(alias);pos!=std::string::npos;pos=umlaut.find(alias,pos+3))umlaut[pos+1]='v';
    if(umlaut!=key&&ExactReading(umlaut,text))return true;
    const auto& words_=dictionary_->words;
    auto whole=words_.find(key);
    if(whole!=words_.end()&&std::any_of(whole->second.begin(),whole->second.end(),[&](const Entry& entry){return entry.text==text;}))return true;
    std::map<std::pair<size_t,size_t>,bool> memo;
    std::function<bool(size_t,size_t)> match=[&](size_t letter,size_t character){
        if(character==text.size())return letter==key.size();
        if(letter>=key.size())return false;
        auto state=std::make_pair(letter,character);auto remembered=memo.find(state);if(remembered!=memo.end())return remembered->second;
        for(size_t length=std::min<size_t>(48,key.size()-letter);length>0;--length){
            auto found=words_.find(key.substr(letter,length));if(found==words_.end())continue;
            for(const auto& entry:found->second)
                if(text.compare(character,entry.text.size(),entry.text)==0&&match(letter+length,character+entry.text.size()))return memo[state]=true;
        }
        return memo[state]=false;
    };
    return match(0,0);
}
std::vector<Candidate> PinyinEngine::Query(const std::wstring& input,size_t limit) {
    auto key=Normalize(input); if(key.empty() || !limit) return {};
    if(!dictionary_)return {};
    const auto& words_=dictionary_->words;
    const auto* quality_=&dictionary_->quality;
    ReloadUser(); const size_t beam=12;
    if(UsingRime()){
        auto result=rime_->Query(key,48,[&](const std::wstring& text){return quality_->Known(text);});
        quality_->Rank(result,limit,[&](const std::wstring& text){return ExactReading(key,text);});
        std::vector<Candidate> merged;auto personal=users_.find(key);
        if(personal!=users_.end())for(const auto& word:personal->second)merged.push_back({word.text,std::log(word.frequency),L"个人"});
        std::vector<Candidate> personalMatches;
        for(const auto& word:personal_){
            if(key.size()<word.reading.size()||word.reading.empty()||key[0]!=word.reading[0][0])continue;
            unsigned abbreviated=0;
            if(MatchReading(key,word.reading,abbreviated))personalMatches.push_back({word.text,std::log(word.frequency),L"个人",static_cast<unsigned>(word.reading.size()),abbreviated,true});
        }
        std::stable_sort(personalMatches.begin(),personalMatches.end(),[](const Candidate& a,const Candidate& b){return a.score>b.score;});
        merged.insert(merged.end(),personalMatches.begin(),personalMatches.end());
        merged.insert(merged.end(),result.begin(),result.end());std::set<std::wstring> seen;
        merged.erase(std::remove_if(merged.begin(),merged.end(),[&](const Candidate& item){return !seen.insert(item.text).second;}),merged.end());
        ApplyPreferences(key,merged,limit);if(merged.size()>limit)merged.resize(limit);return merged;
    }
    std::vector<std::vector<Candidate>> paths(key.size()+1); paths[0].push_back({L"",0,L""});
    auto trim=[&](std::vector<Candidate>& v,size_t cap){
        std::stable_sort(v.begin(),v.end(),[](const Candidate& a,const Candidate& b){return a.score>b.score;});
        std::set<std::wstring> seen;
        v.erase(std::remove_if(v.begin(),v.end(),[&](const Candidate& c){return !seen.insert(c.text).second;}),v.end());
        if(v.size()>cap) v.resize(cap);
    };
    for(size_t i=0;i<key.size();++i) {
        if(paths[i].empty()) continue; trim(paths[i],beam);
        for(size_t len=1;len<=48 && i+len<=key.size();++len) {
            auto part=key.substr(i,len);
            auto variants=NasalVariants(part); variants.insert(variants.begin(),part);
            for(const auto& spelling:variants) for(const auto* dict:std::initializer_list<const Lexicon*>{&words_,&users_}) {
                auto found=dict->find(spelling); if(found==dict->end()) continue;
                const auto& entries=found->second;
                for(size_t e=0;e<std::min(entries.size(),beam);++e) {
                    const auto& word=entries[e];
                    bool fuzzy=spelling!=part;
                    double score=std::log(word.frequency)-19.0 + (dict==&users_?8.0:0.0) - (fuzzy?4.0:0.0);
                    for(const auto& prefix:paths[i]) paths[i+len].push_back({prefix.text+word.text,prefix.score+score,fuzzy||!prefix.label.empty()?L"容错":L""});
                }
            }
            if(paths[i+len].size()>beam*beam*3) trim(paths[i+len],beam);
        }
    }
    auto result=paths[key.size()]; trim(result,limit);
    std::vector<Candidate> exact;
    for(const auto* dict:std::initializer_list<const Lexicon*>{&users_,&words_}) {
        auto it=dict->find(key); if(it==dict->end()) continue;
        for(const auto& e:it->second) { exact.push_back({e.text,std::log(e.frequency),dict==&users_?L"个人":L""}); if(exact.size()>=limit) break; }
        if(exact.size()>=limit) break;
    }
    auto variants=NasalVariants(key); auto first=variants;
    std::set<std::string> visited(variants.begin(),variants.end()); visited.insert(key);
    for(const auto& one:first) for(const auto& two:NasalVariants(one))
        if(variants.size()<64 && visited.insert(two).second) variants.push_back(two);
    std::vector<Candidate> fuzzyWords;
    for(const auto& spelling:variants) for(const auto* dict:std::initializer_list<const Lexicon*>{&users_,&words_}) {
        auto it=dict->find(spelling); if(it==dict->end()) continue;
        for(const auto& e:it->second) fuzzyWords.push_back({e.text,std::log(e.frequency)+(dict==&users_?8.0:0.0),L"容错"});
    }
    trim(fuzzyWords,limit);
    // Keep exact matches first, but reserve visible room for corrections when
    // many exact homophones would otherwise hide the entire fuzzy subsystem.
    if(!fuzzyWords.empty() && limit>=3 && exact.size()>limit-2) exact.resize(limit-2);
    exact.insert(exact.end(),fuzzyWords.begin(),fuzzyWords.end());
    exact.insert(exact.end(),result.begin(),result.end()); std::set<std::wstring> seen;
    exact.erase(std::remove_if(exact.begin(),exact.end(),[&](const Candidate& c){return !seen.insert(c.text).second;}),exact.end());
    if(exact.empty()) {
        for(size_t split=key.size();split-- > 0;) {
            if(paths[split].empty()) continue;
            const auto part=key.substr(split); std::vector<Candidate> completions;
            auto full=words_.find(part);
            if(full!=words_.end() && std::any_of(full->second.begin(),full->second.end(),[](const Entry& e){return e.text.size()==1;})) continue;
            for(const auto* dict:std::initializer_list<const Lexicon*>{&users_,&words_}) {
                size_t scanned=0;
                for(auto it=dict->lower_bound(part);it!=dict->end() && it->first.compare(0,part.size(),part)==0 && scanned<12000;++it,++scanned) {
                    for(size_t e=0;e<std::min<size_t>(it->second.size(),3);++e) {
                        const auto& w=it->second[e];
                        completions.push_back({paths[split][0].text+w.text,paths[split][0].score+std::log(w.frequency)-0.4*(it->first.size()-part.size()),L"补全"});
                    }
                }
            }
            if(!completions.empty()) { trim(completions,limit); exact=std::move(completions); break; }
        }
    }
    ApplyPreferences(key,exact,limit);if(exact.size()>limit) exact.resize(limit); return exact;
}
std::vector<Candidate> PinyinEngine::Hints(const std::wstring& input,size_t limit) {
    if(!dictionary_)return {};
    const auto& words_=dictionary_->words;
    ReloadUser(); auto key=Normalize(input); std::vector<Candidate> result; std::set<std::wstring> seen;
    for(size_t length=std::min<size_t>(48,key.size());length>=4;--length) {
        for(size_t start=0;start+length<=key.size();++start) for(const auto* dict:std::initializer_list<const Lexicon*>{&users_,&words_}) {
            auto it=dict->find(key.substr(start,length)); if(it==dict->end()) continue;
            for(size_t n=0;n<std::min<size_t>(it->second.size(),2);++n) {
                const auto& e=it->second[n];
                if(e.text.size()>=2 && seen.insert(e.text).second) result.push_back({e.text,e.frequency,L""});
                if(result.size()>=limit) return result;
            }
        }
    }
    return result;
}
}
