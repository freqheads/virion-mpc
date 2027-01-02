#include "../DesktopEdits.hpp"
#include "../DesktopPlots.hpp"
#include "../SoftControlRouting.inc"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition,const char* message) { if(!condition)throw std::runtime_error(message); }
}
int main() {
    using namespace virion;
    using namespace virion::desktop;
    const Content content({});
    auto preview=std::make_unique<Engine>(48000.);
    content.prepare(*preview,48000.);
    auto patch=presets::make("init");
    for(const auto kind:{PlotKind::source,PlotKind::filter,PlotKind::lfo,PlotKind::envelope,PlotKind::equalizer}) {
        const unsigned count=kind==PlotKind::source?3:kind==PlotKind::envelope?4:kind==PlotKind::equalizer?1:2;
        for(unsigned index=0;index<count;++index) {
            const auto plot=makePlot(patch,content,*preview,kind,index);
            require(plot.available && !plot.lines.empty(),"Portable previews are present");
            bool varied=false;
            for(const auto& line:plot.lines) for(const auto level:line.levels) {
                require(std::isfinite(level),"Display kernels return finite samples");
                varied=varied || std::abs(level-line.levels.front())>1e-4f;
            }
            if(kind==PlotKind::source || kind==PlotKind::envelope) require(varied,"Active sources and envelopes produce a curve");
        }
    }
    require(!makePlot(patch,content,*preview,PlotKind::source,3).available,"Unknown preview source is rejected");
    patch.oscillator1=Waveform::wavetable;
    patch.wavetableIds[0]=127;
    require(!makePlot(patch,content,*preview,PlotKind::source,0).available,"Missing waveform data never invents a display");
    patch=presets::make("init");
    auto remembered=patch;
    remembered.oscillator1=Waveform::classic;remembered.classicShapes[0]=.73;
    remembered.classicWaveIds[0]=13;remembered.classicWaveBlends[0]=.25;
    sound_actions::selectAlgorithm(remembered,0,2);
    sound_actions::selectAlgorithm(remembered,0,0);
    require(remembered.classicShapes[0]==.73 && remembered.classicWaveIds[0]==13 && remembered.classicWaveBlends[0]==.25,
            "Returning from a wavetable restores retained Classic controls as on MPC");
    remembered.oscillator1=Waveform::triangle;
    require(sound_actions::classicDual(remembered,0)==1./63.,"Legacy Triangle displays its audible spectral index before the first Classic edit");
    remembered.oscillator1=Waveform::sine;
    require(sound_actions::classicDual(remembered,0)==0.,"Legacy Sine displays its audible spectral index before the first Classic edit");
    patch.tiModulation.softDestinations[0]=14;
    require(soft_controls::Context{patch,content}.softSoundTarget(0)==0,"Patch Volume soft target");
    patch.tiModulation.softDestinations[0]=1;
    require(soft_controls::Context{patch,content}.softSoundTarget(0)==-2,"Mod Wheel soft target");
    patch.tiModulation.softDestinations[0]=64;
    require(soft_controls::Context{patch,content}.softSoundTarget(0)==-15,"Aftertouch soft target");
    patch.tiModulation.softDestinations[0]=15;
    require(soft_controls::Context{patch,content}.softSoundTarget(0)==-16,"Channel Volume soft target");
    auto tape=patch;
    tape.tiModulation.enabled=true;
    tape.tiModulation.softDestinations[0]=28;
    tape.ti2OriginalParameters.present=true;
    tape.effects.delaySync=true;
    unsigned tapeMask=0;
    require(applyDesktopEdit(tape,tapeMask,10000+soft_controls::kTISoftDelayTypeIndex,2./3.,content) &&
            tape.ti2OriginalParameters.read(266)==2,"Tape Type edit updates its original parameter");
    require(soft_controls::Context{tape,content}.softSoundTarget(0)==soft_controls::kTISoftSoundTargets[28],
            "stored Classic clock leaves the imported Tape Free Time target available");
    patch.tiModulation.softDestinations[0]=32;
    sound_actions::setClassicShape(patch,0,20.);
    require(soft_controls::Context{patch,content}.softSoundTarget(0)==4341,"Classic spectral selection uses the shared Wave selector");
    sound_actions::setClassicShape(patch,0,80.);
    require(soft_controls::Context{patch,content}.softSoundTarget(0)==20,"Pulse-region Wave Select changes its contextual target");
    unsigned mask=0;
    const auto beforeSecond=patch.oscillator2;
    require(applyDesktopEdit(patch,mask,14351,2./7.,content),"Wavetable selection accepted");
    require(mask==1 && patch.oscillator1==Waveform::wavetable && patch.oscillator2==beforeSecond && !patch.ti2WavePhase,
            "Explicit selection owns only its source native phase mask");
    require(!content.canPlay(patch,mask),"Explicit native mode rejects missing resources");
    require(applyDesktopEdit(patch,mask,14351,0.,content) && mask==0 && patch.oscillator1==Waveform::classic,
            "Returning to Classic clears the per-source native requirement");
    patch=presets::make("init"); mask=0;
    require(applyDesktopEdit(patch,mask,10017,2./99.,content) && patch.oscillator1==Waveform::wavetable,
            "Choosing a table activates the MPC wavetable source workflow");
    require(applyDesktopEdit(patch,mask,14190,.5,content) && mask==1,
            "Interpolation edits opt only the selected wavetable source into native routing");
    sound_actions::selectAlgorithm(patch,1,2);mask=0;
    require(applyDesktopEdit(patch,mask,14185,.5,content) && mask==2,
            "Wavetable FM edits select the oscillator 2 native source path");
    patch=presets::make("init"); mask=0;
    patch.filter1Mode=FilterMode::lowpass12;patch.filterSlopeOverrides=0;
    require(applyDesktopEdit(patch,mask,10167,2./3.,content) && patch.ti2Serial6 && patch.filter1Mode==FilterMode::lowpass24,
            "Serial 6 routing applies the maintained default filter slope and retained serial owner");
    patch=presets::make("init");mask=0;
    patch.modulationMatrix[0].source=ModSource::aftertouch;
    require(applyDesktopEdit(patch,mask,15492,3./39.,content),"Matrix source edit");
    require(applyDesktopEdit(patch,mask,15493,1./127.,content) && usesTIMatrix(patch) && !patch.tiModulation.enabled &&
            patch.modulationMatrix[0].source==ModSource::none,
            "Native patches acquire the same six-slot TI matrix owner as MPC without enabling an imported voice profile");
    require(applyDesktopEdit(patch,mask,15494,96./127.,content),"Matrix amount edit");
    auto baseline=std::make_unique<Engine>(48000.);
    auto routed=std::make_unique<Engine>(48000.);
    require(baseline->setPatch(patch) && routed->setPatch(patch),"Native-authored TI matrix patch is playable");
    baseline->noteOn(60,100);routed->noteOn(60,100);
    std::array<float,8192> left{},right{},peerLeft{},peerRight{};
    baseline->render(left.data(),right.data(),left.size());
    routed->render(peerLeft.data(),peerRight.data(),peerLeft.size());
    routed->midiControllerByte(1,127);
    baseline->render(left.data(),right.data(),left.size());
    routed->render(peerLeft.data(),peerRight.data(),peerLeft.size());
    bool changed=false;
    for(std::size_t frame=0;frame<left.size();++frame) {
        require(std::isfinite(peerLeft[frame]) && std::isfinite(peerRight[frame]),"Matrix audio remains finite");
        changed=changed || std::abs(left[frame]-peerLeft[frame])>1e-4f;
    }
    require(changed,"A desktop-created TI matrix route changes actual Engine audio after its MIDI controller moves");
    patch.arpeggiator.pattern=17;
    require(applyDesktopEdit(patch,mask,10052,.5,content) && patch.arpeggiator.pattern==0,
            "Arp step edits select User without changing the host's other steps");
    for(unsigned destination=0;destination<128;++destination) {
        patch.tiModulation.softDestinations[0]=std::uint8_t(destination);
        const soft_controls::Context context{patch,content};
        const auto target=context.softSoundTarget(0);
        require(target<0 || findParameter(unsigned(10000+target)),"Every available soft target has a canonical desktop sound binding");
        require(context.resolveSoftKnobCaption(context.softAssignment(0)).name!=nullptr,"Every soft assignment has a caption");
    }
    std::cout<<"PASS source/filter/LFO/envelope/EQ previews, resource rejection, all Soft Knob destinations, contextual targets, native mode ownership and arp User editing\n";
}
