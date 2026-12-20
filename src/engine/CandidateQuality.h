#pragma once
#include "PinyinEngine.h"
#include <unordered_map>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include <functional>
namespace langxian {
// A bounded lexical prior from the bundled public dictionary. This is not a
// semantic oracle: complete dictionary entries remain selectable regardless
// of frequency; only generated combinations compete within a narrow window.
class CandidateQuality {
    std::unordered_map<uint64_t,double> frequencies_;
    std::unordered_map<uint32_t,double> pairs_;
    static uint64_t Append(uint64_t hash,wchar_t ch){return (hash^static_cast<uint16_t>(ch))*1099511628211ULL;}
    static uint64_t Hash(const std::wstring& text){uint64_t value=14695981039346656037ULL;for(auto ch:text)value=Append(value,ch);return value;}
    double Frequency(uint64_t key)const{auto found=frequencies_.find(key);return found==frequencies_.end()?0:found->second;}
    // Extra search paths must not break a supported word into isolated letters
    // just because those characters occur together in names elsewhere. Whole
    // dictionary entries, native sentences and explicit user choices bypass this.
    size_t IsolatedCharacters(const std::wstring& text)const{
        std::vector<size_t> cost(text.size()+1,text.size());cost[0]=0;
        for(size_t start=0;start<text.size();++start){
            cost[start+1]=std::min(cost[start+1],cost[start]+1);
            uint64_t hash=14695981039346656037ULL;
            for(size_t end=start;end<text.size()&&end<start+16;++end){
                hash=Append(hash,text[end]);
                if(end>start&&Frequency(hash)>=1000)cost[end+1]=std::min(cost[end+1],cost[start]);
            }
        }
        return cost.back();
    }
    bool HasWordEnding(const std::wstring& text)const{
        for(size_t length=2;length<=std::min<size_t>(16,text.size());++length)
            if(Known(text.substr(text.size()-length)))return true;
        return false;
    }
public:
    void Clear(){frequencies_.clear();pairs_.clear();}
    void Observe(const std::wstring& text,double frequency){
        auto hash=Hash(text);auto& previous=frequencies_[hash];if(previous>=frequency)return;
        double delta=std::log1p(frequency)-std::log1p(previous);previous=frequency;
        if(text.size()<2||text.size()>16)return;
        for(size_t i=1;i<text.size();++i)pairs_[(static_cast<uint32_t>(text[i-1])<<16)|static_cast<uint16_t>(text[i])]+=delta;
    }
    bool Known(const std::wstring& text)const{return Frequency(Hash(text))>0;}
    double Score(const std::wstring& text)const{
        if(text.empty())return -1e6;
        std::vector<double> paths(text.size()+1,-1e6);paths[0]=0;
        for(size_t start=0;start<text.size();++start){
            uint64_t hash=14695981039346656037ULL;
            for(size_t end=start;end<text.size()&&end<start+16;++end){
                hash=Append(hash,text[end]);double frequency=Frequency(hash);
                if(frequency)paths[end+1]=std::max(paths[end+1],paths[start]+std::log(frequency)-19.0);
            }
        }
        double whole=Frequency(Hash(text));if(whole)paths.back()=std::max(paths.back(),std::log(whole)-19.0);
        double associations=0;
        for(size_t i=1;i<text.size();++i){
            auto found=pairs_.find((static_cast<uint32_t>(text[i-1])<<16)|static_cast<uint16_t>(text[i]));
            associations+=std::log((found==pairs_.end()?0:found->second)+.1);
        }
        return paths.back()/text.size()+associations/std::max<size_t>(1,text.size()-1);
    }
    void Rank(std::vector<Candidate>& candidates,size_t limit,const std::function<bool(const std::wstring&)>& exactReading={})const{
        struct Evaluated{Candidate candidate;bool known;bool exact;double quality;};
        std::vector<Evaluated> scored;double bestExact=-1e6,bestFuzzy=-1e6;bool haveKnown=false;
        size_t nativeIsolated=SIZE_MAX;
        std::unordered_map<std::wstring,bool> particles;
        for(const auto& candidate:candidates){
            if(candidate.score>0)nativeIsolated=std::min(nativeIsolated,IsolatedCharacters(candidate.text));
            if(candidate.text.size()>2&&candidate.text.back()==L'吧')particles[candidate.text.substr(0,candidate.text.size()-1)]=true;
        }
        for(auto& candidate:candidates){
            const auto& text=candidate.text;
            bool known=Known(text);
            if(!known&&candidate.score<=0&&IsolatedCharacters(text)>nativeIsolated)continue;
            // Only reject an unsupported terminal homophone when Rime actually
            // offered the same prefix with the particle. Never rewrite a word.
            if(!known&&text.size()>2&&std::wstring(L"把八爸").find(text.back())!=std::wstring::npos&&
               !HasWordEnding(text)&&particles.count(text.substr(0,text.size()-1)))continue;
            double quality=Score(text)+candidate.score;
            // Sentence-final 吧 is grammatical, not a lexical adjacency. Score
            // its prefix instead of letting incidental name bigrams dominate.
            if(!known&&text.size()>2&&text.back()==L'吧'&&!HasWordEnding(text))quality=Score(text.substr(0,text.size()-1))+candidate.score;
            bool exact=candidate.abbreviated||!exactReading||exactReading(candidate.text);
            haveKnown=haveKnown||known;
            if(!known){auto& best=exact?bestExact:bestFuzzy;best=std::max(best,quality);}
            scored.push_back({std::move(candidate),known,exact,quality});
        }
        std::stable_sort(scored.begin(),scored.end(),[](const Evaluated& a,const Evaluated& b){
            if(a.known!=b.known)return a.known;
            if(!a.known&&a.exact!=b.exact)return a.exact;
            return !a.known&&a.quality>b.quality;
        });
        // Keep Rime's dictionary alternatives visible, including nasal forms,
        // but use an exact complete reading as the first choice when available.
        auto firstExact=std::find_if(scored.begin(),scored.end(),[](const Evaluated& item){return item.known&&item.exact;});
        if(firstExact!=scored.end())std::rotate(scored.begin(),firstExact,firstExact+1);
        double primary=bestExact>-1e6?bestExact:bestFuzzy;
        candidates.clear();bool haveGenerated=false;
        for(auto& item:scored){
            if(!item.known&&(haveKnown||item.quality<primary-.35))continue;
            // The lexical prior cannot certify several invented homophones as
            // meaningful. Show one local sentence; dictionary homophones and
            // explicit memories remain available, and AI can add its own choice.
            if(!item.known&&haveGenerated)continue;
            haveGenerated=haveGenerated||!item.known;
            if(!item.known&&(item.candidate.abbreviated>=2||item.candidate.syllables>=8))item.candidate.label=L"本地推测";
            item.candidate.score=item.quality;candidates.push_back(std::move(item.candidate));
            if(candidates.size()>=limit)break;
        }
    }
};
}
