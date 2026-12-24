#include "virion/arpeggiator.hpp"
#include "virion/engine.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <tuple>
#include <vector>

namespace {
void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
using Note=std::tuple<unsigned,bool,int,int>;
std::vector<Note> run(virion::Arpeggiator& arp,unsigned frames) {
    std::vector<Note> notes;
    for(unsigned frame=0;frame<frames;++frame)arp.tick(48000,120,[&](bool on,int note,int velocity){notes.emplace_back(frame,on,note,velocity);});
    return notes;
}
std::vector<int> pitches(const std::vector<Note>& events){std::vector<int> result;for(const auto& e:events)if(std::get<1>(e))result.push_back(std::get<2>(e));return result;}
virion::ArpSettings settings(virion::ArpMode mode){virion::ArpSettings s;s.mode=mode;s.pattern=0;s.userLength=1;return s;}

void verifyTIMatrixArp() {
    using namespace virion;
    Arpeggiator arp;
    const auto trace = [&](unsigned frames, auto update) {
        std::vector<Note> events;
        for (unsigned i=0; i<frames; ++i) {
            update(i);
            arp.tick(48000,120,[&](bool on,int note,int velocity) { events.emplace_back(i,on,note,velocity); });
        }
        return events;
    };
    auto patch = settings(ArpMode::up);
    patch.userLength = 2;
    check(arp.configure(patch,nullptr),"Matrix gate fixture configures");
    arp.noteOn(60,100);
    const auto gateAndSwing = trace(9001,[&](unsigned frame) {
        if (frame==1000) arp.setTIMatrixModulation(-.25,1,0);
    });
    check(gateAndSwing==std::vector<Note>{{0,true,60,100},{3000,false,60,0},
        {6000,true,60,100},{7500,false,60,0},{9000,true,60,100}},
        "Live gate and swing use the original formulas starting at the next unscheduled step");
    check(arp.settings().noteLength==64 && arp.settings().swing==0,
        "Matrix control does not overwrite preset timing");

    arp.reset();
    arp.noteOn(60,100);
    const auto queued = trace(12501,[&](unsigned frame) {
        // The scheduler has already queued the frame 6000 note by frame 5900.
        if (frame==5900) arp.setTIMatrixModulation(-1,0,0);
    });
    check(queued==std::vector<Note>{{0,true,60,100},{3000,false,60,0},
        {6000,true,60,100},{9000,false,60,0},{12000,true,60,100},{12500,false,60,0}},
        "Live note length retains the in-flight release and all queued event timestamps");

    ArpPatternLibrary library;
    library.patterns[1]={{32768,65536,100},{32768,65536,110}};
    library.patterns[2]={{32768,65536,70}};
    library.patterns[3]={{1,1,55}}; // Unplayable after timing quantization.
    arp.reset();
    patch.pattern=1;
    check(arp.configure(patch,&library),"Matrix pattern fixture configures");
    arp.noteOn(60,100);
    const auto patterns = trace(18001,[&](unsigned frame) {
        if (frame==1000) arp.setTIMatrixModulation(0,0,1./63.);
        if (frame==7000) arp.setTIMatrixModulation(0,0,2./63.);
    });
    check(patterns==std::vector<Note>{{0,true,60,100},{3000,false,60,0},
        {6000,true,60,70},{9000,false,60,0},{12000,true,60,100},{15000,false,60,0},
        {18000,true,60,110}},
        "Live pattern selector keeps timing and the cursor, and falls back for an unplayable pattern");
    check(arp.settings().pattern==1 && arp.programSize()==2 && arp.healthy(),
        "Live pattern selection preserves preset state and scheduler health");
}
}
int main(int argc,char** argv){
    using virion::ArpMode;
    for(const auto mode:{ArpMode::up,ArpMode::down,ArpMode::upDown,ArpMode::asPlayed,ArpMode::random,ArpMode::chord,ArpMode::matrix}){
        virion::Arpeggiator arp;check(arp.configure(settings(mode),nullptr),"User arp configures without firmware data");
        arp.noteOn(60,90);arp.noteOn(64,100);arp.noteOn(67,110);
        const auto events=run(arp,24001);const auto notes=pitches(events);
        if(mode==ArpMode::up)check(notes==std::vector<int>({60,64,67,60,64}),"Up order");
        if(mode==ArpMode::down)check(notes==std::vector<int>({67,64,60,67,64}),"Down order");
        if(mode==ArpMode::upDown)check(notes==std::vector<int>({60,64,67,64,60}),"Up/down endpoint handling");
        if(mode==ArpMode::asPlayed)check(notes==std::vector<int>({64,67,60,64,67}),"TI as-played begins on second key");
        if(mode==ArpMode::chord)check(notes.size()==15,"Chord plays held set each step");
        if(mode==ArpMode::random)check(notes.size()==5,"Random emits every step");
        if(mode==ArpMode::matrix)check(notes.empty()&&arp.matrixValue()>0,"Matrix modulates without generated notes");
        if(mode==ArpMode::up){
            check(std::get<0>(events[0])==0&&std::get<0>(events[1])==3000&&std::get<0>(events[2])==6000,"Sample-timed gate and subdivision");
        }
    }
    {
        auto s=settings(ArpMode::upDown);
        s.octaves=3;
        virion::Arpeggiator arp;
        check(arp.configure(s,nullptr,true),"TI imported Up Down configures");
        arp.noteOn(60,100);
        check(pitches(run(arp,42001))==std::vector<int>({60,72,84,84,72,60,60,72}),
              "TI single-key octave sweep repeats both turning pitches");
        arp.reset();
        arp.noteOn(60,100);arp.noteOn(64,100);
        check(pitches(run(arp,42001))==std::vector<int>({60,64,72,76,84,88,84,76}),
              "TI chords reverse without repeating the turning pitch");
        arp.reset();
        check(arp.configure(s,nullptr),"Native Up Down configures");
        arp.noteOn(60,100);
        check(pitches(run(arp,42001))==std::vector<int>({60,72,84,72,60,72,84,72}),
              "Native single-key Up Down retains its existing order");
    }
    virion::Arpeggiator arp;auto s=settings(ArpMode::up);s.octaves=2;
    check(arp.configure(s,nullptr),"Octave config");arp.noteOn(60,90);arp.noteOn(64,90);
    check(pitches(run(arp,18001))==std::vector<int>({60,64,72,76}),"Octave expansion");
    arp.reset();s.octaves=1;s.swing=127;s.userLength=2;check(arp.configure(s,nullptr),"Swing config");arp.noteOn(60,90);
    auto events=run(arp,12001);std::vector<unsigned> starts;
    for(auto e:events)if(std::get<1>(e))starts.push_back(std::get<0>(e));
    check(starts==std::vector<unsigned>({0,9000,12000}),"Swing lengthens then shortens the pair");
    arp.reset();s=settings(ArpMode::up);s.userLength=2;s.steps[1].enabled=false;s.steps[0].velocity=110;
    check(arp.configure(s,nullptr),"Rest config");arp.noteOn(60,90);events=run(arp,12001);
    check(std::get<3>(events.front())==100,"Pattern velocity offsets key velocity");
    check(std::get<0>(events[1])==6000&&std::get<0>(events[2])==12000,"User rest extends preceding event duration and gate share");
    arp.noteOff(60);events=run(arp,1);check(events.empty(),"Last key release preserves the current gate");
    events=run(arp,6000);check(!events.empty()&&!std::get<1>(events[0]),"Released arpeggio ends at its gate without new steps");
    arp.reset();s=settings(ArpMode::up);s.hold=true;check(arp.configure(s,nullptr),"Hold config");
    arp.noteOn(60,100);run(arp,1);arp.noteOff(60);check(!pitches(run(arp,6000)).empty(),"Hold retains released key");
    arp.noteOn(72,100);events=run(arp,6000);check(pitches(events)==std::vector<int>({72}),"New held chord replaces latched keys");
    virion::ArpPatternLibrary library;
    for(std::size_t p=1;p<64;++p)library.patterns[p]={{65536,65536,100}};
    const std::array<unsigned,18> expected{{2,2,3,6,12,24,48,4,9,18,36,4,8,16,32,64,72,96}};
    for(unsigned clock=0;clock<18;++clock){s=settings(ArpMode::up);s.pattern=1;s.clock=static_cast<std::uint8_t>(clock);check(arp.configure(s,&library),"Factory arp compiles");check(arp.programStep(0).duration==expected[clock],"All TI clock divisions and half-even rounding");}
    virion::Engine engine;virion::Patch patch;patch.arpeggiator=settings(ArpMode::up);patch.arpeggiator.pattern=1;
    check(!engine.setPatch(patch)&&engine.patch().arpeggiator.mode==ArpMode::off,"Missing pattern resource rejects patch atomically");
    check(engine.setArpPatterns(&library)&&engine.setPatch(patch),"Factory library attaches outside rendering");
    engine.noteOn(60,100);std::array<float,8192> left{},right{};engine.render(left.data(),right.data(),left.size());
    check(engine.activeVoices()>0,"Arp drives native voices");engine.panic();check(engine.activeVoices()==0,"Panic clears arp and voices");
    if(argc==2){std::ifstream input(argv[1]);std::string error;check(virion::loadArpPatterns(input,library,&error),"User firmware pattern library loads");for(unsigned p=1;p<64;++p){s=settings(ArpMode::up);s.pattern=static_cast<std::uint8_t>(p);check(arp.configure(s,&library),"Every extracted factory pattern compiles");}}
    verifyTIMatrixArp();
    std::cout<<"PASS: arp modes, user patterns/rests, hold, octaves, swing, velocity, 18 clocks, resource checks, native voices and live matrix timing\n";
}
