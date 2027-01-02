#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include "allocation_probe.hpp"
#include <iostream>
#include <set>

void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
std::string folded(std::string value){for(char& c:value)if(c>='A' && c<='Z')c+=char('a'-'A');return value;}
int main(int argc,char** argv){
    check(argc==2,"pass --grouped, --sorted, --legacy or --invalid");
    if(std::string_view(argv[1])=="--invalid"){
        auto* effect=createVirionEffect(nullptr);
        check(!effect,"malformed host projection is refused");
        std::cout<<"PASS: invalid host projection refused\n";return 0;
    }
    const bool sorted=std::string_view(argv[1])=="--sorted";
    const bool grouped=std::string_view(argv[1])=="--grouped";
    const bool reordered=sorted || grouped;
    check(reordered || std::string_view(argv[1])=="--legacy","known mode");
    auto plugin=std::make_unique<Virion>(true,false);
    check(plugin->sortedHostParameters()==sorted,"profile selects actual sorted host interface");
    check(plugin->groupedHostParameters()==grouped,"profile selects prefix groups");
    AEffect effect{};effect.object=plugin.get();effect.numParams=plugin->publishedParameterCount();
    effect.dispatcher=&virionDispatcher;effect.setParameter=&virionSetParameter;effect.getParameter=&virionGetParameter;
    std::ifstream projection(mpc::contentPath("virion-mpc-parameters.profile"));
    std::string profileVersion;
    if(reordered) {
        int internal=0,advertised=0;
        check(bool(projection>>profileVersion>>internal>>advertised) && internal==kParamCount &&
              advertised==effect.numParams,"the grouped declaration matches the host interface");
    }
    const std::array<std::string_view,16> groups{{"Main","Osc 1","Osc 2","Osc 3","Osc Mix","Filters","Envelopes","LFO 1","LFO 2","LFO 3","Modulation","Arpeggiator","Effects","Settings","Presets","Editor"}};
    std::array<float,kEditableParameters.size()> original{};
    for(size_t i=0;i<original.size();++i)original[i]=plugin->getNormalised(kEditableParameters[i]);
    std::set<std::string> names;
    int lastGroup=-1,bound=0;std::string lastName;
    for(int host=0;host<effect.numParams;++host){
        const int canonical=plugin->canonicalHostParameter(host);
        int listed=-1;
        if(reordered)check(bool(projection>>listed),"physical slot has a declaration");
        if(canonical<0) {
            if(reordered) {
                const bool legacyInsert=std::find(kRetainedInsertBypassParameters.begin(),
                    kRetainedInsertBypassParameters.end(),listed)!=kRetainedInsertBypassParameters.end();
                check(legacyInsert || (profileVersion=="VIRION_MPC_PARAMETERS_4" && listed==-1),
                      "only explicit vacant grouped slots or retained inserts have no host binding");
            }
            continue;
        }
        ++bound;
        if(reordered || effect.numParams<kParamCount)check(plugin->hostParameter(canonical)==host,"projected host/canonical mappings are bijective");
        if(grouped)check(!isRetiredLegacyModulationParameter(canonical) && !isHostHiddenParameter(canonical),
                         "grouped profile omits retired routes and internal controls");
        check(effect.getParameter(&effect,host)==plugin->hostParameterValue(canonical),"numeric slots read their intended canonical value");
        check(bool(effect.dispatcher(&effect,effCanBeAutomated,host,0,nullptr,0))==plugin->param(canonical).automatable,"automation eligibility is preserved");
        char name[32]{};VstParameterProperties props{};
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        effect.dispatcher(&effect,effGetParamName,host,0,name,0);
        const auto result=effect.dispatcher(&effect,effGetParameterProperties,host,0,&props,0);
        allocation_probe::trackAllocations=false;
        check(result==1 && !allocation_probe::allocations,"actual host-name/property queries allocate nothing");
        check(effect.dispatcher(&effect,effGetParameterProperties,host,0,nullptr,0)==0,"null property pointers rejected");
        if(sorted){
            check(std::string_view(name)==plugin->orderedHostParameterName(host),"VST name comes from the actual sorted numeric slot");
            check(std::string_view(props.label)==name,"both name interfaces agree");
            check(names.insert(folded(name)).second,"visible host labels are unique");
            const std::string_view view(name);const auto separator=view.find(" / ");
            check(separator!=std::string_view::npos,"visible section prefix exists");
            const auto found=std::find(groups.begin(),groups.end(),view.substr(0,separator));
            check(found!=groups.end(),"known musical section");
            const int group=int(found-groups.begin());
            check(group>=lastGroup,"actual numeric indices are section ordered");
            if(group==lastGroup)check(lastName<=folded(name),"actual numeric indices are alphabetized inside their section");
            lastGroup=group;lastName=folded(name);
            check(!(props.flags&(kVstParameterSupportsDisplayIndex|kVstParameterSupportsDisplayCategory)),"sorting does not rely on ignored VST display hints");
            if(host<24)std::cout<<"ORDER\t"<<host<<'\t'<<name<<'\t'<<canonical<<'\n';
        }
    }
    for(size_t i=0;i<original.size();++i)check(original[i]==plugin->getNormalised(kEditableParameters[i]),"picker queries do not edit sound values");
    if(sorted)check(bound==effect.numParams,"sorted presentation has no vacant slots");
    if(sorted)check(plugin->canonicalHostParameter(0)!=0,"parameter enumeration was genuinely reordered");
    if(grouped){
        check(plugin->canonicalHostParameter(0)==0,"MPC initialization still addresses Patch at slot zero");
        constexpr std::array<std::pair<std::string_view,std::string_view>,6> examples{{
            {"classic0.shape","Osc 1 Classic Shape"},{"amplitude.attack","Env Amp Attack"},
            {"cutoffHz","Filter 1 Cutoff"},{"lfo0.rateHz","LFO 1 Rate Hz"},
            {"arpeggiator.mode","Arp mode"},{"effects.delayMix","FX Delay Mix"}
        }};
        int previousHost=0;
        for(const auto& [id,expected]:examples){
            int canonical=0;
            while(canonical<kParamCount && plugin->param(canonical).id!=id)++canonical;
            check(canonical<kParamCount,"representative control exists");
            const int host=plugin->hostParameter(canonical);
            check(host>previousHost,"representative controls follow prefix group order");
            previousHost=host;
            char name[32]{}; VstParameterProperties properties{};
            effect.dispatcher(&effect,effGetParamName,host,0,name,0);
            effect.dispatcher(&effect,effGetParameterProperties,host,0,&properties,0);
            check(name==expected && properties.label==expected,"both host interfaces expose the requested prefix");
        }
    }
    for(int slot=0;slot<3;++slot){
        const int host=plugin->hostParameter(virion_ti_soft::knob(slot));check(host>=0,"every live Soft Knob is published");
        const std::string expected=(sorted?"Main / ":"")+std::string(virion_ti_soft::hostNames[size_t(slot)]);
        char name[64]{};effect.dispatcher(&effect,effGetParamName,host,0,name,0);check(name==expected,"explicit Soft Knob name");
        check(plugin->setSoftKnobNameText(kSoftKnobNameEditors[size_t(slot)],"My Patch Name")==1,"custom name commit");
        effect.dispatcher(&effect,effGetParamName,host,0,name,0);check(name==expected,"patch name cannot obscure picker identity");
        effect.dispatcher(&effect,effGetParamDisplay,plugin->hostParameter(virion_ti_soft::caption(slot)),0,name,0);check(std::string_view(name)=="My Patch Name","screen retains custom caption");
        plugin->setProgram((slot+1)%plugin->presetCount());
        effect.dispatcher(&effect,effGetParamName,host,0,name,0);check(name==expected,"preset change leaves picker identity stable");
    }
    check(plugin->hostParameter(1)<0,"retired Brightness macro remains unpublished");
    for(int canonical:{0,kFilterBaseCutoffParameters[0]}){
        const int host=plugin->hostParameter(canonical);check(host>=0,"probe is published");
        effect.setParameter(&effect,host,.25f);check(effect.getParameter(&effect,host)==plugin->getNormalised(canonical),"reordered write reaches its intended sound parameter");
    }
    VstParameterProperties invalid{};
    check(effect.dispatcher(&effect,effGetParameterProperties,-1,0,&invalid,0)==0 && effect.dispatcher(&effect,effGetParameterProperties,effect.numParams,0,&invalid,0)==0,"invalid indices rejected");
    std::cout<<"PASS: "<<(grouped?"prefix-grouped":sorted?"physically sorted":"legacy")<<" host interface, "<<bound
             <<" entries, explicit Soft Knobs and correct read/write bindings\n";
}
