#pragma once
#include "ti2_modern_chorus_word.hpp"

namespace virion::ti2::modern_chorus::filter_buffer {
struct BiquadTerminal {
    Word previousSource=0,lastSource=0,previousOutput=0,prefix=0;
    I a=0,b=0;
};
struct Result {unsigned continuation=0,recordEnd=0;std::array<Word,2> firstOrderTerminal{};};
inline unsigned address(Word value)noexcept{return unsigned(value)&0xffffffu;}
inline unsigned offset(unsigned base,I amount)noexcept{return unsigned(I(base)+amount)&0xffffffu;}
// P59525/P59587/P596A1/P59725 paired buffer schedules. The original ordinary
// and scaled biquads re-read feedforward history from their source before
// stores; those reads are observable for overlapping source/output buffers.
// The shared node schedule also covers canonical vectors through512 words;
// individual Chorus owners retain their own smaller allocation bounds.
template<class Read,class Store>
bool run(unsigned descriptor,unsigned record,unsigned frames,Word prefix,const std::array<Word,5>& coefficients,const Read& read,const Store& store,Result& result,BiquadTerminal* biquadTerminal=nullptr)noexcept {
 if(record>0xfffff6||frames<2||frames>512||(frames&1)||!word(prefix))return false;
 const bool first=descriptor==0x5951f||descriptor==0x59581,add=descriptor==0x59581,scaled=descriptor==0x5971f;
 if((!first&&!scaled&&descriptor!=0x5969b)||(biquadTerminal&&descriptor!=0x5969b))return false;for(auto c:coefficients)if(!word(c))return false;
 const auto source=read(record),destination=read(record+1);if(!source||!destination)return false;const auto src=offset(address(*source),prefix),dst=offset(address(*destination),prefix);
 const auto load=[&](unsigned i){return read(offset(src,I(i)));};const auto put=[&](unsigned i,Word value){return store(offset(dst,I(i)),value);};
 std::array<Word,6> h{};const unsigned histories=first?2:scaled?6:4;for(unsigned i=0;i<histories;++i){const auto w=read(record+2+i);if(!w||!word(*w))return false;h[i]=*w;}
 // Original address setup performs these real destination/source reads before
 // applying the prefix. Their values are discarded, but their availability
 // is part of the original memory footprint.
 if(!read(address(*destination))||(!first&&!read(address(*source))))return false;
 auto a=load(0),b=load(1);if(!a||!b)return false;
 const character::BiquadCoefficients biquad{coefficients[0],coefficients[1],coefficients[2],coefficients[3],coefficients[4]};
 std::array<Word,2> terminal{};BiquadTerminal nextTerminal;
 if(first){character::FirstOrderState state{h[0],h[1]};
  const auto step=[&](Word input){const auto sum=rt::dot5I32x2<rt::IntegerDotBackend::portable>({coefficients[0],coefficients[1],0,coefficients[2],0},{{{input,0},{state.previousInput,0},{0,0},{state.previousOutput,0},{0,0}}});const auto full=rt::roundShiftEvenClampI64x2<22,32,rt::IntegerTransferBackend::portable>(sum)[0];state.previousInput=input;state.previousOutput=transfer(I(full)*unit);return full;};
  for(unsigned i=0;i<frames;i+=2){const auto firstOutput=step(*a),secondOutput=step(*b);const auto dry=add?read(offset(dst,I(i))):std::optional<Word>(0);if(!dry)return false;
   if(i+2<frames){a=load(i+2);if(!a||!put(i,transfer((I(firstOutput)+*dry)*unit)))return false;const auto secondDry=add?read(offset(dst,I(i+1))):std::optional<Word>(0);if(!secondDry)return false;b=load(i+3);if(!b||!put(i+1,transfer((I(secondOutput)+*secondDry)*unit)))return false;}
   else{terminal={firstOutput,secondOutput};if(!store(record+2,state.previousInput)||!put(i,transfer((I(firstOutput)+*dry)*unit)))return false;const auto secondDry=add?read(offset(dst,I(i+1))):std::optional<Word>(0);if(!secondDry||!store(record+3,state.previousOutput)||!put(i+1,transfer((I(secondOutput)+*secondDry)*unit)))return false;}
  }
 }else{character::BiquadState state{scaled?h[2]:h[1],h[0],scaled?h[5]:h[3],scaled?h[4]:h[2]};character::ScaledBiquadState scale;scale.history=state;if(scaled){scale.previousB2=h[1];scale.previousB1=h[3];}
  const auto step=[&](Word input,unsigned i,I* full){
   if(full){
    const auto sum=rt::dot5I32x2<rt::IntegerDotBackend::portable>(
        coefficients,{{{input,0},{state.input1,0},{state.input2,0},{state.output1,0},{state.output2,0}}});
    // P596A1 enables scale up for the paired loop. The full MACR result
    // retains headroom above the signed24 bus transfer.
    *full=I(rt::roundShiftEvenClampI64x2<22,32,rt::IntegerTransferBackend::portable>(sum)[0])*(I{1}<<23);
   }
   return scaled?character::scaledBiquad(input,biquad,scale,i,frames):character::biquad(input,biquad,state);
  };
  for(unsigned i=0;i<frames;i+=2){
   const bool terminalPair=biquadTerminal&&i+2==frames;
   const auto firstOutput=step(*a,i,terminalPair?&nextTerminal.a:nullptr);
   const auto secondOutput=step(*b,i+1,terminalPair?&nextTerminal.b:nullptr);
   const auto retainedA=load(i);if(!retainedA||!put(i,firstOutput))return false;
   if(i+2<frames){const auto retainedB=load(i+1);if(!retainedB||!put(i+1,secondOutput))return false;if(scaled){scale.history.input2=*retainedA;scale.history.input1=*retainedB;}else{state.input2=*retainedA;state.input1=*retainedB;}a=load(i+2);b=load(i+3);if(!a||!b)return false;}
   else{const unsigned out=record+(scaled?6:4);if(!store(out+1,secondOutput)||!store(out,firstOutput))return false;if(scaled&&!store(record+5,coefficients[1]))return false;const auto retainedB=load(i+1);if(!retainedB||!put(i+1,secondOutput))return false;if(scaled){if(!store(record+4,*retainedB)||!store(record+3,coefficients[2])||!store(record+2,*retainedA))return false;}else if(!store(record+3,*retainedB)||!store(record+2,*retainedA))return false;
    if(terminalPair){
     nextTerminal.previousSource=*retainedA;nextTerminal.lastSource=*retainedB;
     nextTerminal.previousOutput=firstOutput;nextTerminal.prefix=prefix;
    }
   }
  }
 }
 const auto continuation=read(record+2+histories);if(!continuation)return false;result={address(*continuation),record+3+histories,terminal};if(biquadTerminal)*biquadTerminal=nextTerminal;return true;
}
} // namespace virion::ti2::modern_chorus::filter_buffer
