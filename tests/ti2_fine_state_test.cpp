#include "virion/engine.hpp"
#include "virion/ti2_classic_fine_state.hpp"
#include "virion/ti2_signal_words.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <limits>
#include <vector>
namespace {
void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
void arithmetic(){
 using namespace virion::ti2;
 const auto initial = classicFineTemplate();
 check(initial.position == 0x7fffff && initial.derivative == 0x7fffff,
       "loader context0x50 fine template has both positive endpoints");
 SignalWordStep service;
 check(advanceSignalWords(SignalWords{0,0,0,0},service)&&service.next==SignalWords{0,-513,0,0}&&service.output==-513,"authored zero-input service sequence");
 SignalWords draw{0x7fffff,1,123,456};int32_t value=7;
 check(drawSignalWord(draw,value)&&value==-0x800000&&draw==SignalWords{-0x800000,1,123,456},"draw wraps instead of saturating");
 draw={-0x800000,-1,123,456};check(drawSignalWord(draw,value)&&value==0x7fffff,"negative full sum word slice");
 draw={0x800000,0,0,0};value=7;check(!drawSignalWord(draw,value)&&value==7&&draw[0]==0x800000,"invalid draw leaves state and output untouched");
 service.next={123,456,789,12};check(!advanceSignalWords(draw,service)&&service.next==SignalWords{123,456,789,12},"invalid service leaves output untouched");

 ClassicFineAdvance out;
 check(advanceClassicFine48k(0,1,out)&&out.position==0&&out.quarter==0&&!out.refreshDerivative,"positive half step floors only at store");
 check(advanceClassicFine48k(0,-1,out)&&out.position==-1&&out.quarter==-1&&!out.refreshDerivative,"negative half step preserves signed floor");
 check(advanceClassicFine48k(0x7fffff,2,out)&&out.position==0x7fffff&&out.refreshDerivative,"positive boundary saturates and requests refresh");
 check(advanceClassicFine48k(-0x800000,-1,out)&&out.position==-0x800000&&out.refreshDerivative,"negative fractional boundary saturates");
 check(advanceClassicFine48k(0x7fffff,1,out)&&!out.refreshDerivative,"fraction below next word does not invent overflow");
 out={123,456,true};check(!advanceClassicFine48k(0x800000,0,out)&&out.position==123&&out.quarter==456&&out.refreshDerivative,"invalid state leaves output untouched");
 int32_t slope=7;
 check(refreshClassicFineDerivative(0,1,slope)&&slope==-32768,"positive derivative refreshes in negative direction");
 check(refreshClassicFineDerivative(0,-1,slope)&&slope==32768,"negative derivative refreshes positive");
 check(refreshClassicFineDerivative(-0x800000,-1,slope)&&slope==16384,"service lower endpoint scale");
 check(refreshClassicFineDerivative(0x7fffff,1,slope)&&slope==-49152,"negative refresh floors full fractional accumulator");
 slope=7;check(!refreshClassicFineDerivative(0x800000,1,slope)&&slope==7,"invalid service leaves output untouched");
 OscillatorTables t;t.hasRawPitch=t.hasClassicPitch=true;t.noteScaleExtended.fill(0x1000);
 for(unsigned i=0;i<12;++i)t.classicCoarseTune[i]=int32_t(i*65536);
 for(unsigned i=0;i<9;++i)t.fineDetuneCurve[i]=int32_t(i*0x80000u);
 RawPitchInputs in;in.allocationWord=0;HighFineGuards g;RawPitchFrame base,low,high;
 check(prepareRawPitch(t,in,base),"authored base");g.fineRaw=32;g.nativeDetune=100.*32/127;
 check(prepareRawFinePitchWithD(t,in,g,0,low)&&low.source[1]==base.source[1]+512,"authored linear table gives sixteen source units per raw fine step");
 check(prepareRawFinePitchWithD(t,in,g,-0x200000,low)&&low.source[1]==base.source[1]+384,"lower quarter changes exact authored interval");
 check(prepareRawFinePitchWithD(t,in,g,0x1fffff,high)&&high.source[1]==base.source[1]+639,"upper quarter retains fractional bound before floor");
 check(low.source[0]==base.source[0]&&high.source[0]==base.source[0],"source1 is independent of fine and D");
 double ratio=9;check(classicFineBasePitchRatio(t,in,g,ratio)&&ratio<1,"static base removes excess legacy cents");
 check(!classicHighFinePitchRatio(t,in,g,ratio),"existing high-fine interface keeps lower branch rejected");
 g.fineRaw=96;g.nativeDetune=100.*96/127;
 check(!prepareHighFine(t,in,g,high)&&prepareRawFinePitchWithD(t,in,g,-0x200000,low),"threshold coefficient retains lower branch");
 g.fineRaw=97;g.nativeDetune=100.*97/127;
 check(prepareHighFine(t,in,g,base)&&prepareRawFinePitchWithD(t,in,g,-0x200000,low)&&prepareRawFinePitchWithD(t,in,g,0x1fffff,high)&&base.source==low.source&&base.source==high.source&&base.attenuation==high.attenuation,"above threshold supplier forces D zero");
 auto rejected=[&](const RawPitchInputs& input,const HighFineGuards& guards,int32_t d){RawPitchFrame untouched;untouched.source={123,456};check(!prepareRawFinePitchWithD(t,input,guards,d,untouched)&&untouched.source==std::array<int32_t,2>{123,456},"unsupported component domain preserves output");};
 rejected(in,g,0x200000);auto bad=g;bad.lanes=2;rejected(in,bad,0);bad=g;bad.rate=44100;rejected(in,bad,0);bad=g;bad.nativeDetune+=.01;rejected(in,bad,0);
 auto offset=in;offset.commonOffset=.01;rejected(offset,g,0);offset=in;offset.sourceOffset[1]=.01;rejected(offset,g,0);
 auto malformed=t;malformed.fineDetuneCurve[1]=std::numeric_limits<int32_t>::min();RawPitchFrame unchanged;unchanged.source={123,456};
 check(!prepareRawFinePitchWithD(malformed,in,g,0,unchanged)&&unchanged.source==std::array<int32_t,2>{123,456},"malformed curve rejects before arithmetic");
 malformed.fineDetuneCurve[0]=std::numeric_limits<int32_t>::max();malformed.fineDetuneCurve[1]=std::numeric_limits<int32_t>::min();
 (void)rawUnisonCoefficient(malformed,0); // widened subtraction is defined even for rejected resource words

}
std::vector<float> render(const virion::ti2::OscillatorTables& t,virion::Patch p,int profile,unsigned block,const virion::ti2::WaveLibrary* waves=nullptr,bool highFine=true){
 using namespace virion;auto e=std::make_unique<Engine>();
 if(waves)check(e->setTI2Waves(*waves),"actual decoded waves bind");
 check(e->setTI2OscillatorTables(t)&&e->setTI2ClassicKeyfollow(true)&&e->setTI2ClassicPitch(true)&&e->setTI2HighFinePitch(highFine),"actual resources/profiles bind");
 if(profile>=0)check(e->setTI2FineBase(profile!=0),"static fine base explicit profile");
 check(e->setPatch(p),"actual-resource patch binds");e->prepare(48000);e->noteOn(57,100);
 std::vector<float> l(8192),r(l.size());allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 for(size_t at=0;at<l.size();){auto n=std::min<size_t>(block,l.size()-at);e->render(l.data()+at,r.data()+at,n);at+=n;}
 allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"static fine base render allocates nothing");return l;
}
void productionWaveFine(const virion::ti2::OscillatorTables& tables,const virion::ti2::WaveLibrary& waves) {
 using namespace virion;
 Patch patch;
 patch.ti2OriginalParameters.present=true;
 patch.ti2OriginalParameters.values[0]=12;
 patch.ti2PitchControls=patch.ti2WavePhase=true;
 patch.ti2FineRaw=107;
 patch.ti2OscInitPhase=43;
 patch.detuneCents=100.*patch.ti2FineRaw/127.;
 patch.oscillator1=patch.oscillator2=Waveform::wavetable;
 patch.oscillator1Semitones=patch.oscillator2Semitones=0.;
 patch.wavetableIds={1,1,0};patch.oscillatorMix=1.;
 patch.amplitude={0.,0.,1.,0.};patch.gain=.025;
 patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
 const auto capture=[&](const Patch& p,std::optional<bool> profile,bool bank,unsigned block,
                        bool settled=true,bool editHeldPhase=false) {
  auto primary=std::make_unique<Engine>();
  check(primary->setTI2OscillatorTables(tables)&&primary->setTI2Waves(waves),"high Fine resources bind");
  if(profile==true)check(primary->setTI2ClassicKeyfollow(true),"explicit control enables key follow");
  if(profile)check(primary->setTI2HighFinePitch(*profile),"high Fine comparison override binds");
  auto worker=bank?primary->prepareVoiceBank(48000,false,false,false):nullptr;
  check(!bank||bool(worker),"high Fine worker prepares");
  auto& engine=bank?*worker:*primary;
  auto initial=p;
  if(editHeldPhase)initial.ti2OscInitPhase=0;
  check(engine.loadSingleProgram(initial),"high Fine fixture loads through program recall");
  if(settled)engine.prepare(48000);
  engine.noteOn(69,100);
  if(editHeldPhase)check(engine.setPatch(p),"changing initial phase preserves the already held note");
  std::array<float,256> left{},right{};
  std::array<Stereo,256> segment{};
  std::vector<double> result(4096);
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  for(unsigned offset=0;offset<result.size()/2;offset+=block) {
   const auto count=std::min<unsigned>(block,result.size()/2-offset);
   if(bank)engine.renderVoiceBank(segment.data(),count);
   else {
    engine.render(left.data(),right.data(),count);
    for(unsigned i=0;i<count;++i)segment[i]={left[i],right[i]};
   }
   for(unsigned i=0;i<count;++i) {
    result[2*(offset+i)]=segment[i].left;
    result[2*(offset+i)+1]=segment[i].right;
   }
  }
  allocation_probe::trackAllocations=false;
  check(!allocation_probe::allocations,"ordinary high Fine adds no realtime allocations");
  return result;
 };
 for(bool bank:{false,true}) {
  const auto automatic=capture(patch,std::nullopt,bank,37);
  check(automatic!=capture(patch,false,bank,256),"ordinary playback uses the recovered D-bypass increment");
  check(automatic==capture(patch,true,bank,256),"ordinary path matches the verified comparison profile");
  auto rounded=patch;rounded.detuneCents=float(patch.detuneCents);
  check(automatic==capture(rounded,std::nullopt,bank,256),"host float roundoff does not disable recovered Fine");
  auto low=patch;low.ti2FineRaw=89;low.detuneCents=100.*low.ti2FineRaw/127.;
  auto manual=patch;manual.detuneCents+=.01;
  auto free=patch;free.ti2OscInitPhase=0;
  auto portable=patch;portable.ti2OriginalParameters.present=false;
  auto grain=patch;grain.ti2GrainMode[1]=5;
  auto fm=patch;fm.ti2WaveFmAmount=7;
  auto layered=patch;layered.unison=UnisonCount::two;
  auto phaseRoute=patch;phaseRoute.tiModulation.enabled=true;phaseRoute.tiModulation.lfos[0].destination=88;
  auto crossSync=patch;crossSync.oscillator1=Waveform::saw;
  crossSync.ti2HyperSaw[0]=crossSync.oscillatorSync=true;
  for(const auto* excluded:{&low,&manual,&free,&portable,&grain,&fm,&layered,&phaseRoute,&crossSync})
   check(capture(*excluded,std::nullopt,bank,37)==capture(*excluded,false,bank,256),
         "drifting, overridden and unsupported sources retain their previous pitch path");
  auto withPWM=patch;withPWM.ti2WavePWM[0]=true;withPWM.oscillatorSync=true;
  const auto pwmSync=capture(withPWM,std::nullopt,bank,37);
  check(pwmSync!=capture(withPWM,false,bank,256),"stored Sync with no receiver does not block high Fine");
  withPWM.oscillatorSync=false;
  check(pwmSync==capture(withPWM,std::nullopt,bank,256),"plain OSC2 with a Wave PWM partner has no hard sync");
  check(capture(patch,std::nullopt,bank,37,false)==capture(patch,false,bank,256,false),
        "an immediate note after program selection preserves the live fine ramp");
  check(capture(patch,std::nullopt,bank,37,true,true)==capture(patch,false,bank,256,true,true),
        "editing fixed phase cannot promote a note allocated under free phase");
 }
}
void actualResources(const char* path,const char* wavePath){
 using namespace virion;auto t=std::make_unique<ti2::OscillatorTables>();std::ifstream f(path);check(ti2::loadOscillatorTables(f,*t)&&t->hasRawPitch,"actual raw tables load");
 Patch p;p.oscillator1=p.oscillator2=Waveform::sine;p.oscillatorMix=1;p.ti2PitchControls=true;p.ti2FineRaw=32;p.detuneCents=100.*32/127;p.ti2OscInitPhase=1;p.amplitude={0,0,1,0};p.filter1Mode=p.filter2Mode=FilterMode::bypass;
 const auto off=render(*t,p,0,256);check(off==render(*t,p,-1,256),"new profile defaults OFF");const auto on=render(*t,p,1,256);check(on!=off,"nonlinear static base reaches actual audio");check(on==render(*t,p,1,37)&&on==render(*t,p,1,1),"actual resource audio partitions exactly");
 check(on==render(*t,p,1,256,nullptr,false),"static fine does not depend on the separate high-fine option");
 for(unsigned variant=0;variant<7;++variant){auto q=p;if(variant==0)q.oscillatorMix=0;if(variant==1){q.ti2FineRaw=0;q.detuneCents=0;}if(variant==2)q.unison=UnisonCount::four;if(variant==3){q.fmMode=FmMode::linear;q.fmAmount=1;}if(variant==4)q.oscillatorSync=true;if(variant==5)q.detuneCents+=.01;if(variant==6)q.oscillator2Semitones=1;check(render(*t,q,0,256)==render(*t,q,1,256),"opposite source or unsupported instance is an audio null");}
 if(wavePath){
  auto library=std::make_unique<ti2::WaveLibrary>();std::ifstream stream(wavePath);check(ti2::loadWaveLibrary(stream,*library)&&library->has(1),"actual wave library loads");
  productionWaveFine(*t,*library);
  for(unsigned mode:{0u,5u,7u}){auto q=p;q.oscillator2=Waveform::wavetable;q.ti2WavePhase=true;q.wavetableIds[1]=1;q.ti2GrainMode[1]=uint8_t(mode);
   const auto raw=render(*t,q,0,256,library.get()),corrected=render(*t,q,1,256,library.get());
   check(raw!=corrected,"prepared advanced static fine reaches audio");check(corrected==render(*t,q,1,37,library.get()),"prepared advanced fine partitions exactly");
   q.detuneCents+=.01;check(render(*t,q,0,256,library.get())==render(*t,q,1,256,library.get()),"advanced native-detune edit retains fallback");
  }
 }
 auto e=std::make_unique<Engine>();check(!e->setTI2FineBase(true),"missing prerequisites reject enable");check(e->setTI2OscillatorTables(*t)&&e->setTI2ClassicKeyfollow(true),"lifecycle resources");check(!e->setTI2FineBase(true),"classic pitch is a required prerequisite");check(e->setTI2ClassicPitch(true)&&e->setTI2FineBase(true),"explicit profile enables after prerequisites");check(!e->setTI2ClassicPitch(false)&&!e->setTI2ClassicKeyfollow(false),"enabled profile retains prerequisites");
 auto missingRaw=*t;missingRaw.hasRawPitch=false;check(!e->setTI2OscillatorTables(missingRaw),"enabled profile rejects raw-resource removal");
 bool rateRejected=false;try{e->prepare(44100);}catch(const std::invalid_argument&){rateRejected=true;}check(rateRejected,"enabled raw-resource profile rejects unsupported sample rate");
 check(e->setPatch(p),"lifecycle patch");e->prepare(48000);e->noteOn(57,100);check(!e->setTI2FineBase(false),"active voices reject profile changes");e->panic();check(e->setTI2FineBase(false)&&e->setTI2ClassicPitch(false)&&e->setTI2ClassicKeyfollow(false),"stopped lifecycle clears in dependency order");
}
}
int main(int argc,char**argv){check(argc>=1&&argc<=3,"optional oscillator tables and decoded waves");arithmetic();if(argc>=2)actualResources(argv[1],argc==3?argv[2]:nullptr);std::cout<<"fine-state/base component checks passed"<<(argc>=2?" with actual-resource audio/lifecycle/allocation checks":"")<<'\n';}
