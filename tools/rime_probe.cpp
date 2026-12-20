// Isolated, headless librime API feasibility probe. No installed user data.
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <chrono>
#include <vector>
#include <string>
#include "rime_api.h"
std::string utf8(const std::wstring& text){
    int size=WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,0);WideCharToMultiByte(CP_UTF8,0,text.data(),static_cast<int>(text.size()),result.data(),size,nullptr,nullptr);return result;
}
std::string quote(const std::string& text){std::string result="\"";for(unsigned char ch:text){if(ch=='"'||ch=='\\')result+='\\';if(ch>=32)result+=static_cast<char>(ch);}return result+'"';}
int wmain(int argc,wchar_t** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    if(argc<2||argc>4){std::cerr<<"usage: rime_probe ABSOLUTE_ISOLATED_ROOT [SCHEMA] [--deploy-only]\n";return 2;}
    std::string schemaId=argc>=3?utf8(argv[2]):"langxian_probe";
    auto root=std::filesystem::absolute(argv[1]);
    auto dll=root/L"bin"/L"rime.dll";
    HMODULE module=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!module){std::cerr<<"load_error="<<GetLastError()<<"\n";return 2;}
    auto getApi=reinterpret_cast<RimeApi*(*)()>(GetProcAddress(module,"rime_get_api"));
    if(!getApi){std::cerr<<"missing_rime_get_api\n";return 2;}
    auto api=getApi();if(!RIME_PROVIDED(api,candidate_list_begin)||!RIME_PROVIDED(api,get_version)){std::cerr<<"api_too_old\n";return 2;}
    auto shared=utf8((root/L"shared").wstring()),user=utf8((root/L"user").wstring()),logs=utf8((root/L"logs").wstring());
    std::filesystem::create_directories(root/L"logs");std::filesystem::create_directories(root/L"user");
    RIME_STRUCT(RimeTraits,traits);
    traits.shared_data_dir=shared.c_str();traits.user_data_dir=user.c_str();
    traits.distribution_name="LangXian isolated probe";traits.distribution_code_name="langxian-probe";traits.distribution_version="0.1";
    traits.app_name="rime.langxian-probe";traits.min_log_level=2;traits.log_dir=logs.c_str();
    api->setup(&traits);
    std::string version=api->get_version();std::cout<<"librime="<<version<<" api_bytes="<<api->data_size<<"\n";
    auto begin=std::chrono::steady_clock::now();api->initialize(&traits);
    if(api->start_maintenance(True))api->join_maintenance_thread();
    auto initMs=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-begin).count();
    if(argc==4&&wcscmp(argv[3],L"--deploy-only")==0){
        if(std::filesystem::is_regular_file(root/L"shared"/L"weasel.yaml")&&
           !api->deploy_config_file("weasel.yaml","config_version")){
            api->finalize();FreeLibrary(module);std::cerr<<"weasel_config_deploy_failed\n";return 1;
        }
        auto session=api->create_session();bool ready=session&&api->select_schema(session,schemaId.c_str());
        if(session)api->destroy_session(session);api->finalize();FreeLibrary(module);
        std::cout<<"deployed="<<ready<<" init_ms="<<initMs<<"\n";return ready?0:1;
    }
    struct Case{const char* input;const char* expected;};
    std::vector<Case> cases={{"wsygdsb",u8"我是一个大帅比"},{"woshiygdsb",u8"我是一个大帅比"},{"bwg",u8"博物馆"},{"jintianqubwg",u8"今天去博物馆"},{"yin",u8"应"},{"nanjin",u8"南京"},{"wxiangqubeijin",u8"我想去北京"},{"langxian",u8"狼筅"}};
    std::string report="{\"version\":"+quote(version)+",\"api_bytes\":"+std::to_string(api->data_size)+",\"init_ms\":"+std::to_string(initMs)+",\"cases\":[";
    unsigned passed=0;
    for(size_t index=0;index<cases.size();++index){
        auto session=api->create_session();bool schema=session&&api->select_schema(session,schemaId.c_str());
        auto start=std::chrono::steady_clock::now();bool eaten=true;
        for(char ch:std::string(cases[index].input))eaten=api->process_key(session,ch,0)&&eaten;
        std::vector<std::string> candidates;
        RimeCandidateListIterator iterator{};
        if(api->candidate_list_begin(session,&iterator)){
            while(candidates.size()<60&&api->candidate_list_next(&iterator))if(iterator.candidate.text)candidates.emplace_back(iterator.candidate.text);
            api->candidate_list_end(&iterator);
        }
        double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        RIME_STRUCT(RimeContext,context);std::string preedit;
        if(api->get_context(session,&context)){if(context.composition.preedit)preedit=context.composition.preedit;api->free_context(&context);}
        bool found=false;int rank=0;for(size_t n=0;n<candidates.size();++n)if(candidates[n]==cases[index].expected){found=true;rank=static_cast<int>(n)+1;}
        if(index==0){
            for(size_t choice=0;choice<6;++choice){
                auto inspect=api->create_session();api->select_schema(inspect,schemaId.c_str());
                for(char ch:std::string(cases[index].input))api->process_key(inspect,ch,0);
                api->highlight_candidate(inspect,choice);
                RIME_STRUCT(RimeContext,view);api->get_context(inspect,&view);
                std::cout<<"coverage "<<choice<<" sel_end="<<view.composition.sel_end<<" length="<<view.composition.length<<" preview="<<(view.commit_text_preview?view.commit_text_preview:"")<<"\n";api->free_context(&view);
                api->select_candidate(inspect,choice);
                RIME_STRUCT(RimeContext,after);api->get_context(inspect,&after);
                std::cout<<"after_select "<<choice<<" preview="<<(after.commit_text_preview?after.commit_text_preview:"")<<" input="<<(api->get_input(inspect)?api->get_input(inspect):"")<<"\n";api->free_context(&after);
                api->destroy_session(inspect);
            }
        }
        passed+=schema&&eaten&&found;
        if(index)report+=',';
        report+="{\"input\":"+quote(cases[index].input)+",\"expected\":"+quote(cases[index].expected)+",\"present\":"+(found?"true":"false")+",\"rank\":"+std::to_string(rank)+",\"ms\":"+std::to_string(elapsed)+",\"preedit\":"+quote(preedit)+",\"candidates\":[";
        for(size_t n=0;n<candidates.size();++n){if(n)report+=',';report+=quote(candidates[n]);}report+="]}";
        std::cout<<cases[index].input<<" schema="<<schema<<" eaten="<<eaten<<" expected_rank="<<rank<<" ms="<<elapsed<<"\n";
        api->destroy_session(session);
    }
    report+="],\"passed\":"+std::to_string(passed)+"}";
    std::ofstream file(root/L"results.json",std::ios::binary);file<<report;file.close();
    api->finalize();FreeLibrary(module);std::cout<<"passed="<<passed<<"/"<<cases.size()<<" init_ms="<<initMs<<"\n";
    return passed==cases.size()?0:1;
}
