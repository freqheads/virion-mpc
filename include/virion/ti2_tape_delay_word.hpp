#pragma once
#include "ti2_classic_delay.hpp"
#include "ti2_distortion_common_word.hpp"
#include "ti2_filterbank_comb.hpp"

namespace virion::ti2::tape_delay {
using Word=std::int32_t;using I=std::int64_t;namespace rt=dsp_lab::runtime;
constexpr I unit=I{1}<<24;
inline bool word(Word v)noexcept{return classic_delay::word(v);}
inline Word transfer(I a)noexcept{return classic_delay::transfer(a);}
inline Word raw(I a)noexcept{return classic_delay::raw(a);}
inline I wrap(I a)noexcept{return classic_delay::wrap(a);}
inline I shift(I a,unsigned n)noexcept{return classic_delay::shift(a,n);}
inline Word rounded(I a)noexcept{return rt::roundShiftEvenClampI64x2<24,24>({a,0})[0];}
inline I floor(I a,unsigned n)noexcept {for(unsigned i=0;i<n;++i)a=rt::detail::floorShiftI64<1>(a);return a;}
inline constexpr bool selector(unsigned s)noexcept{return s>=1&&s<=3;}
struct Resources {
 std::array<Word,0xad> curves{}; // actual Y5BBFD..5BCA9
 std::array<Word,0x65> controls{}; // actual Y5E64B..5E6AF
 std::array<Word,65> exponential{}; // actual Y5BA8A..5BACA
 std::array<Word,1025> wave{}; // actual Y5F786..5FB86
 std::array<Word,258> saturation{};
 std::array<Word,129> resonance{};
 std::array<Word,11> constants{}; // 55CC0,5E2E9..EB,5C4C9/CA,5CCAA,5C656
 bool valid()const noexcept {for(auto v:curves)if(!word(v))return false;for(auto v:controls)if(!word(v))return false;for(auto v:exponential)if(!word(v))return false;for(auto v:wave)if(!word(v))return false;for(auto v:saturation)if(!word(v))return false;for(auto v:resonance)if(!word(v))return false;for(auto v:constants)if(!word(v))return false;return true;}
 static constexpr unsigned count=0xad+0x65+65+1025+258+129+11,byteSize=32+count*3;
 static std::optional<Resources> parse(const std::uint8_t* bytes,std::size_t size)noexcept {
  if(!bytes||size!=byteSize)return {};constexpr std::array<unsigned,8> header{{0x50415456,1,0x57323,1,3,64,count,0}};
  for(unsigned i=0;i<8;++i)if(dsp_lab::read_unsigned_word(bytes,32,i,{4,32,dsp_lab::ByteOrder::little})!=header[i])return {};
  Resources r;unsigned at=0;const auto get=[&](){return Word(dsp_lab::read_signed_word(bytes+32,count*3,at++,{3,24,dsp_lab::ByteOrder::little}));};
  for(auto& v:r.curves)v=get();for(auto& v:r.controls)v=get();for(auto& v:r.exponential)v=get();for(auto& v:r.wave)v=get();for(auto& v:r.saturation)v=get();for(auto& v:r.resonance)v=get();for(auto& v:r.constants)v=get();if(!r.valid())return {};return r;
 }
 std::optional<Word> at(I address)const noexcept {
  if(address>=0x5bbfd&&address<0x5bcaa)return curves[unsigned(address-0x5bbfd)];
  if(address>=0x5e64b&&address<0x5e6b0)return controls[unsigned(address-0x5e64b)];
  if(address>=0x5ba8a&&address<0x5bacb)return exponential[unsigned(address-0x5ba8a)];
  if(address>=0x5f786&&address<0x5fb87)return wave[unsigned(address-0x5f786)];
  if(address>=0x5be53&&address<0x5bf55)return saturation[unsigned(address-0x5be53)];
  if(address>=0x5a75f&&address<0x5a7e0)return resonance[unsigned(address-0x5a75f)];
  constexpr std::array<unsigned,11> addresses{{0x55cc0,0x5e2e9,0x5e2ea,0x5e2eb,0x5c4c9,0x5c4ca,0x5ccaa,0x5c656,0x5bcaa,0x5bcab,0x5bcac}};
  for(unsigned i=0;i<addresses.size();++i)if(address==addresses[i])return constants[i];return {};
 }
};
// P5C48D publishes a signed Q7 sample coordinate. Its coefficient table
// stores three times the number of eighth-beats for each Clocked selector.
inline constexpr std::array<Word,9> clockedTempoCoefficients{{3,6,12,18,24,30,36,42,48}};
inline Word clockedTempoTarget(Word actualTempo,Word coefficient)noexcept {
 return transfer(shift(2*I(actualTempo)*coefficient,22));
}
// P57366 publishes the free Time control in Q7 samples before smoothing.
inline Word freeTimeWord(Word coordinate,Word actualRateY45)noexcept {
 const auto value=transfer(2*I(coordinate)*0x22220);
 return transfer(shift(std::min(2*I(actualRateY45)*value,I(0x7fc0)*unit),7));
}
// P5BA4C; offsets are the real Y16 word, including the predecessor cell.
inline std::optional<Word> lookup(const Resources& r,unsigned table,Word input,Word offset)noexcept {
 const auto slope=r.at(table);if(!slope||!word(input)||!word(offset))return {};
 const auto minimum=(I(table)+offset)*unit,phase=std::max(minimum,minimum+2*I(input)* *slope);
 const auto address=floor(phase,24);const auto a=r.at(address),b=r.at(address+1);if(!a||!b)return {};
 return transfer(rt::interpolateSigned24Accumulator(*a,*b,Word((std::uint64_t(phase)&0xffffffu)>>1)));
}
// Original P59234 coefficient generator, not a host-rate exponent conversion.
inline std::optional<Word> exponential(const Resources& r,Word input,Word rate,Word unity)noexcept {
 if(!word(input)||!word(rate)||!word(unity))return {};
 auto b=wrap(I(0x2aaaab)*unit+2*I(0x555555)*(I(input)+rate));
 if(b< -8388608*unit||b>=8388608*unit)b=I(unity)*unit;
 b=floor(b,19);const auto coordinate=64*(std::uint64_t(b)&0xffffffu);const auto index=unsigned(coordinate>>24);
 const auto amount=15-floor(b,24);if(index>=64||amount<0||amount>63)return {};
 const auto interpolated=rt::interpolateSigned24Accumulator(r.exponential[index],r.exponential[index+1],Word((coordinate&0xffffffu)>>1));
 return transfer(floor(interpolated,unsigned(amount)));
}
struct Smooth {Word high=-8388608;std::uint32_t low=0;};
// P5B78B; retained48 bits and the sentinel's extension condition are explicit.
inline std::optional<Word> smooth(Smooth& history,Word rate,Word target,unsigned shiftWord)noexcept {
 if(!word(history.high)||history.low>0xffffffu||!word(rate)||!word(target)||shiftWord>8)return {};
 auto a=I(history.high)*unit+history.low;
 if(-a>=8388608*unit||-a< -8388608*unit)a=I(target)*unit;
 const auto b=floor(shift(shift(2*I(rate)*0x6487ed,2),shiftWord),2);const auto gain=transfer(b),previous=transfer(a);
 a=wrap(a+2*I(gain)*(I(target)-previous));history.high=transfer(a);history.low=unsigned(std::uint64_t(a)&0xffffffu);return history.high;
}
struct Integrator {Word initialized=0,phase=0;};
struct Random {Word y4a=0,y4b=0;};
// P5B75E consumes one actual DSP pair on first use, then retains raw A1.
inline std::optional<Word> integrate(Integrator& state,Word input,unsigned shiftWord,Random& random)noexcept {
 if(!word(state.initialized)||!word(state.phase)||!word(input)||!word(random.y4a)||!word(random.y4b)||shiftWord>8)return {};
 I a=I(state.phase)*unit;
 if(!state.initialized){a=I(random.y4a+I(random.y4b))*unit;random.y4a=raw(floor(a,24));random.y4b=raw(floor(a,24)+floor(random.y4b,1));state.initialized=0x10000;}
 a=wrap(a+floor(shift(I(input)*unit,shiftWord),2));state.phase=raw(floor(a,24));return state.phase;
}
// P5B836's waveform morph, including raw B1 and full56 interpolation terms.
inline std::optional<Word> oscillator(const Resources& r,Word phase,Word offset,Word shape)noexcept {
 if(!word(phase)||!word(offset)||!word(shape))return {};
 const auto coordinate=raw(I(phase)+offset);auto b=shift(I(coordinate)*unit,1);
 if(b< -8388608*unit||b>=8388608*unit)b=wrap(-b);
 const auto tri=raw(floor(b,24));const auto p=I(0x5f986)*unit+1024*I(coordinate);const auto at=floor(p,24);const auto lo=r.at(at),hi=r.at(at+1);if(!lo||!hi)return {};
 auto a=shift(rt::interpolateSigned24Accumulator(*lo,*hi,Word((std::uint64_t(p)&0xffffffu)>>1)),2);a=wrap(-a);const auto neg=transfer(a);
 a=wrap(a+2*I(shape)*tri-2*I(shape)*neg);return transfer(floor(a,1));
}
struct Switch {Word status=-8388608,from=-8388608,to=-8388608;};
struct SwitchOutput {Word from=0,to=0,first=0,second=0;};
// P5C4E2; constructor has three independent minimum-word sentinels.
inline std::optional<SwitchOutput> switchDelay(const Resources& r,Switch& state,Word target,unsigned shiftWord,Word one,Word unity)noexcept {
 if(!word(target)||!word(state.status)||!word(state.from)||!word(state.to)||!word(one)||!word(unity)||shiftWord>8)return {};
 SwitchOutput out{state.from,state.to,unity,0};
 if(state.status<0){if(state.from<0)state.from=state.to=out.from=out.to=target;state.status=0;return out;}
 const auto threshold=shift(I(r.constants[5])*unit,shiftWord);
 if(!state.status){
  if(std::abs((I(target)-state.from)*unit)<=std::abs(threshold)){state.from=state.to=target;out.from=out.to=target;return out;}
  state.to=target;state.status=one;out.to=target;out.second=one;return out;
 }
 if(std::abs((I(target)-state.to)*unit)<=std::abs(threshold))state.to=target;
 out.to=state.to;const auto progress=wrap(I(state.status)*unit+shift(I(r.constants[4])*unit,shiftWord));
 if(progress>=8388608*unit||progress< -8388608*unit){state.from=state.to;out.from=out.to=state.to;state.status=-65536;out.first=0;out.second=unity;return out;}
 state.status=transfer(progress);out.second=state.status;out.first=transfer((I(unity)-state.status)*unit);return out;
}

inline std::optional<distortion_classic_word::CommonControls> saturationControls(const Resources& r,const distortion_classic_word::ControlResources& c,Word drive,Word offset,Word unity)noexcept {
 if(!r.valid()||!c.valid()||!word(drive)||!word(offset)||!word(unity))return {};
 const auto coordinate=std::max<Word>(0,transfer((I(drive)-0x400000+offset)*unit));
 const auto a=distortion_classic_word::exponential143(c,transfer((I(coordinate)-r.constants[10]-0x5a0000+unity)*unit));
 const auto b=distortion_classic_word::exponential143(c,transfer((I(unity)-coordinate)*unit));if(!a||!b)return {};return distortion_classic_word::CommonControls{*a,*b};
}
inline std::optional<Word> saturate(const Resources& r,distortion_classic_word::CommonControls c,Word input)noexcept {
 if(!word(c.drive)||!word(c.gain)||!word(input))return {};
 if(distortion_classic_word::commonOverflow(c,13)){input=transfer(I(input)*128*unit);c.drive=Word(floor(c.drive,7));}
 const auto scaled=transfer(shift(2*I(c.drive)*input,15));
 const auto phase=I(r.constants[8])*unit+2*I(r.constants[9])*scaled,at=floor(phase,24);const auto a=r.at(at),b=r.at(at+1);if(!a||!b)return {};
 const auto shaped=transfer(rt::interpolateSigned24Accumulator(*a,*b,Word((std::uint64_t(phase)&0xffffffu)>>1)));return transfer(2*I(shaped)*c.gain);
}
inline std::optional<Word> resonance(const Resources& r,Word amount,Word unity,Word shape)noexcept {
 if(!word(amount)||!word(unity)||!word(shape))return {};
 auto a=(I(amount)-0x400000)*unit-2*I(amount)*shape+2*I(shape)*0x400000;
 a=std::max<I>(0,floor(a,16))+I(0x5a75f)*unit;const auto at=floor(a,24);const auto lo=r.at(at),hi=r.at(at+1);if(!lo||!hi)return {};
 const auto interpolated=transfer(rt::interpolateSigned24Accumulator(*lo,*hi,Word((std::uint64_t(a)&0xffffffu)>>1)));
 return transfer(2*I(unity)*(I(interpolated)+0x4000));
}
inline std::optional<character::BiquadCoefficients> colorFilter(const Resources& r,const distortion_classic_word::ControlResources& c,Word cutoff,Word q,Word unity,Word rate)noexcept {
 const auto shape=resonance(r,q,unity,unity);if(!shape)return {};
 const auto d=ti2_filterbank::denominator(cutoff,q,*shape,rate,c.denominator);if(!d)return {};
 const auto numerator=shift(2*I(*shape)*(I(0x400000)+d->f2),9);const auto b=floor(numerator,1);return character::BiquadCoefficients{transfer(b),0,transfer(-b),d->f1,d->f2};
}
} // namespace virion::ti2::tape_delay
