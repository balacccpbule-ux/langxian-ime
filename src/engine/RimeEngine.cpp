#define NOMINMAX
#include <windows.h>
#include "RimeEngine.h"
#include "UserDataRoot.h"
#include "librime/rime_api.h"
#include <mutex>
#include <set>
#include <sstream>
#include <algorithm>
namespace langxian {
namespace {
struct Runtime {std::mutex mutex;HMODULE library=nullptr;RimeApi* api=nullptr;unsigned owners=0;};
Runtime& runtime(){static Runtime* value=new Runtime;return *value;}
bool feed(RimeApi* api,RimeSessionId session,const std::string& input){
    api->clear_composition(session);
    if(RIME_PROVIDED(api,set_input))return api->set_input(session,input.c_str())!=False;
    for(char ch:input)if(!api->process_key(session,ch,0))return false;return true;
}
std::string committed(RimeApi* api,RimeSessionId session){
    RIME_STRUCT(RimeCommit,commit);
    if(api->get_commit(session,&commit)){
        std::string value=commit.text?commit.text:"";api->free_commit(&commit);
        const char* remaining=api->get_input(session);
        return remaining&&*remaining?std::string{}:value;
    }
    return {};
}
}
RimeEngine::RimeEngine(const std::filesystem::path& directory){
    auto binaries=std::filesystem::absolute(directory);
    auto& state=runtime();std::lock_guard<std::mutex> guard(state.mutex);
    if(!state.api){
        auto shared=binaries.parent_path()/L"rime";
        if(!std::filesystem::is_regular_file(shared/L"build"/L"langxian.table.bin"))return;
        auto module=LoadLibraryExW((binaries/L"rime.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!module)return;
        auto getter=reinterpret_cast<RimeApi*(*)()>(GetProcAddress(module,"rime_get_api"));auto api=getter?getter():nullptr;
        if(!RIME_PROVIDED(api,highlight_candidate)||!RIME_PROVIDED(api,set_input)){FreeLibrary(module);return;}
        auto user=UserDataRoot()/L"ipc"/(L"rime-"+std::to_wstring(GetCurrentProcessId()));
        std::error_code error;std::filesystem::create_directories(user/L"logs",error);
        if(error){FreeLibrary(module);return;}
        auto sharedText=ToUtf8(shared.wstring()),userText=ToUtf8(user.wstring()),logText=ToUtf8((user/L"logs").wstring());
        auto prebuilt=ToUtf8((shared/L"build").wstring());
        RIME_STRUCT(RimeTraits,traits);traits.shared_data_dir=sharedText.c_str();traits.user_data_dir=userText.c_str();
        traits.prebuilt_data_dir=prebuilt.c_str();traits.distribution_name="LangXian";traits.distribution_code_name="langxian";
        traits.distribution_version="0.6.0";traits.app_name="rime.langxian";traits.min_log_level=2;traits.log_dir=logText.c_str();
        api->setup(&traits);api->initialize(&traits);state.library=module;state.api=api;
    }
    auto session=state.api->create_session();
    if(session&&!state.api->select_schema(session,"langxian")){state.api->destroy_session(session);session=0;}
    if(session){session_=session;++state.owners;}
    else if(!state.owners){state.api->finalize();FreeLibrary(state.library);state.library=nullptr;state.api=nullptr;}
}
RimeEngine::RimeEngine(rime_api_t* borrowedApi):borrowed_(borrowedApi){
    if(!borrowed_||!borrowed_->create_session||!borrowed_->select_schema||!borrowed_->destroy_session)return;
    session_=borrowed_->create_session();
    if(session_&&!borrowed_->select_schema(session_,"langxian")){borrowed_->destroy_session(session_);session_=0;}
    if(session_&&borrowed_->set_option)borrowed_->set_option(session_,"_no_learning",True);
}
RimeEngine::~RimeEngine(){
    if(!session_)return;
    if(borrowed_){borrowed_->destroy_session(session_);session_=0;return;}
    auto& state=runtime();std::lock_guard<std::mutex> guard(state.mutex);
    state.api->destroy_session(session_);session_=0;
    if(--state.owners==0){state.api->finalize();FreeLibrary(state.library);state.library=nullptr;state.api=nullptr;}
}
std::vector<Candidate> RimeEngine::Query(const std::string& input,size_t limit,const std::function<bool(const std::wstring&)>& knownWord){
    std::vector<Candidate> results;if(!session_||input.empty()||input.size()>240||!limit)return results;
    auto& state=runtime();std::lock_guard<std::mutex> guard(state.mutex);auto api=borrowed_?borrowed_:state.api;
    // Each conversion uses a fresh context. Internal trial
    // selections must not become history for another composition or document.
    struct QuerySession {
        RimeApi* api;RimeSessionId id=0;
        ~QuerySession(){if(id)api->destroy_session(id);}
        bool reset(){if(id)api->destroy_session(id);id=api->create_session();if(!id||!api->select_schema(id,"langxian"))return false;api->set_option(id,"_no_learning",True);return true;}
    } query{api};
    if(!query.reset()||!feed(api,query.id,input))return results;
    RIME_STRUCT(RimeContext,initial);unsigned syllables=0,abbreviated=0;
    if(api->get_context(query.id,&initial)){
        std::istringstream tokens(initial.composition.preedit?initial.composition.preedit:"");std::string token;
        while(tokens>>token){++syllables;if((token.size()==1&&std::string("aeo").find(token[0])==std::string::npos)||token=="zh"||token=="ch"||token=="sh")++abbreviated;}
        api->free_context(&initial);
    }
    RimeCandidateListIterator iterator{};std::vector<std::string> menu;
    if(api->candidate_list_begin(query.id,&iterator)){
        while(menu.size()<96&&api->candidate_list_next(&iterator))menu.emplace_back(iterator.candidate.text?iterator.candidate.text:"");
        api->candidate_list_end(&iterator);
    }
    std::set<std::wstring> seen;
    auto add=[&](const std::string& value,double prior){
        auto text=FromUtf8(value);
        if(text.empty()||text.size()>160||std::any_of(text.begin(),text.end(),[](wchar_t c){return (c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z');}))return;
        if(seen.insert(text).second)results.push_back({std::move(text),prior,L"",syllables,abbreviated});
    };
    bool needsFeed=false;
    for(size_t i=0;i<menu.size()&&results.size()<limit;++i){
        if(needsFeed&&!feed(api,query.id,input))break;
        needsFeed=false;
        api->highlight_candidate(query.id,i);
        RIME_STRUCT(RimeContext,view);bool potential=false;
        if(api->get_context(query.id,&view)){
            const std::string proposed=view.commit_text_preview?view.commit_text_preview:"";
            potential=!proposed.empty()&&std::none_of(proposed.begin(),proposed.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');});
            api->free_context(&view);
        }
        if(!potential)continue;
        if(!api->select_candidate(query.id,i))continue;
        needsFeed=true;
        auto text=FromUtf8(committed(api,query.id));
        // A preview may append a default sentence to an unconsumed suffix.
        // Only an actual complete commit proves this choice covers all input.
        add(ToUtf8(text),.2);
    }
    // Whole dictionary entries need no speculative combinations. Abbreviations
    // and long sentences have too much ambiguity for this small lexical prior.
    if(abbreviated||input.size()>48||(knownWord&&std::any_of(results.begin(),results.end(),[&](const Candidate& item){return knownWord(item.text);})))return results;
    // Explore a bounded two-step choice path, rather than treating the suffix's
    // default preview as a completed candidate. Alternatives must really commit
    // the whole input; the caller filters generated combinations by confidence.
    size_t attempts=0;
    for(size_t prefix=1;abbreviated==0&&input.size()<=48&&prefix<std::min<size_t>(12,menu.size())&&results.size()<limit&&attempts<40;++prefix){
        if(!feed(api,query.id,input)||!api->select_candidate(query.id,prefix))continue;
        auto value=committed(api,query.id);if(!value.empty())continue;
        RimeCandidateListIterator tail{};size_t tailCount=0;
        if(api->candidate_list_begin(query.id,&tail)){
            while(tailCount<4&&api->candidate_list_next(&tail))++tailCount;
            api->candidate_list_end(&tail);
        }
        for(size_t suffix=0;suffix<tailCount&&attempts<40&&results.size()<limit;++suffix){
            ++attempts;
            if(suffix&&(!feed(api,query.id,input)||!api->select_candidate(query.id,prefix)))break;
            if(!api->select_candidate(query.id,suffix))continue;
            add(committed(api,query.id),0);
        }
    }
    return results;
}
}
