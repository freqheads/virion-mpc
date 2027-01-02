#include "virion/ti2_matrix_parameters.hpp"
#include "virion/virus_import.hpp"
#include "virion/patch_equal.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>

namespace mp=virion::ti2::matrix_parameters;
void check(bool ok,const char* message) {
    if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
int main() {
    unsigned checks=0;
    for(unsigned row=0;row<6;++row)for(auto field:{mp::Field::source,mp::Field::destination,mp::Field::amount})
        for(unsigned leg=0;leg<(field==mp::Field::source ? 1u : 3u);++leg)
            for(int plain=(field==mp::Field::amount ? -64 : 0);
                plain<=(field==mp::Field::amount ? 63 : field==mp::Field::source ? 39 : 127);++plain) {
                // Fully specified synthetic v12 input, not an original capture.
                virion::VirusSingle single;single.parameters[0]=12;
                const auto original=*mp::ordinal(row,field,leg);
                const auto raw=unsigned(plain+(field==mp::Field::amount ? 64 : 0));
                single.parameters[original]=std::uint8_t(raw);
                const auto imported=virion::importVirusSingle(single);
                const auto& slot=imported.patch.tiModulation.slots[row];
                const int value=field==mp::Field::source ? slot.source : field==mp::Field::destination ?
                    slot.destinations[leg] : slot.amounts[leg];
                check(value==plain,"each coordinate is the inverse of the importer");
                auto edited=imported.patch;auto expected=edited;
                allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
                const bool applied=mp::setParameter(edited,row,field,plain,leg);
                allocation_probe::trackAllocations=false;
                check(applied && !allocation_probe::allocations,"native matrix edits allocate nothing");
                check(virion::samePatch(edited,expected),"an inverse edit preserves the imported Patch and original bytes");
                check(imported.source.parameters==single.parameters,"native editing never changes the caller's input");
                edited.ti2OriginalParameters.values[original]=std::uint8_t(127-raw);
                // An unsupported retained source is intentionally not repaired by bulk projection.
                if(field==mp::Field::source)edited.ti2OriginalParameters.values[original]=std::uint8_t((raw+1)%40);
                mp::synchronizeOriginal(edited);
                check(edited.ti2OriginalParameters.values[original]==raw,"bulk projection repairs stale supported matrix coordinates");
                ++checks;
            }
    virion::Patch absent;
    absent.ti2OriginalParameters.values.fill(37);
    const auto untouched=absent.ti2OriginalParameters.values;
    check(mp::setParameter(absent,0,mp::Field::amount,-24),"an original amount can be edited without source provenance");
    mp::synchronizeOriginal(absent);
    check(!absent.ti2OriginalParameters.present && absent.ti2OriginalParameters.values==untouched,
          "matrix editing never manufactures an original Single");
    virion::VirusSingle unknown;unknown.parameters[0]=12;unknown.parameters[192]=127;
    unknown.parameters[193]=127;unknown.parameters[194]=40;
    auto retained=virion::importVirusSingle(unknown).patch;
    check(retained.tiModulation.slots[0].source==0,"unsupported source has no portable playback route");
    mp::synchronizeOriginal(retained);
    check(retained.ti2OriginalParameters.values[192]==127 && retained.ti2OriginalParameters.values[193]==127,
          "bulk projection preserves the unsupported source and terminal destination byte");
    check(mp::setParameter(retained,0,mp::Field::source,0) && retained.ti2OriginalParameters.values[192]==0,
          "an explicit Off source selection replaces an unsupported original byte");
    const auto before=retained;
    for(auto field:{mp::Field::source,mp::Field::destination,mp::Field::amount}) {
        check(!mp::setParameter(retained,6,field,0) && !mp::setParameter(retained,0,field,0,3),
              "invalid row and leg reject");
        check(!mp::setParameter(retained,0,field,field==mp::Field::amount ? -65 : -1) &&
              !mp::setParameter(retained,0,field,field==mp::Field::amount ? 64 : field==mp::Field::source ? 40 : 128),
              "out-of-domain coordinate rejects");
    }
    check(!mp::setParameter(retained,0,mp::Field(3),0) && virion::samePatch(retained,before),
          "invalid inputs leave the complete Patch unchanged");
    std::cout<<"PASS: "<<checks<<" matrix coordinate inverses, original-byte synchronization, unsupported state and allocation checks\n";
}
