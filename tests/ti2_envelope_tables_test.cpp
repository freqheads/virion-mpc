#include "virion/ti2_envelope_tables.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
std::string fixture(){
    std::ostringstream out;out<<"VirionEnvelopeTables 1 33\nattack\n";
    for(int i=0;i<33;++i)out<<128-4*i<<' ';
    out<<"\ndecay\n";for(int i=0;i<33;++i)out<<64-2*i<<' ';
    out<<"\nsustain\n";for(int i=0;i<33;++i)out<<10000*i<<' ';
    return out.str()+"\n";
}
}
int main(){
    using namespace virion::ti2;
    EnvelopeTables tables;std::string error;std::istringstream source(fixture());
    check(loadEnvelopeTables(source,tables,&error)&&error.empty(),"synthetic tables load");
    check(attackCoefficient(tables,4,0x400000)==124 && attackCoefficient(tables,5,0x400000)==123,
        "quarter-index interpolation and identity rate scale");
    check(fallingCoefficient(tables,5,0x3e8000)==-60,"negative coefficient floors after negation");
    check(filterAttackCoefficient(tables,0,0x400000)==0x7fffff &&
        filterAttackCoefficient(tables,5,0x400000)==30,"filter attack uses falling table and immediate-zero endpoint");
    check(filterSustainTarget(0)==256 && filterSustainTarget(4)==264464 &&
        filterSustainTarget(127)==0x7fffff,"filter sustain expands linearly and saturates");
    auto maximum=tables;maximum.attack.fill(0x7fffff);
    check(attackCoefficient(maximum,0,0x4406f7)==0x7fffff,"data-word transfer saturates at faster rate scale");
    check(sustainTarget(tables,0)==256 && sustainTarget(tables,4)==137399,"expanded sustain coordinate and positive target floor");
    auto version2=fixture();version2.replace(0,std::string("VirionEnvelopeTables 1 33").size(),"VirionEnvelopeTables 2 37");
    version2.insert(version2.find("sustain\n"),"0 0 0 0\n");
    EnvelopeTables extended;std::istringstream v2(version2);
    check(loadEnvelopeTables(v2,extended)&&extended.hasSustainSlope,"extended slope resource loads");
    check(sustainSlopeCoefficient(extended,64,0x400000)==0,"center slope holds");
    check(sustainSlopeCoefficient(extended,0,0x400000)==-32 &&
        sustainSlopeCoefficient(extended,127,0x400000)==15,"slope sign, mirroring and scale");
    check(filterAttackCoefficient(tables,0,0x400000)==0x7fffff && filterAttackCoefficient(tables,5,0x400000)==30,"filter attack uses its distinct falling-table conversion");
    check(filterSustainTarget(0)==256 && filterSustainTarget(4)==264464 && filterSustainTarget(127)==0x7fffff,"filter sustain uses linear expansion and full-scale target");
    auto version3=version2;version3.replace(0,std::string("VirionEnvelopeTables 2 37").size(),"VirionEnvelopeTables 3 37");
    version3+="velocityGuard 123\n";std::istringstream v3(version3);EnvelopeTables guarded;
    check(loadEnvelopeTables(v3,guarded)&&guarded.hasVelocityGuard&&guarded.velocityGuard==123&&guarded.hasSustainSlope,"version3 preserves the adjacent velocity lookup word");
    auto badGuard=version3;badGuard.replace(badGuard.find("velocityGuard 123"),17,"velocityGuard 8388608");std::istringstream badV3(badGuard);
    check(!loadEnvelopeTables(badV3,guarded)&&guarded.velocityGuard==123,"out-of-range lookup guards fail atomically");
    const auto saved=tables;
    for(const auto& malformed:{std::string("VirionEnvelopeTables 2 33\n"),fixture()+"junk\n",fixture().substr(0,35)}){
        std::istringstream bad(malformed);check(!loadEnvelopeTables(bad,tables,&error)&&!error.empty(),"malformed resource rejected");
        check(tables.attack==saved.attack&&tables.decay==saved.decay&&tables.sustain==saved.sustain,"failed resource load is atomic");
    }
    auto nonmonotonic=fixture();nonmonotonic.replace(nonmonotonic.find("128 124"),7,"128 129");
    std::istringstream bad(nonmonotonic);check(!loadEnvelopeTables(bad,tables),"nonmonotonic control data rejected");
    std::cout<<"PASS: private envelope resource parsing, integer interpolation and signed conversion ordering\n";
}
