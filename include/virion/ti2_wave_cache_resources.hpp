#pragma once
#include "ti2_wave_cache_producer.hpp"
#include "ti2_waves.hpp"
namespace virion::ti2::wave_cache {
// Authenticated data-only bootstrap image. This contains packed spectra,
// original band recipes, table pointers and the literal source0 waveform;
// it contains no executable program or previously decoded cache capture.
struct Resources {
 static constexpr unsigned packedFirst=0x5fff3,packedEnd=0x6f8bd,packedWords=packedEnd-packedFirst;
 static constexpr unsigned geometryFirst=0x5fe51,geometryWords=0x5ff2b-geometryFirst;
 static constexpr unsigned staticFirst=0x5f786,staticWords=1025;
 static constexpr unsigned byteSize=32+3*(100+geometryWords+staticWords+18+packedWords);
 static constexpr unsigned indexFirst=0x590a1,indexWords=33;
 static constexpr unsigned byteSizeWithIndex=byteSize+3*indexWords;
 std::array<Word,100> source{};std::array<Word,geometryWords> geometry{};std::array<Word,staticWords> staticWave{};std::array<Word,18> definitions{};std::array<Word,packedWords> packed{};
 std::optional<std::array<Word,indexWords>> indexSharpness;
 bool valid()const noexcept {
  if(source[0]!=0)return false;
  for(const auto& values:{std::pair<const Word*,unsigned>{geometry.data(),geometry.size()},{staticWave.data(),staticWave.size()},{definitions.data(),definitions.size()},{packed.data(),packed.size()}})for(unsigned i=0;i<values.second;++i)if(!word(values.first[i]))return false;
  if(indexSharpness){Word previous=32768;for(auto value:*indexSharpness){if(value<previous||value>0x7fffff)return false;previous=value;}}
  for(unsigned i=1;i<100;++i){const auto at=rc::address(source[i]);if(at<packedFirst||at+4>packedEnd)return false;const unsigned offset=at-packedFirst;const auto exponent=packed[offset],frames=packed[offset+1];if(exponent<0||exponent>9||frames<1||frames>256)return false;const auto groups=(2*(I(frames)*(I{1}<<unsigned(exponent))+3)*0x2aaaaa)>>24;if(std::uint64_t(offset)+4+unsigned(groups)>packed.size())return false;}
  return definitions[2]==0&&definitions[3]==0&&definitions[4]==0&&rc::address(definitions[5])==0x5f986&&definitions[6]==512&&definitions[7]==0&&definitions[8]==0x7fffff&&definitions[9+6]==0;
 }
 static std::optional<Resources> parse(const std::uint8_t* bytes,std::size_t size)noexcept {
  if(!bytes||(size!=byteSize&&size!=byteSizeWithIndex))return {};
  const bool withIndex=size==byteSizeWithIndex;
  const std::array<unsigned,8> header{{0x56435750,withIndex?2u:1u,100,geometryWords,staticWords,18,packedWords,0x5fc06}};
  for(unsigned i=0;i<8;++i)if(dsp_lab::read_unsigned_word(bytes,32,i,{4,32,dsp_lab::ByteOrder::little})!=header[i])return {};
  Resources r;unsigned at=0;const auto get=[&](){return Word(dsp_lab::read_signed_word(bytes+32,size-32,at++,{3,24,dsp_lab::ByteOrder::little}));};
  for(auto& values:{std::pair<Word*,unsigned>{r.source.data(),r.source.size()},{r.geometry.data(),r.geometry.size()},{r.staticWave.data(),r.staticWave.size()},{r.definitions.data(),r.definitions.size()},{r.packed.data(),r.packed.size()}})for(unsigned i=0;i<values.second;++i)values.first[i]=get();
  if(withIndex){r.indexSharpness.emplace();for(auto& value:*r.indexSharpness)value=get();}
  if(!r.valid())return {};return r;
 }
 // Only explicit original boot words are supplied. The last packed prefetch
 // may land at6F8BD: that is actual mutable heap backing, deliberately absent.
 std::optional<Word> bootWord(Space,unsigned at)const noexcept {
  if(at>=0x5ff2b&&at<0x5fff3){const auto index=(at-0x5ff2b)/2;return (at-0x5ff2b)%2?0:source[index];}
  if(at>=geometryFirst&&at<geometryFirst+geometryWords)return geometry[at-geometryFirst];
  if(at>=staticFirst&&at<staticFirst+staticWords)return staticWave[at-staticFirst];
  if(at>=0x5fb87&&at<0x5fb99)return definitions[at-0x5fb87];
  if(at>=packedFirst&&at<packedEnd)return packed[at-packedFirst];return {};
 }
 std::optional<WaveTable> sourceZero()const {
  if(!valid())return {};WaveTable wave;wave.frames=1;wave.stride=0;wave.resample=false;wave.bands.push_back({definitions[8],definitions[6],unsigned(rc::address(definitions[5])-staticFirst),false});wave.samples.assign(staticWave.begin(),staticWave.end());if(!wave.valid())return {};return wave;
 }
};
} // namespace virion::ti2::wave_cache
