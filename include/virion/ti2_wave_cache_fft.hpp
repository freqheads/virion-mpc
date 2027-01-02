#pragma once
#include "ti2_wave_cache_producer.hpp"
#include "ti2_classic_delay.hpp"
#include <dsp_lab/runtime_addressing.hpp>
#include <utility>

namespace virion::ti2::wave_cache::fft {
namespace cd=classic_delay;
constexpr I unit=I{1}<<24;
using Journal=rt::FixedWriteJournal<Word,unsigned,32768>;
struct Registers {I a=0,b=0;Word x0=0,x1=0,y0=0,y1=0;std::array<unsigned,8> r{},n{},m{};};
struct Plan {Journal writes;Registers registers;};
inline std::optional<Word> staged(const Plan& plan,Space space,unsigned at)noexcept{return at<=0xbffff?plan.writes.latest(key(space,at)):std::nullopt;}
// This is only transaction scratch for the actual fixed low on-chip windows.
// It is reloaded from canonical memory, never an authoritative waveform cache.
struct Scratch {Plan plan;std::array<Word,2048> x{},y{};};
namespace detail {
inline I wrap(I a)noexcept{return cd::wrap(a);}
inline I acc(Word a)noexcept{return I(a)*unit;}
inline I add(I a,I b)noexcept{return wrap(a+b);}
inline I sub(I a,I b)noexcept{return wrap(a-b);}
inline I subl(I destination,I source)noexcept{return wrap(2*destination-source);}
inline I mac(I a,Word x,Word y,bool negative=false)noexcept{return wrap(a+(negative?-2:2)*I(x)*y);}
inline I rounded(I a)noexcept{return wrap(I(rt::roundShiftEvenClampI64x2<24,32>({a,0})[0])*unit);}
template<class Read> class IO final {
public:
 IO(const Read& original,Scratch& scratch):original_(original),s_(scratch){}
 bool load()noexcept {
  s_.plan.writes.clear();
  for(unsigned i=0;i<2048;++i){const auto x=original_(Space::x,0x200+i);if(!x||!word(*x))return false;s_.x[i]=*x;
   if(i<1024||i>=1536){const auto y=original_(Space::y,0x200+i);if(!y||!word(*y))return false;s_.y[i]=*y;}}
  return true;
 }
 Word get(Space space,unsigned at)noexcept {
  if(at>=0x200&&at<0xa00&&(space==Space::x||at<0x600||at>=0x800))return (space==Space::x?s_.x:s_.y)[at-0x200];
  if(at<=0xbffff){if(const auto v=s_.plan.writes.latest(key(space,at)))return *v;const auto v=original_(space,at);if(v&&word(*v))return *v;}
  failed=true;return 0;
 }
 void put(Space space,unsigned at,Word value)noexcept {
  if(at>0xbffff||!word(value)){failed=true;return;}
  const bool low=at>=0x200&&at<0xa00&&(space==Space::x||at<0x600||at>=0x800);
  if(!low){const auto v=original_(space,at);if(!v||!word(*v)){failed=true;return;}}
  if(!s_.plan.writes.stage(key(space,at),value)){capacity=true;return;}
  if(low)(space==Space::x?s_.x:s_.y)[at-0x200]=value;
 }
 bool failed=false,capacity=false;
private:const Read& original_;Scratch& s_;
};
inline unsigned advance(unsigned at,unsigned n,unsigned m,bool subtract=false)noexcept {
 if(m==0)return *rt::advanceBitReversedAddress24(at,cd::raw(n),subtract?rt::AddressDirection::subtract:rt::AddressDirection::add);
 if(m==0xffffff)return (subtract?at-n:at+n)&0xffffffu;
 return *rt::advanceCircularAddress24(at,cd::raw(n),{m+1,m},subtract?rt::AddressDirection::subtract:rt::AddressDirection::add);
}
// P5FD0D..P5FD0F before the first FFT work-word publication.
inline void prepareTransformAccumulators(Registers& registers,unsigned exponent)noexcept {
 registers.a=cd::shift(acc(1),exponent);
 registers.b=acc(Word(exponent)-3);
}
// P5FD10..P5FD23. N0 reads the freshly authored quarter-size word.
template<class Write> void prepareTransformWorkWords(Registers& registers,const Write& write)noexcept {
 auto& a=registers.a;
 auto& b=registers.b;
 write(0x5fb9e,transfer(b));
 b=rt::detail::floorShiftI64<1>(a);
 a=sub(a,unit);
 write(0x5fb9a,transfer(a));
 write(0x5fb9b,transfer(b));
 b=rt::detail::floorShiftI64<1>(b);
 const auto quarter=transfer(b);
 write(0x5fb9c,quarter);
 b=rt::detail::floorShiftI64<1>(b);
 write(0x5fb9d,transfer(b));
 registers.r[1]=0x400;
 registers.r[0]=0x200;
 registers.n[0]=unsigned(quarter);
}
inline void loadTransformCopyPair(Registers& registers,Word x,Word y)noexcept {
 registers.x1=x;registers.x0=y;
 registers.r[1]=advance(registers.r[1],1,registers.m[1]);
}
template<class Write> void storeTransformCopyPair(Registers& registers,const Write& write)noexcept {
 write(Space::x,registers.r[0],registers.x1);
 write(Space::y,registers.r[0],registers.x0);
 registers.r[0]=advance(registers.r[0],1,registers.m[0]);
}

enum class RadixArithmetic {add,subtract,doubleSubtract};

template<class Read> struct FirstRadix {
 static constexpr unsigned body=0x5fd3a,end=0x5fd56,leadingCount=14,count=end-body+1;
 IO<Read>& io;
 Registers& v;

 Word get(Space space,unsigned index)noexcept{return io.get(space,v.r[index]);}
 void step(unsigned index,unsigned offset)noexcept{v.r[index]=advance(v.r[index],offset,v.m[index]);}
 Word take(Space space,unsigned index,unsigned offset)noexcept{
  const auto word=get(space,index);step(index,offset);return word;
 }
 void put(Space space,unsigned index,Word word,unsigned offset)noexcept{
  io.put(space,v.r[index],word);step(index,offset);
 }

 void start()noexcept{
  v.x0=take(Space::x,0,v.n[0]);v.a=acc(v.x0);v.y1=take(Space::x,0,v.n[0]);
 }

 template<unsigned offset,class Alu> void operation(const Alu& alu)noexcept{
  using Op=RadixArithmetic;
  if constexpr(offset==0){v.b=acc(v.y1);v.y0=take(Space::x,0,v.n[0]);}
  else if constexpr(offset==1){alu(v.a,acc(v.y0),Op::add);v.x1=get(Space::x,0);}
  else if constexpr(offset==2){alu(v.b,acc(v.x1),Op::add);v.r[4]=v.r[0];}
  else if constexpr(offset==3){alu(v.b,v.a,Op::add);step(0,v.n[0]);}
  else if constexpr(offset==5){put(Space::x,0,transfer(v.b),v.n[0]);alu(v.a,v.b,Op::doubleSubtract);}
  else if constexpr(offset==7||offset==14){
   const auto oldA=transfer(v.a),oldX=v.x0;
   v.b=acc(get(Space::y,offset==7?0:4));v.a=acc(oldX);v.x0=oldA;
  }
  else if constexpr(offset==8){alu(v.a,acc(v.y0),Op::subtract);v.y0=take(Space::y,4,v.n[4]);}
  else if constexpr(offset==9){alu(v.b,acc(v.y0),Op::subtract);put(Space::x,0,v.x0,0);}
  else if constexpr(offset==10){alu(v.b,v.a,Op::add);v.x0=take(Space::y,0,v.n[0]);}
  else if constexpr(offset==12){put(Space::x,0,transfer(v.b),0);alu(v.a,v.b,Op::doubleSubtract);}
  else if constexpr(offset==15){alu(v.a,acc(v.y0),Op::add);v.y0=take(Space::y,0,v.n[0]);}
  else if constexpr(offset==16){alu(v.b,acc(v.y0),Op::add);put(Space::x,0,v.x0,v.n[0]);}
  else if constexpr(offset==17){alu(v.a,v.b,Op::add);v.x0=take(Space::y,0,1);}
  else if constexpr(offset==19){put(Space::y,4,transfer(v.a),v.n[4]);alu(v.b,v.a,Op::doubleSubtract);}
  else if constexpr(offset==21){put(Space::y,4,transfer(v.b),v.n[4]);v.a=acc(v.x0);}
  else if constexpr(offset==22){alu(v.a,acc(v.y0),Op::subtract);v.b=acc(v.x1);}
  else if constexpr(offset==23){alu(v.b,acc(v.y1),Op::subtract);v.x0=take(Space::x,0,v.n[0]);}
  else if constexpr(offset==24){alu(v.b,v.a,Op::add);v.y1=take(Space::x,0,v.n[0]);}
  else if constexpr(offset==26){put(Space::y,4,transfer(v.b),v.n[4]);alu(v.a,v.b,Op::doubleSubtract);}
  else if constexpr(offset==28){put(Space::y,4,transfer(v.a),1);v.a=acc(v.x0);}
 }

 template<class Alu,unsigned... offsets>
 void dispatch(unsigned offset,const Alu& alu,std::integer_sequence<unsigned,offsets...>)noexcept{
  using Step=void (FirstRadix::*)(const Alu&) noexcept;
  static constexpr std::array<Step,sizeof...(offsets)> steps{{&FirstRadix::template operation<offsets,Alu>...}};
  (this->*steps[offset])(alu);
 }
 template<class Alu> void stepAt(unsigned pc,const Alu& alu)noexcept{
  dispatch(pc-body,alu,std::make_integer_sequence<unsigned,count>{});
 }

 template<unsigned start,class Alu,unsigned... offsets>
 void run(const Alu& alu,std::integer_sequence<unsigned,offsets...>)noexcept{
  (operation<start+offsets>(alu),...);
 }
 static void ordinary(I& destination,I operand,RadixArithmetic operation)noexcept{
  switch(operation){
  case RadixArithmetic::add:destination=add(destination,operand);break;
  case RadixArithmetic::subtract:destination=sub(destination,operand);break;
  case RadixArithmetic::doubleSubtract:destination=subl(destination,operand);break;
  }
 }

 // P5FD3A..P5FD47. Return the P5FD46 source/destination sign transition
 // for the measured live prelude's ordinary SUBL condition flags.
 bool leading()noexcept{
  bool changed=false;
  const auto track=[&](I& destination,I operand,RadixArithmetic op){
   const bool negative=destination<0;
   ordinary(destination,operand,op);
   if(op==RadixArithmetic::doubleSubtract)changed=negative!=(destination<0);
  };
  run<0>(track,std::make_integer_sequence<unsigned,leadingCount>{});
  return changed;
 }

 void trailing()noexcept{
  run<leadingCount>(ordinary,std::make_integer_sequence<unsigned,count-leadingCount>{});
 }
};

template<class Read> struct TwiddleRadix {
 static constexpr unsigned first=0x5fd57,last=0x5fdad;
 IO<Read>& io;
 Registers& v;

 Word get(Space space,unsigned reg)noexcept{return io.get(space,v.r[reg]);}
 void step(unsigned reg,unsigned offset,bool subtract=false)noexcept{
  v.r[reg]=advance(v.r[reg],offset,v.m[reg],subtract);
 }
 Word take(Space space,unsigned reg,unsigned offset)noexcept{
  const auto word=get(space,reg);step(reg,offset);return word;
 }
 void put(Space space,unsigned reg,Word word,unsigned offset)noexcept{
  io.put(space,v.r[reg],word);step(reg,offset);
 }
 static Word middle(I word)noexcept{return cd::raw(unsigned(std::uint64_t(word)>>24));}
 static I replaceMiddle(I word,Word middle)noexcept{
  const auto bits=(std::uint64_t(word)&~0xffffff000000ULL)|((std::uint64_t(middle)&0xffffffu)<<24);
  return dsp_lab::sign_extend(bits&0xffffffffffffffULL,56);
 }
 void loadTwiddle()noexcept{v.x1=get(Space::x,1);v.y0=get(Space::y,6);}

 template<unsigned pc,class Alu> void operation(const Alu& alu)noexcept{
  if constexpr(pc==0x5fd57)v.n[1]=rc::address(io.get(Space::y,0x5fb9d));
  else if constexpr(pc==0x5fd59)v.n[2]=4;
  else if constexpr(pc==0x5fd5a)v.m[6]=0;
  else if constexpr(pc==0x5fd5b)v.x0=io.get(Space::y,0x5fb9e);
  else if constexpr(pc==0x5fd5f)v.r[0]=0x200;
  else if constexpr(pc==0x5fd61)v.r[1]=v.r[0];
  else if constexpr(pc==0x5fd62)v.r[2]=v.n[1];
  else if constexpr(pc==0x5fd63)v.r[4]=v.r[0];
  else if constexpr(pc==0x5fd65)step(1,v.n[1]);
  else if constexpr(pc==0x5fd66)v.r[5]=v.r[1];
  else if constexpr(pc==0x5fd67)v.r[6]=0x800;
  else if constexpr(pc==0x5fd69)v.n[0]=advance(v.r[2],1,0xffffff);
  else if constexpr(pc==0x5fd6a)v.n[4]=v.n[0];
  else if constexpr(pc==0x5fd6b)v.n[5]=v.n[0];
  else if constexpr(pc==0x5fd6c)step(2,1,true);
  else if constexpr(pc==0x5fd6d||pc==0x5fd81||pc==0x5fd9b)loadTwiddle();
  else if constexpr(pc==0x5fd6e){v.x0=take(Space::x,6,v.n[6]);v.b=acc(get(Space::y,0));}
  else if constexpr(pc==0x5fd6f||pc==0x5fd7b){alu.mac(v.b,v.x1,v.y0,true,false);v.y1=take(Space::y,1,1);}
  else if constexpr(pc==0x5fd70){alu.mac(v.b,v.x0,v.y1,false,true);v.a=acc(get(Space::y,0));}
  else if constexpr(pc==0x5fd75||pc==0x5fd7e){
   const auto oldB=transfer(v.b);alu.subl(v.a,v.b);v.b=acc(get(Space::x,0));put(Space::y,4,oldB,0);
  }
  else if constexpr(pc==0x5fd77||pc==0x5fd80){
   const auto oldA=transfer(v.a);
   if constexpr(pc==0x5fd77)alu.mac(v.b,v.x1,v.x0,false,false);
   else alu.mac(v.b,v.y1,v.y0,false,true);
   v.a=acc(take(Space::x,0,pc==0x5fd77?1:v.n[0]));put(Space::y,5,oldA,0);
  }
  else if constexpr(pc==0x5fd78){alu.mac(v.b,v.y1,v.y0,false,true);v.x1=get(Space::x,1);}
  else if constexpr(pc==0x5fd7a||pc==0x5fd82||pc==0x5fda6){
   const auto oldB=transfer(v.b);alu.subl(v.a,v.b);
   put(Space::x,4,oldB,pc==0x5fd7a?1:v.n[4]);v.b=acc(get(Space::y,0));
  }
  else if constexpr(pc==0x5fd7c||pc==0x5fd84||pc==0x5fda1){
   const auto oldA=transfer(v.a);alu.mac(v.b,v.x0,v.y1,false,true);
   put(Space::x,5,oldA,pc==0x5fd7c?1:v.n[5]);v.a=acc(get(Space::y,0));
  }
  else if constexpr(pc==0x5fd7f){alu.mac(v.b,v.x1,v.x0,false,false);step(1,v.n[1]);}
  else if constexpr(pc==0x5fd83||pc==0x5fda0){
   alu.mac(v.b,v.x1,v.y0,true,false);v.x0=take(Space::x,6,v.n[6]);
   v.y1=take(Space::y,1,pc==0x5fd83?1:v.n[1]);
  }
  else if constexpr(pc==0x5fd85)v.b=replaceMiddle(v.b,Word(v.n[1]));
  else if constexpr(pc==0x5fd86){v.b=replaceMiddle(v.b,alu.shift(middle(v.b),false));v.a=replaceMiddle(v.a,Word(v.n[2]));}
  else if constexpr(pc==0x5fd87)v.a=replaceMiddle(v.a,alu.shift(middle(v.a),true));
  else if constexpr(pc==0x5fd88)v.n[1]=rc::address(middle(v.b));
  else if constexpr(pc==0x5fd89)v.n[2]=rc::address(middle(v.a));
  else if constexpr(pc==0x5fd8a)v.n[0]=2;
  else if constexpr(pc==0x5fd8b)v.n[4]=rc::address(io.get(Space::y,0x5fb9c));
  else if constexpr(pc==0x5fd8d)v.n[1]=v.n[0];
  else if constexpr(pc==0x5fd8e)v.n[5]=v.n[4];
  else if constexpr(pc==0x5fd8f)v.r[0]=0x200;
  else if constexpr(pc==0x5fd91)v.r[4]=0x600;
  else if constexpr(pc==0x5fd93)v.r[6]=0x800;
  else if constexpr(pc==0x5fd95)v.r[2]=v.r[4];
  else if constexpr(pc==0x5fd96)v.r[1]=advance(v.r[0],1,v.m[0]);
  else if constexpr(pc==0x5fd97)v.r[5]=advance(v.r[2],v.n[2],v.m[2]);
  else if constexpr(pc==0x5fd98)v.m[5]=0;
  else if constexpr(pc==0x5fd99)v.m[4]=v.m[5];
  else if constexpr(pc==0x5fd9c)step(5,v.n[5],true);
  else if constexpr(pc==0x5fd9d){v.a=acc(get(Space::x,5));v.b=acc(get(Space::y,0));}
  else if constexpr(pc==0x5fda2){alu.subl(v.a,v.b);v.b=acc(get(Space::x,0));}
  else if constexpr(pc==0x5fda3){alu.mac(v.b,v.x1,v.x0,false,false);v.a=acc(take(Space::x,0,v.n[0]));}
  else if constexpr(pc==0x5fda4){alu.mac(v.b,v.y1,v.y0,false,true);loadTwiddle();}
  else if constexpr(pc==0x5fda8)put(Space::x,5,transfer(v.a),v.n[5]);
  else if constexpr(pc==0x5fda9)v.m[0]=v.m[2];
  else if constexpr(pc==0x5fdaa)v.m[1]=v.m[2];
  else if constexpr(pc==0x5fdab)v.m[4]=v.m[2];
  else if constexpr(pc==0x5fdac)v.m[5]=v.m[2];
  else if constexpr(pc==0x5fdad)v.m[6]=v.m[2];
 }

 template<class Alu,unsigned... offsets>
 void dispatch(unsigned offset,const Alu& alu,std::integer_sequence<unsigned,offsets...>)noexcept{
  using Step=void (TwiddleRadix::*)(const Alu&) noexcept;
  static constexpr std::array<Step,sizeof...(offsets)> steps{{&TwiddleRadix::template operation<first+offsets,Alu>...}};
  (this->*steps[offset])(alu);
 }
 template<class Alu> void stepAt(unsigned pc,const Alu& alu)noexcept{
  dispatch(pc-first,alu,std::make_integer_sequence<unsigned,last-first+1>{});
 }
 template<unsigned firstPc,class Alu,unsigned... offsets>
 void run(const Alu& alu,std::integer_sequence<unsigned,offsets...>)noexcept{
  (operation<firstPc+offsets>(alu),...);
 }
 template<unsigned firstPc,unsigned lastPc,class Alu> void run(const Alu& alu)noexcept{
  run<firstPc>(alu,std::make_integer_sequence<unsigned,lastPc-firstPc+1>{});
 }

 struct Ordinary {
  static void mac(I& dst,Word a,Word b,bool negative,bool round)noexcept{
   dst=detail::mac(dst,a,b,negative);
   if(round)dst=rounded(dst);
  }
  static void subl(I& dst,I src)noexcept{dst=detail::subl(dst,src);}
  static Word shift(Word word,bool left)noexcept{
   const auto raw=rc::address(word);
   return cd::raw(left?(raw<<1)&0xffffffu:raw>>1);
  }
 };
 void uninterrupted()noexcept{
  const Ordinary alu;
  run<0x5fd57,0x5fd5b>(alu);
  const unsigned stages=unsigned(v.x0);
  for(unsigned stage=0;stage<stages;++stage){
   run<0x5fd5f,0x5fd70>(alu);
   for(unsigned outer=0;outer<v.n[2];++outer){
    for(unsigned inner=0;inner<v.r[2];++inner)run<0x5fd75,0x5fd7d>(alu);
    run<0x5fd7e,0x5fd84>(alu);
   }
   run<0x5fd85,0x5fd89>(alu);
  }
  run<0x5fd8a,0x5fd9d>(alu);
  for(unsigned i=0;i<v.n[2];++i)run<0x5fda0,0x5fda6>(alu);
  run<0x5fda8,0x5fdad>(alu);
 }
};

template<class Read> Status execute(IO<Read>& io,unsigned exponent,unsigned actualM2,Registers& v)noexcept {
 const auto get=[&](Space s,unsigned r){return io.get(s,v.r[r]);};
 const unsigned size=1u<<exponent;
 v.m[2]=actualM2;v.y1=Word(exponent);
 prepareTransformAccumulators(v,exponent);
 prepareTransformWorkWords(v,[&](unsigned address,Word value){io.put(Space::y,address,value);});
 v.n[6]=0x100;v.n[4]=v.n[0];v.n[2]=size-1;
 v.m[0]=v.m[1]=v.m[4]=v.m[5]=size-1;
 for(unsigned i=0;i<size;++i){
  const auto x=get(Space::x,1),y=get(Space::y,1);
  loadTransformCopyPair(v,x,y);
  storeTransformCopyPair(v,[&](Space space,unsigned address,Word value){io.put(space,address,value);});
 }
 FirstRadix<Read> radix{io,v};
 radix.start();
 for(unsigned i=0;i<size/4;++i){
  radix.leading();
  radix.trailing();
 }
 TwiddleRadix<Read>{io,v}.uninterrupted();
 return io.capacity?Status::capacity:io.failed?Status::missingWord:Status::applied;
}

template<class Read> struct BandPublication {
 IO<Read>& io;
 Registers& v;

 template<unsigned pc> void operation()noexcept{
  if constexpr(pc==0x5fcce||pc==0x5fcdd)v.r[1]=0x600;
  else if constexpr(pc==0x5fcd0)v.n[1]=rc::address(io.get(Space::y,0x5fb9b));
  else if constexpr(pc==0x5fcd2)v.r[4]=rc::address(io.get(Space::y,0x5fba1));
  else if constexpr(pc==0x5fcd4)v.r[3]=rc::address(io.get(Space::y,0x5fb9f));
  else if constexpr(pc==0x5fcd7)v.r[1]=advance(v.r[1],v.n[1],v.m[1]);
  else if constexpr(pc==0x5fcd8)v.r[2]=v.r[1];
  else if constexpr(pc==0x5fcdb||pc==0x5fce1||pc==0x5fce5){
   constexpr unsigned r=pc==0x5fce5?2:1;
   v.x0=io.get(Space::x,v.r[r]);
   v.r[r]=advance(v.r[r],1,v.m[r]);
  }
  else if constexpr(pc==0x5fcdc||pc==0x5fce2||pc==0x5fce6){
   io.put(Space::x,v.r[4],v.x0);
   v.r[4]=advance(v.r[4],1,v.m[4]);
  }
  else if constexpr(pc==0x5fce7)io.put(Space::y,0x5fba1,Word(v.r[4]));
 }

 template<unsigned start,unsigned... offsets> void run(std::integer_sequence<unsigned,offsets...>)noexcept{
  (operation<start+offsets>(),...);
 }
 void uninterrupted()noexcept{
  run<0x5fcce>(std::make_integer_sequence<unsigned,11>{});
  for(unsigned i=0;i<v.n[1];++i){operation<0x5fcdb>();operation<0x5fcdc>();}
  operation<0x5fcdd>();
  for(unsigned i=0;i<v.n[1];++i){operation<0x5fce1>();operation<0x5fce2>();}
  operation<0x5fce5>();operation<0x5fce6>();operation<0x5fce7>();
 }
};

template<class Read> struct BandPreparation {
 IO<Read>& io;
 Registers& v;

 Word takeDescriptorWord()noexcept{
  const auto word=io.get(Space::x,v.r[3]);
  v.r[3]=advance(v.r[3],1,v.m[3]);
  return word;
 }
 template<unsigned pc> void operation()noexcept{
  if constexpr(pc==0x5fce9)v.b=acc(takeDescriptorWord());
  else if constexpr(pc==0x5fcea)v.r[1]=0x400;
  else if constexpr(pc==0x5fced)v.n[1]=rc::address(takeDescriptorWord());
  else if constexpr(pc==0x5fcee)v.n[6]=rc::address(takeDescriptorWord());
  else if constexpr(pc==0x5fcef){v.y1=transfer(v.b);v.a=0;}
  else if constexpr(pc==0x5fcf1)v.r[1]=advance(v.r[1],v.n[1],v.m[1]);
  else if constexpr(pc==0x5fcf2)v.r[1]=advance(v.r[1],1,v.m[1]);
  else if constexpr(pc==0x5fcf5){
   const auto word=transfer(v.a);
   io.put(Space::x,v.r[1],word);
   io.put(Space::y,v.r[1],word);
   v.r[1]=advance(v.r[1],1,v.m[1]);
  }
  else if constexpr(pc==0x5fcf6)v.a=acc(io.get(Space::y,0x16));
  else if constexpr(pc==0x5fcf7)v.a=cd::shift(v.a,unsigned(v.y1));
  else if constexpr(pc==0x5fcf9)io.put(Space::y,0x5fb99,transfer(v.a));
  else if constexpr(pc==0x5fcfb)io.put(Space::y,0x5fb9f,Word(v.r[3]));
 }
};
} // namespace detail

// The measured width-seven prefix: radix setup, two completed groups, and
// the leading half of group three through the P5FD46 SUBL. No continuation
// or loop retirement is inferred from the number of published data writes.
template<class Read> Status prepareFirstRadixPrelude(const Read& original,const Registers& actual,
                                    Scratch& scratch,Plan& output,bool& signChanged)noexcept {
 if(actual.y1!=7||actual.n[0]!=32||actual.n[4]!=32||actual.r[0]!=0x200||actual.r[1]!=0x400||
    actual.m[0]!=127||actual.m[4]!=127)return Status::invalidInput;
 detail::IO<Read> io(original,scratch);
 if(!io.load())return Status::missingWord;
 auto registers=actual;
 detail::FirstRadix<Read> radix{io,registers};
 radix.start();
 for(unsigned group=0;group<2;++group){radix.leading();radix.trailing();}
 const bool changed=radix.leading();
 if(io.capacity)return Status::capacity;
 if(io.failed)return Status::missingWord;
 scratch.plan.registers=registers;
 output=scratch.plan;
 signChanged=changed;
 return Status::applied;
}

// Original P5FD0D..P5FDAE. Qualified geometry is exponent3..9, M2 linear,
// Y16=1, ordinary fractional scaling and convergent rounding (SR_S0/S1/RM/SC0).
// Setup/canonical scratch and twiddles are supplied; no trigonometry or tables
// are synthesized. Failure leaves output Plan and backing memory unchanged.
template<class Read> Status transform(const Read& original,const Registers& actual,unsigned actualStatus,Scratch& scratch,Plan& output)noexcept {
 if(actual.y1<3||actual.y1>9||actual.m[2]!=0xffffff||actualStatus>0xffffff||(actualStatus&0x202c00u))return Status::invalidInput;
 for(unsigned i=0;i<8;++i)if(actual.r[i]>0xffffff||actual.n[i]>0xffffff||actual.m[i]>0xffffff)return Status::invalidInput;
 if(!word(actual.x0)||!word(actual.x1)||!word(actual.y0)||!word(actual.y1)||actual.a!=detail::wrap(actual.a)||actual.b!=detail::wrap(actual.b))return Status::invalidInput;
 const auto one=original(Space::y,0x16);if(!one||*one!=1)return Status::invalidInput;
 detail::IO<Read> io(original,scratch);if(!io.load())return Status::missingWord;
 auto registers=actual;const auto status=detail::execute(io,unsigned(actual.y1),actual.m[2],registers);if(status!=Status::applied)return status;scratch.plan.registers=registers;output=scratch.plan;return Status::applied;
}
struct FrameResult {unsigned bands=0,decodedCursor=0,outputCursor=0,nextEntry=0;Word remaining=0;bool spectrumLimited=false;};
namespace detail {
enum class FrameStop {firstSpectrumPrelude,spectrumClearPrelude,beforeFirstTransform,afterFirstPublication,end};
enum class FrameStart {entry,firstSpectrumPrelude,spectrumClearPrelude,firstTransform};
inline constexpr unsigned firstSpectrumGroups=52,clearWordsAtPrelude=35,spectrumGroups=63;
template<FrameStop stop,FrameStart start,class Read>
Status frame(const Read& original,const Registers& actual,unsigned actualStatus,Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 if(!word(actual.x0)||!word(actual.x1)||!word(actual.y0)||!word(actual.y1)||actual.a!=detail::wrap(actual.a)||actual.b!=detail::wrap(actual.b))return Status::invalidInput;
 if(actualStatus>0xffffff||(actualStatus&0x202c00u)||actual.m[0]!=0xffffff||actual.m[1]!=0xffffff||actual.m[2]!=0xffffff)return Status::invalidInput;
 for(unsigned i=0;i<8;++i)if(actual.r[i]>0xffffff||actual.n[i]>0xffffff||actual.m[i]>0xffffff)return Status::invalidInput;
 const auto one=original(Space::y,0x16);if(!one||*one!=1)return Status::invalidInput;
 detail::IO<Read> io(original,scratch);if(!io.load())return Status::missingWord;
 auto v=actual;FrameResult next;
 const auto finish=[&](unsigned entry){
  if(io.capacity)return Status::capacity;if(io.failed)return Status::missingWord;
  next.nextEntry=entry;scratch.plan.registers=v;output=scratch.plan;result=next;return Status::applied;
 };
 const auto get=[&](Space s,unsigned r){return io.get(s,v.r[r]);};
 const auto step=[&](unsigned r,unsigned n){v.r[r]=detail::advance(v.r[r],n,v.m[r]);};
 const auto take=[&](Space s,unsigned r,unsigned n){const auto w=get(s,r);step(r,n);return w;};
 const auto put=[&](Space s,unsigned r,Word w,unsigned n){io.put(s,v.r[r],w);step(r,n);};
 const auto putLong=[&](unsigned r,Word x,Word y,unsigned n){io.put(Space::x,v.r[r],x);io.put(Space::y,v.r[r],y);step(r,n);};
 const auto takeLong=[&](unsigned r,unsigned n){v.x1=get(Space::x,r);v.x0=get(Space::y,r);step(r,n);};
 if constexpr(start==FrameStart::entry){
  v.a=detail::acc(1);v.y1=take(Space::x,3,1);if(v.y1<3||v.y1>9)return Status::invalidInput;
  const unsigned size=1u<<unsigned(v.y1);v.a=detail::acc(Word(size));io.put(Space::y,0x5fb99,transfer(v.a));v.a=rt::detail::floorShiftI64<1>(v.a);v.a=detail::sub(v.a,unit);v.n[6]=unsigned(transfer(v.a));
  v.r[1]=0x400;
  // ASR by the actual exponent precedes ASL9, retaining the full accumulator.
  v.a=detail::acc(1);for(unsigned i=0;i<unsigned(v.y1);++i)v.a=rt::detail::floorShiftI64<1>(v.a);v.a=cd::shift(v.a,9);
  v.r[2]=0x800;v.n[2]=unsigned(transfer(v.a));v.r[0]=rc::address(io.get(Space::y,0x5fba2));v.a=0;
  putLong(1,0,0,1);v.y0=take(Space::x,0,1);step(2,v.n[2]);takeLong(2,v.n[2]);
 }else if constexpr(start==FrameStart::firstTransform){
  if(v.y1<3||v.y1>9)return Status::invalidInput;
  next.decodedCursor=rc::address(io.get(Space::y,0x5fba2));
 }else if(v.y1!=7||v.n[6]!=spectrumGroups)return Status::invalidInput;

 if constexpr(start==FrameStart::entry||start==FrameStart::firstSpectrumPrelude){
  unsigned groups=v.n[6];
  if constexpr(stop==FrameStop::firstSpectrumPrelude){
   if(v.y1!=7)return Status::invalidInput;
   groups=firstSpectrumGroups;
  }else if constexpr(start==FrameStart::firstSpectrumPrelude){
   groups-=firstSpectrumGroups;
  }
  for(unsigned i=0;i<groups;++i){
   // On resuming P5FCBE, the A multiply of the current group has retired.
   if(start!=FrameStart::firstSpectrumPrelude||i!=0)v.a=detail::mac(0,v.y0,v.x0);
   v.b=detail::mac(0,v.x1,v.y0);
   v.y0=take(Space::x,0,1);takeLong(2,v.n[2]);putLong(1,transfer(v.a),transfer(v.b),1);
   if constexpr(stop==FrameStop::firstSpectrumPrelude||start==FrameStart::firstSpectrumPrelude){
    constexpr I limit=0x800000*unit;
    next.spectrumLimited|=v.a< -limit||v.a>=limit||v.b< -limit||v.b>=limit;
   }
  }
  if constexpr(stop==FrameStop::firstSpectrumPrelude){
   v.a=detail::mac(0,v.y0,v.x0);
   return finish(0x5fcbe);
  }
  v.a=rt::detail::floorShiftI64<1>(detail::acc(v.y0));put(Space::x,1,transfer(v.a),1);v.a=0;
 }
 if constexpr(start!=FrameStart::firstTransform){
  unsigned clear=v.n[6];
  if constexpr(stop==FrameStop::spectrumClearPrelude)clear=clearWordsAtPrelude;
  if constexpr(start==FrameStart::spectrumClearPrelude)clear-=clearWordsAtPrelude;
  for(unsigned i=0;i<clear;++i)putLong(1,0,0,1);
  if constexpr(stop==FrameStop::spectrumClearPrelude)return finish(0x5fcc7);
  io.put(Space::y,0x5fba2,Word(v.r[0]));io.put(Space::y,0x5fb9f,Word(v.r[3]));next.decodedCursor=v.r[0];
 }
 if constexpr(stop==FrameStop::beforeFirstTransform)return finish(0x5fccc);
 for(unsigned band=0;band<10;++band){
  const unsigned exponent=unsigned(v.y1);const auto status=detail::execute(io,exponent,v.m[2],v);if(status!=Status::applied)return status;
  ++next.bands;BandPublication<Read>{io,v}.uninterrupted();next.outputCursor=v.r[4];
  if constexpr(stop==FrameStop::afterFirstPublication)return finish(0x5fce9);
  BandPreparation<Read> prepare{io,v};
  prepare.template operation<0x5fce9>();
  prepare.template operation<0x5fcea>();
  if(!v.b){v.a=detail::sub(detail::acc(io.get(Space::y,0x5fba5)),unit);v.r[3]=rc::address(io.get(Space::y,0x5fba0));io.put(Space::y,0x5fba5,transfer(v.a));next.remaining=transfer(v.a);return finish(v.a>0?0x5fca1:0x5fd06);}
  prepare.template operation<0x5fced>();
  prepare.template operation<0x5fcee>();
  prepare.template operation<0x5fcef>();
  if(v.y1<3||v.y1>9||v.n[6]>512)return Status::invalidInput;
  prepare.template operation<0x5fcf1>();
  prepare.template operation<0x5fcf2>();
  for(unsigned i=0;i<v.n[6];++i)prepare.template operation<0x5fcf5>();
  prepare.template operation<0x5fcf6>();
  prepare.template operation<0x5fcf7>();
  prepare.template operation<0x5fcf9>();
  prepare.template operation<0x5fcfb>();
 }
 return io.capacity?Status::capacity:Status::invalidInput;
}
} // namespace detail

// Fixed exponent-seven witness at P5FCBE after 52 complete spectrum groups
// and the first multiply of group 53. The caller owns the retained DO state.
template<class Read> Status prepareSpectrumPrelude(const Read& original,const Registers& actual,unsigned actualStatus,
                                             Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 return detail::frame<detail::FrameStop::firstSpectrumPrelude,detail::FrameStart::entry>(original,actual,actualStatus,scratch,output,result);
}

// Complete the retained P5FCBE group, replace the completed spectrum DO with
// the zero-fill DO, and stop before its observed second peripheral prelude.
template<class Read> Status prepareSpectrumClearPrelude(const Read& original,const Registers& actual,unsigned actualStatus,
                                             Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 return detail::frame<detail::FrameStop::spectrumClearPrelude,detail::FrameStart::firstSpectrumPrelude>(original,actual,actualStatus,scratch,output,result);
}

// Finish the zero-fill DO at P5FCC7 and publish both cursors before the JSR.
template<class Read> Status finishSpectrumClear(const Read& original,const Registers& actual,unsigned actualStatus,
                                          Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 return detail::frame<detail::FrameStop::beforeFirstTransform,detail::FrameStart::spectrumClearPrelude>(original,actual,actualStatus,scratch,output,result);
}

// P5FCA2 through the first transform call boundary at P5FCCC.
template<class Read> Status prepareFirstBand(const Read& original,const Registers& actual,unsigned actualStatus,
                                        Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 return detail::frame<detail::FrameStop::beforeFirstTransform,detail::FrameStart::entry>(original,actual,actualStatus,scratch,output,result);
}
// From P5FCCC through the first published band at P5FCE9. Memory and registers
// are the actual post-prelude state, including any board-owned R7 update. The
// next-band recipe and frame retirement remain owned by the caller.
template<class Read> Status finishFirstBand(const Read& original,const Registers& actual,unsigned actualStatus,
                                        Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 return detail::frame<detail::FrameStop::afterFirstPublication,detail::FrameStart::firstTransform>(original,actual,actualStatus,scratch,output,result);
}
// P5FCA2 through P5FD05: one actual source frame, all authored bands. The
// returned nextEntry is the scheduler budget check P5FCA1 or restore P5FD06.
template<class Read> Status produceFrame(const Read& original,const Registers& actual,unsigned actualStatus,
                                      Scratch& scratch,Plan& output,FrameResult& result)noexcept {
 return detail::frame<detail::FrameStop::end,detail::FrameStart::entry>(original,actual,actualStatus,scratch,output,result);
}
} // namespace virion::ti2::wave_cache::fft
