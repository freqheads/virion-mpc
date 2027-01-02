#include "virion/ti2_live_controls.hpp"
#include "virion/ti2_envelope_parameters.hpp"
#include "virion/ti2_phaser_parameters.hpp"
#include "virion/ti2_equalizer_parameters.hpp"
#include "virion/ti2_pitch_parameters.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
namespace lc=virion::ti2::live_controls;
double plain(const virion::Patch& p,std::string_view id){
 for(unsigned row=0;row<6;++row) {
  const auto prefix="tiModulation.slot"+std::to_string(row)+".";
  const auto& slot=p.tiModulation.slots[row];
  if(id==prefix+"source")return slot.source;
  for(unsigned leg=0;leg<3;++leg) {
   if(id==prefix+"destination"+std::to_string(leg))return slot.destinations[leg];
   if(id==prefix+"amount"+std::to_string(leg))return slot.amounts[leg];
  }
 }
 constexpr std::string_view distortionIds[]{"effects.drive","effects.distortionMix","effects.distortionTreble",
     "effects.distortionHighCutHz","effects.distortionTone","effects.distortionQuality","effects.distortionType"};
 constexpr std::string_view distortionRawIds[]{"effects.ti2DistortionDriveRaw","effects.ti2DistortionMixRaw",
     "effects.ti2DistortionTrebleRaw","effects.ti2DistortionHighCutRaw","effects.ti2DistortionToneRaw","effects.ti2DistortionQualityRaw"};
 for(unsigned axis=0;axis<7;++axis)if(id==distortionIds[axis] || (axis<6 && id==distortionRawIds[axis]))
  return virion::ti2::distortion_parameters::parameter(p,virion::ti2::distortion_parameters::Axis(axis));
 constexpr std::string_view pitchIds[]{"oscillator1Semitones","oscillator2Semitones","detuneCents",
     "ti2TransposeRaw","unisonDetuneCents","pan","unisonStereoSpread","oscillator3Semitones"};
 for(unsigned axis=0;axis<8;++axis)if(id==pitchIds[axis])
  return virion::ti2::pitch_parameters::parameter(p,virion::ti2::pitch_parameters::Axis(axis));
 if(id=="effects.characterType")return p.effects.characterType;
 if(id=="effects.characterAmount"||id=="effects.ti2CharacterAmountRaw")return virion::ti2::character::parameter(p.effects,0);
 if(id=="effects.characterTuneHz"||id=="effects.ti2CharacterTuneRaw")return virion::ti2::character::parameter(p.effects,1);
 if(id.substr(0,10)=="effects.eq"||id.substr(0,13)=="effects.ti2Eq") {
  const auto* binding=lc::parameterBinding(id);
  if(binding)for(unsigned axis=0;axis<7;++axis)
   if(virion::ti2::equalizer::parameterOrdinals[axis]==binding->ordinal)return virion::ti2::equalizer::parameter(p,axis);
 }
 if(id.substr(0,14)=="effects.phaser") {
  const auto* binding=lc::parameterBinding(id);
  if(binding)for(unsigned axis=0;axis<7;++axis)
   if(virion::ti2_phaser::parameterOrdinals[axis]==binding->ordinal)return virion::ti2_phaser::parameter(p.effects,axis);
 }
 if(id=="amplitudeVelocityAmount")return virion::ti2::amplitudeVelocityParameter(p);
 constexpr const char* stages[]{"attack","decay","sustain","release"};
 constexpr unsigned offsets[]{0,1,2,4};
 for(unsigned i=0;i<4;++i) {
  if(id==std::string("amplitude.")+stages[i])return virion::ti2::envelopeParameter(p,true,offsets[i]);
  if(id==std::string("filterEnvelope.")+stages[i])return virion::ti2::envelopeParameter(p,false,offsets[i]);
 }
 if(id=="ti2Amplitude0")return double(p.ti2AmplitudeControls[0]);
 if(id=="ti2Amplitude1")return double(p.ti2AmplitudeControls[1]);
 if(id=="ti2Amplitude2")return double(p.ti2AmplitudeControls[2]);
 if(id=="ti2Amplitude3")return double(p.ti2AmplitudeControls[3]);
 if(id=="ti2Amplitude4")return double(p.ti2AmplitudeControls[4]);
 if(id=="ti2FilterEnvelope0")return double(p.ti2FilterEnvelopeControls[0]);
 if(id=="ti2FilterEnvelope1")return double(p.ti2FilterEnvelopeControls[1]);
 if(id=="ti2FilterEnvelope2")return double(p.ti2FilterEnvelopeControls[2]);
 if(id=="ti2FilterEnvelope4")return double(p.ti2FilterEnvelopeControls[4]);
 if(id=="filterEnvelopeSlope")return double(p.filterEnvelopeSlope);
 if(id=="modEnvelope0.slope")return double(p.modulationEnvelopeSlopes[0]);
 if(id=="modEnvelope1.slope")return double(p.modulationEnvelopeSlopes[1]);
 if(id=="ti2PanRaw")return double(p.ti2PanRaw);
 if(id=="ti2UnisonSpreadRaw")return double(p.ti2UnisonSpreadRaw);
 if(id=="ti2TransposeRaw")return double(p.ti2TransposeRaw);
 if(id=="ti2FineRaw")return double(p.ti2FineRaw);
 if(id=="ti2UnisonDetuneRaw")return double(p.ti2UnisonDetuneRaw);
 if(id=="ti2OscInitPhase")return double(p.ti2OscInitPhase);
 if(id=="ti2CoarseRaw0")return double(p.ti2CoarseRaw[0]);
 if(id=="ti2CoarseRaw1")return double(p.ti2CoarseRaw[1]);
 if(id=="ti2KeyfollowRaw0")return double(p.ti2KeyfollowRaw[0]);
 if(id=="ti2KeyfollowRaw1")return double(p.ti2KeyfollowRaw[1]);
 if(id=="ti2AmplitudeVelocityDepth")return double(p.ti2AmplitudeVelocityDepth);
 if(id=="ti2WaveFmAmount")return double(p.ti2WaveFmAmount);
 if(id=="tiModulation.noiseColor")return double(p.tiModulation.noiseColor);
 if(id=="tiModulation.punch")return double(p.tiModulation.punch);
 if(id=="tiModulation.bendUp")return double(p.tiModulation.bendUp);
 if(id=="tiModulation.bendDown")return double(p.tiModulation.bendDown);
 if(id=="tiModulation.portamento")return double(p.tiModulation.portamento);
 if(id=="tiModulation.lfo0.envelope")return double(p.tiModulation.lfos[0].envelope);
 if(id=="tiModulation.lfo0.mono")return double(p.tiModulation.lfos[0].mono);
 if(id=="tiModulation.lfo0.contour")return double(p.tiModulation.lfos[0].contour);
 if(id=="tiModulation.lfo0.keyFollow")return double(p.tiModulation.lfos[0].keyFollow);
 if(id=="tiModulation.lfo0.trigger")return double(p.tiModulation.lfos[0].trigger);
 if(id=="tiModulation.lfo0.destination")return double(p.tiModulation.lfos[0].destination);
 if(id=="tiModulation.lfo0.amount")return double(p.tiModulation.lfos[0].amount);
 if(id=="tiModulation.lfo1.envelope")return double(p.tiModulation.lfos[1].envelope);
 if(id=="tiModulation.lfo1.mono")return double(p.tiModulation.lfos[1].mono);
 if(id=="tiModulation.lfo1.contour")return double(p.tiModulation.lfos[1].contour);
 if(id=="tiModulation.lfo1.keyFollow")return double(p.tiModulation.lfos[1].keyFollow);
 if(id=="tiModulation.lfo1.trigger")return double(p.tiModulation.lfos[1].trigger);
 if(id=="tiModulation.lfo1.destination")return double(p.tiModulation.lfos[1].destination);
 if(id=="tiModulation.lfo1.amount")return double(p.tiModulation.lfos[1].amount);
 if(id=="tiModulation.lfo2.mono")return double(p.tiModulation.lfos[2].mono);
 if(id=="tiModulation.lfo2.keyFollow")return double(p.tiModulation.lfos[2].keyFollow);
 if(id=="tiModulation.lfo2.destination")return double(p.tiModulation.lfos[2].destination);
 if(id=="tiModulation.lfo2.amount")return double(p.tiModulation.lfos[2].amount);
 if(id=="tiModulation.lfo2.fade")return double(p.tiModulation.lfos[2].fade);
 if(id=="tiModulation.unisonLfoPhase")return double(p.tiModulation.unisonLfoPhase);
 if(id=="effects.delayType")return p.effects.delayType;
 if(id=="effects.tapeRatio")return p.effects.tapeRatio;
 if(id=="effects.tapeLeftClock")return p.effects.tapeLeftClock;
 if(id=="effects.tapeRightClock")return p.effects.tapeRightClock;
 if(id=="effects.ti2PhaserFrequencyRaw")return double(p.effects.ti2PhaserFrequencyRaw);
 if(id=="effects.ti2PhaserDepthRaw")return double(p.effects.ti2PhaserDepthRaw);
 if(id=="effects.ti2PhaserSpreadRaw")return double(p.effects.ti2PhaserSpreadRaw);
 if(id=="effects.ti2PhaserRateRaw")return double(p.effects.ti2PhaserRateRaw);
 if(id=="effects.ti2PhaserMixRaw")return double(p.effects.ti2PhaserMixRaw);
 if(id=="effects.ti2PhaserFeedbackRaw")return double(p.effects.ti2PhaserFeedbackRaw);
 if(id=="effects.ti2PhaserStageRaw")return double(p.effects.ti2PhaserStageRaw);
 if(id=="ti2ControlSmoothMode")return double(p.ti2ControlSmoothMode);
 if(id=="ti2PatchVolumeRaw")return double(p.ti2PatchVolumeRaw);
 std::cerr<<"FAIL test readback has no native parameter binding for "<<id<<"\n";
 std::abort();
}
int main(){
 unsigned checks=0;
 for(const auto& binding:lc::parameterBindings){
  for(int value=binding.minimum;value<=binding.maximum;++value){
   virion::VirusSingle source;source.parameters[0]=12;
   source.parameters[binding.ordinal]=std::uint8_t(value+binding.offset);
   const auto imported=virion::importVirusSingle(source);
   const auto byte=lc::parameterByte(binding,value);
   if(!byte||*byte!=unsigned(value+binding.offset)||plain(imported.patch,binding.id)!=value||imported.source.parameters!=source.parameters){
    std::cerr<<"FAIL stable parameter mapping "<<binding.id<<" value="<<value<<"\n";return 1;
   }
   ++checks;
  }
  if(lc::parameterByte(binding,binding.minimum-1)||lc::parameterByte(binding,binding.maximum+1)||lc::parameterByte(binding,binding.minimum+.5)){
   std::cerr<<"FAIL parameter bounds "<<binding.id<<"\n";return 1;
  }
 }
 std::cout<<"PASS stable native parameter inverses="<<checks<<" unchanged wire512\n";
}
