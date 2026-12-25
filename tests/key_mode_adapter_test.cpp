#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include <cstdlib>
#include <iostream>
#include <memory>
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
std::vector<uint8_t> state(const Virion& plugin,bool includeMode) {
    std::vector<uint8_t> bytes{'M','P','C','P'};
    const auto u32=[&](uint32_t v){for(unsigned shift=0;shift<32;shift+=8)bytes.push_back(uint8_t(v>>shift));};
    const auto f32=[&](float v){uint32_t b;std::memcpy(&b,&v,4);u32(b);};
    u32(2);u32(includeMode?3:1);
    for(const int index:{kKeyModeIndex,kMonoSwitchIndex,kLastMonoModeIndex}) {
        if(!includeMode&&index!=kLastMonoModeIndex)continue;
        const auto& p=plugin.param(index);bytes.push_back(uint8_t(p.id.size()));bytes.insert(bytes.end(),p.id.begin(),p.id.end());
        // Deliberately contradictory derived switch must never override mode.
        const float value=index==kMonoSwitchIndex?0.f:plugin.get(index);
        f32(value);f32(p.toNormalised(value));
    }
    u32(0);return bytes;
}
int main(){
    auto p=std::make_unique<Virion>();
    int glide=-1;
    for(int index=0;index<kParamCount;++index)
        if(p->param(index).id=="tiModulation.portamento")glide=index;
    check(glide>=0,"Portamento binding is registered");
    p->set(kKeyModeIndex,0);check(!p->getBool(kMonoSwitchIndex),"Poly shows Mono off");
    p->set(kMonoSwitchIndex,1);check(p->getInt(kKeyModeIndex)==1,"Mono switch activates default Mono 1");
    for(int mode=1;mode<=4;++mode){
        p->set(kKeyModeIndex,float(mode));check(p->getBool(kMonoSwitchIndex),"all mono modes show switch on");
        p->set(kMonoSwitchIndex,0);check(p->getInt(kKeyModeIndex)==0,"Mono off selects Poly");
        p->set(kMonoSwitchIndex,1);check(p->getInt(kKeyModeIndex)==mode,"Mono on remembers selected trigger/glide mode");
    }
    p->set(kKeyModeIndex,5);check(!p->getBool(kMonoSwitchIndex),"Hold remains polyphonic");
    p->set(kKeyModeIndex,4);const auto saved=state(*p,true);
    p->set(kKeyModeIndex,0);check(p->internalLoadState(saved.data(),saved.size()),"restore mode state");
    check(p->getInt(kKeyModeIndex)==4&&p->getBool(kMonoSwitchIndex),"canonical mode wins over stale switch on restore");
    p->set(kMonoSwitchIndex,0);p->set(glide,83);const auto off=p->internalSaveState();
    auto restored=std::make_unique<Virion>();check(restored->internalLoadState(off.data(),off.size()),"restore switch-off state");
    check(restored->getInt(glide)==83,"MPC project round trip preserves the saved glide value");
    restored->set(kMonoSwitchIndex,1);check(restored->getInt(kKeyModeIndex)==4,"preferred Mono mode survives save while off");
    const auto old=state(*p,false);restored->set(kKeyModeIndex,3);
    check(restored->internalLoadState(old.data(),old.size())&&restored->getInt(kKeyModeIndex)==0&&!restored->getBool(kMonoSwitchIndex),"older state without key mode restores Poly");
    std::cout<<"PASS: Mono switch, four modes, canonical restore, legacy state, saved preference\n";
}
