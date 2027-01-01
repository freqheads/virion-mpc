// Exact preservation across removal of the unreachable generic distortion
// transfer. Synthetic tables exercise routing, not original TI2 fidelity.
#define VIRION_EFFECTS_TEST_COUNTERS 1
#include <virion/effects.hpp>
#include <ti2_distortion_common_fixture.hpp>
#include <ti2_distortion_rate_fixture.hpp>
#include <ti2_distortion_legacy_rate_fixture.hpp>
#include <ti2_distortion_legacy_common_fixture.hpp>
#include <ti2_distortion_primary_fixture.hpp>
#include <ti2_distortion_wave_fixture.hpp>
#include <ti2_distortion_spice_fixture.hpp>
#include <cstdio>
#include <cstdlib>
#include <random>

template<class T>static void emit(const T& value) {
    if(std::fwrite(&value,sizeof(value),1,stdout)!=1)std::abort();
}
static void require(bool value){if(!value)std::abort();}
int main() {
    using namespace virion;
    std::mt19937 random(150117);unsigned cases=0;
    const auto primary=distortion_native_fixture::primaryTables();
    const auto common=distortion_native_fixture::commonTables();
    const auto modern=distortion_native_fixture::modernTables();
    const auto legacy=distortion_native_fixture::legacyRateTables();
    const auto legacyCommon=distortion_native_fixture::legacyCommonTables();
    const auto spice=distortion_native_fixture::spiceTables();
    const auto atlas=distortion_native_fixture::waveAtlas();
    for(double rate:{8000.,44100.,48000.,96000.,192000.})
    for(bool expanded:{false,true})for(bool imported:{false,true})
    for(bool research:{false,true})for(bool resources:{false,true})
    for(bool enabled:{false,true})for(unsigned selector=0;selector<=25;++selector) {
        Effects effect;effect.prepare(rate);effect.setTI2ResearchModels(research);
        if(resources) {
            require(effect.setTI2PrimaryDistortionTables(&primary));
            require(effect.setTI2CommonDistortionTables(&common));
            require(effect.setTI2ModernReducerTables(&modern));
            require(effect.setTI2LegacyReducerTables(&legacy));
            require(effect.setTI2LegacyCommonDistortionTables(&legacyCommon));
            require(effect.setTI2SpiceDistortionTables(&spice));
            require(effect.setTI2WaveShaperTables(atlas));
        }
        EffectsSettings settings;settings.expanded=expanded;
        settings.characterEnabled=false;settings.distortionEnabled=enabled;
        settings.distortionType=std::uint8_t(selector);settings.distortionMix=.6;
        settings.drive=3.;settings.distortionTreble=.3;settings.distortionHighCutHz=4000.;
        settings.ti2DistortionQualityValid=true;settings.ti2DistortionQualityRaw=64;
        effect.setSettings(settings,120.,true,imported);
        for(unsigned frame=0;frame<257;++frame) {
            if(frame==49||frame==113||frame==177) {
                settings.distortionMix=frame==49?0.:frame==113?1.:.25;
                settings.drive=1.+19.*double(random()%128)/127.;
                effect.setSettings(settings,120.,false,imported);
            }
            if(frame==73) {
                std::array<double,128> matrix{};matrix[95]=.125;matrix[127]=-.125;
                effect.setTIMatrixModulation(matrix);
            }
            if(frame==193)effect.reset();
            Stereo input{double(int(random()&0xffffff)-8388608)/4194304.,
                         double(int(random()&0xffffff)-8388608)/4194304.};
            if(frame>=241)input={};
            const auto output=effect.process(input);
            require(std::isfinite(output.left)&&std::isfinite(output.right));emit(output);
        }
        emit(effect.wetWorkCounts());++cases;
    }
    require(cases==4160);emit(cases);
}
