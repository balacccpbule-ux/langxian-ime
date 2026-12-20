#pragma once
#include "../engine/PinyinEngine.h"
#include "../engine/AiBridge.h"
#include "../engine/ActivityRecorder.h"
#include <algorithm>
#include <memory>

namespace langxian {
// Used only by WeaselServer, under its existing serialized IPC handler.
struct EnhancementSession {
    explicit EnhancementSession(const std::filesystem::path& root={}):ai(root){}
    DWORD epoch=0,disposition=0;
    bool focused=false,selectionExplicit=true;
    size_t highlighted=0,nativePrefixCount=0;
    std::wstring raw,pendingCommit,pendingReading;
    std::vector<Candidate> candidates;
    AiBridge ai;
    ActivityRecorder activity;
    bool Safe()const{return focused&&disposition==1;}
    size_t RecommendedIndex()const{
        if(Safe())for(size_t i=nativePrefixCount;i<candidates.size();++i){
            const auto& label=candidates[i].label;
            if(label==L"AI"||label==L"AI校对"||label.find(L"·AI")!=std::wstring::npos)return i;
        }
        return candidates.size();
    }
    void Cancel(){ai.Cancel();raw.clear();candidates.clear();highlighted=0;nativePrefixCount=0;selectionExplicit=true;activity.Reset();}
    void Context(DWORD flags,DWORD nextEpoch){
        if(epoch!=nextEpoch){Cancel();epoch=nextEpoch;}
        if(disposition!=flags){Cancel();disposition=flags;}
    }
    bool Poll(DWORD expectedEpoch){
        if(!Safe()||epoch!=expectedEpoch||raw.empty())return false;
        auto before=ai.StatusLabel();bool arrived=ai.Poll();
        bool changed=before!=ai.StatusLabel();
        if(!arrived)return changed;
        for(const auto& value:ai.Results()){
            auto existing=std::find_if(candidates.begin()+(std::min)(nativePrefixCount,candidates.size()),candidates.end(),[&](const Candidate& c){return c.text==value.text;});
            if(existing!=candidates.end()){
                existing->label=(existing->label.empty()||existing->label==L"本地推测")?L"AI校对":existing->label+L"·AI";changed=true;
            } else if(candidates.size()<6){
                candidates.push_back(value);changed=true;
            }
        }
        return changed;
    }
    bool Select(size_t index){
        if(index>=candidates.size())return false;
        const auto value=candidates[index];
        activity.Record("commit",raw,candidates,value.text,value.label==L"AI"?L"ai":L"candidate",Safe(),static_cast<unsigned>(index+1),selectionExplicit);
        pendingCommit=value.text;pendingReading=Safe()?raw:L"";Cancel();return true;
    }
};

class EnhancementEngine {
public:
    EnhancementEngine(const std::filesystem::path& lexicon,rime_api_t* api,
                      const std::filesystem::path& userRoot):root_(userRoot){ready_=engine_.Load(lexicon,api)&&engine_.UsingRime();}
    bool Ready()const{return ready_;}
    void Refresh(EnhancementSession& session,const std::wstring& raw,bool wholeInput,const std::vector<Candidate>& nativePrefixes={}){
        if(!ready_||!wholeInput||raw.empty()||raw.size()>240||Normalize(raw).empty()){
            session.Cancel();return;
        }
        if(session.raw==raw)return;
        session.raw=raw;session.highlighted=0;session.nativePrefixCount=0;
        // Personal rankings are opt-in per input scope; native Rime learning is disabled.
        engine_.SetUserDictionary(session.Safe()?root_/L"user.tsv":std::filesystem::path{});
        engine_.SetPreferences(session.Safe()?root_/L"preferences.tsv":std::filesystem::path{});
        session.candidates=engine_.Query(raw,5);
        if(session.candidates.empty()&&session.Safe()&&Normalize(raw).size()>=8){
            session.candidates=nativePrefixes;
            if(session.candidates.size()>3)session.candidates.resize(3);
            session.nativePrefixCount=session.candidates.size();
        }
        auto hints=session.candidates;
        if(hints.empty())hints=engine_.Hints(raw,5);
        session.ai.Update(raw,hints,session.Safe());
        session.activity.Record("input",raw,session.candidates,L"",L"rime",session.Safe());
    }
private:
    PinyinEngine engine_;
    std::filesystem::path root_;
    bool ready_=false;
};
}
