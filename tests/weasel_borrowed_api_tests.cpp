#define NOMINMAX
#include "../src/engine/RimeEngine.h"
#include "../src/engine/librime/rime_api.h"
#include <iostream>
static int created=0,destroyed=0,initialized=0,finalized=0,learningBlocked=0;
static RimeSessionId create(){++created;return created;}
static Bool select(RimeSessionId,const char* schema){return std::string(schema)=="langxian";}
static Bool destroy(RimeSessionId){++destroyed;return True;}
static void option(RimeSessionId,const char* name,Bool value){if(std::string(name)=="_no_learning"&&value)++learningBlocked;}
int main(){
  RimeApi api{};api.data_size=sizeof(api)-sizeof(api.data_size);
  api.create_session=create;api.destroy_session=destroy;api.select_schema=select;api.set_option=option;
  api.initialize=[](RimeTraits*){++initialized;};api.finalize=[](){++finalized;};
  {langxian::RimeEngine engine(&api);if(!engine.Available())return 1;}
  const bool ok=created==1&&destroyed==1&&learningBlocked==1&&!initialized&&!finalized;
  std::cout<<"borrowed_api_lifetime="<<ok<<'\n';return ok?0:1;
}
