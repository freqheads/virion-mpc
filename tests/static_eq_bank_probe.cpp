// Local factory-bank census. Keeps only names, controls, and activation counts.
#define VIRION_EFFECTS_TEST_COUNTERS 1
#include <virion/effects.hpp>
#include <virion/virus_import.hpp>
#include "patch_files.hpp"
#include <iomanip>
#include <iostream>

int main(int argc,char** argv) {
    if(argc!=3)return 2;
    using namespace virion;
    Effects fx;fx.prepare(48000);
    unsigned total=0,affected=0,active=0;
    std::cout<<std::setprecision(17)<<"{\"patches\":[";
    for(unsigned bank=1;bank<=2;++bank) {
        VirusBank input;std::string error;
        if(!cli::bank(argv[bank],input,error)){std::cerr<<error;return 1;}
        unsigned index=0;
        for(const auto& source:input.patches) {
            const auto imported=importVirusSingle(source);
            const auto& s=imported.patch.effects;
            const auto& ti=imported.patch.tiModulation;
            unsigned mask=0;
            for(auto id:ti.softDestinations)mask|=Effects::tiLegacyModuleForSoftDestination(id);
            for(const auto& slot:ti.slots)if(slot.source)
                for(auto id:slot.destinations)mask|=Effects::tiLegacyModuleForMatrixDestination(id);
            for(unsigned i=0;i<2;++i)mask|=Effects::tiLegacyModuleForMatrixDestination(ti.lfos[i].destination);
            const bool assigned=(mask&Effects::tiLegacyModuleForMatrixDestination(117))!=0;
            const bool configured=s.eqEnabled && (std::abs(s.eqLowGainDb)>1e-10 ||
                std::abs(s.eqMidGainDb)>1e-10 || std::abs(s.eqHighGainDb)>1e-10);
            fx.reset();fx.setTILegacyModules(mask);fx.setSettings(s,imported.tempo,true,true);
            const auto before=fx.wetWorkCounts()[unsigned(EffectModule::equalizer)];
            for(unsigned frame=0;frame<64;++frame) {
                const auto out=fx.process({.01*std::sin(frame*.17),.008*std::cos(frame*.13)});
                if(!std::isfinite(out.left)||!std::isfinite(out.right))return 1;
            }
            const bool ran=fx.wetWorkCounts()[unsigned(EffectModule::equalizer)]>before;
            if(ran!=configured){std::cerr<<"EQ execution mismatch for "<<source.name();return 1;}
            if(total)std::cout<<',';
            std::cout<<"{\"id\":\"bank"<<std::setfill('0')<<std::setw(2)<<bank<<"-patch"<<std::setw(3)<<index
                <<"\",\"name\":"<<std::quoted(source.name())
                <<",\"eq_low_db\":"<<s.eqLowGainDb<<",\"eq_mid_db\":"<<s.eqMidGainDb<<",\"eq_high_db\":"<<s.eqHighGainDb
                <<",\"legacy_eq_assignment\":"<<(assigned?"true":"false")
                <<",\"configured_nonflat_eq\":"<<(configured?"true":"false")
                <<",\"previously_skipped_static_eq\":"<<((configured&&!assigned)?"true":"false")
                <<",\"eq_processor_executed\":"<<(ran?"true":"false")<<'}';
            ++total;++index;active+=configured;affected+=configured&&!assigned;
        }
    }
    std::cout<<"],\"total\":"<<total<<",\"active_eq\":"<<active<<",\"previously_skipped_static_eq\":"<<affected<<"}\n";
    return total==256?0:1;
}
