#pragma once
#include "virion/effects.hpp"
namespace classic_delay_static_fixture {
inline virion::ti2::EffectPresets presets() {
    virion::ti2::EffectPresets p;p.hasRoomClock=true;
    p.roomTempo48k.fill(0x40000);
    for(unsigned i=9;i<26;++i)p.sharedDelayRecords[i]={24,0x400000};
    for(unsigned i=0;i<33;++i) {
        p.roomColorCurve[2*i]=0x200000;p.roomColorCurve[2*i+1]=0x100000;
    }
    return p;
}
inline virion::ti2::FilterTables filters() {
    virion::ti2::FilterTables f;f.hasFullVoiceSaturation=true;
    f.hasParallelMix=f.hasHardVoiceSaturation=f.hasParallelShaper=f.hasSerialDigital=true;
    f.parallelProfile[0]=1;f.hardInputGain.fill(1);f.hardOutputGain.fill(1);
    f.shaperOutputGain.fill(1);f.digitalOutputGain.fill(1);
    f.voiceSaturationBitGain.fill(1);f.voiceSaturationRate.fill(1);
    for(auto& gains:f.softerOutputGain)gains.fill(1);
    f.voiceSaturationRateCompensation[0]=f.voiceSaturationRateCompensation[2]=1;
    f.voiceSaturationRateCompensation[1]=-0x100000;return f;
}
inline std::array<int,33> curve() {
    std::array<int,33> s{};for(unsigned i=0;i<33;++i)s[i]=int(std::int64_t(i)*i*8388607/1024);return s;
}
inline virion::EffectsSettings settings(unsigned mode,bool expanded) {
    virion::EffectsSettings s;s.expanded=expanded;
    s.distortionEnabled=s.chorusEnabled=s.phaserEnabled=s.reverbEnabled=s.filterBankEnabled=false;
    s.characterEnabled=false;s.chorusMix=s.phaserMix=s.reverbMix=0.;
    s.delayMode=std::uint8_t(mode);s.delayType=0;s.delayEnabled=true;
    s.delayMix=95./127.;s.delayFeedback=.95*64./127.;s.delayColor=0.;s.delayModDepthMs=0.;
    return s;
}
}
