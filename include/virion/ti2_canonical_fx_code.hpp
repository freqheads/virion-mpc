#pragma once
#include <array>
#include <optional>

namespace virion::ti2::canonical_fx_code {
// Native identities for the concrete threaded FX bodies. These are descriptor
// ABIs, not an instruction decoder. A caller authenticates the actual copied
// code/resource epoch before supplying a retained code-cache binding.
// words is the original copied count: executable words plus one prefetch.
// The next allocation header may legally replace that final prefetch word.
struct Spec {unsigned source=0,constructor=0,words=0;};
inline constexpr std::array<Spec,61> specs{{
 {0x5634a,0x56343,34},{0x56373,0x5636c,20},{0x5638e,0x56387,26},
 {0x563af,0x563a8,16},{0x563c6,0x563bf,16},{0x5ee65,0x5ee57,23},
 {0x5af96,0x5af84,28},{0x5afc4,0x5afb2,28},{0x5aff2,0x5afe0,37},
 {0x5cfba,0x5cfb3,8},{0x5b8ab,0x5b89f,8},{0x54e0b,0x54dfe,17},{0x5cc0e,0x5cc02,33},
 {0x5cbd5,0x5cbc9,45},{0x5cb83,0x5cb77,70},
 {0x594a8,0x5949a,33},{0x59525,0x59516,32},{0x5af5f,0x5af4f,37},
 {0x57330,0x57329,16},{0x5ba12,0x5ba02,13},{0x57c8d,0x57c81,55},
 {0x5c3de,0x5c3d0,13},{0x5c34a,0x5c33e,53},{0x5c273,0x5c263,66},
 {0x5c30d,0x5c301,49},{0x5c38d,0x5c37f,40},{0x5c1d3,0x5c1c1,144},
 {0x5c3c1,0x5c3b5,15},{0x5c48d,0x5c47f,22},{0x5c4b3,0x5c4a3,23},
 {0x5ba4c,0x5ba3e,22},{0x59234,0x59228,32},{0x5b78b,0x5b779,26},
 {0x5b75e,0x5b74f,27},{0x5b836,0x5b826,30},{0x5c54e,0x5c53a,39},
 {0x5b90e,0x5b900,16},{0x5b92c,0x5b91e,10},{0x5b944,0x5b936,11},{0x5b98e,0x5b980,11},
 {0x5b9c1,0x5b9b1,13},{0x5b9dc,0x5b9ce,12},{0x5ceac,0x5cea2,11},{0x5cec1,0x5ceb7,14},
 {0x54e29,0x54e1c,21},{0x54eac,0x54e9a,25},{0x54e8a,0x54e7f,16},{0x5c662,0x5c658,25},{0x5c4e2,0x5c4cc,88},{0x5bd0e,0x5bd02,26},{0x5bd34,0x5bd28,68},{0x5abda,0x5abca,33},{0x595bd,0x595ad,53},{0x596a1,0x59690,45},
 {0x5b818,0x5b808,14},{0x5b975,0x5b967,11},{0x5ab4f,0x5ab3f,17},
 {0x5abaa,0x5ab9a,32},{0x5bb95,0x5bb83,39},{0x59674,0x59666,28},
 {0x54df3,0x54dea,11}
}};
inline const Spec* spec(unsigned source)noexcept{for(const auto& item:specs)if(item.source==source)return &item;return nullptr;}
struct Binding {unsigned source=0,actual=0,words=0;};
class Bindings final {
public:
 bool add(unsigned source,unsigned actual,unsigned actualWords)noexcept{
  const auto* known=spec(source);
  return known&&actualWords==known->words&&reserve(source,actual,actualWords);
 }
 bool reserveUnrecovered(unsigned source,unsigned actual,unsigned words)noexcept{
  return !spec(source)&&reserve(source,actual,words);
 }
 // A no-cache constructor may emit several distinct instances of one body.
 // Source-only lookup is valid only for a unique instance; callers mapping a
 // nested return must identify the actual executing entry when ambiguous.
 static constexpr unsigned maximumBindings=1024;
 const Binding* source(unsigned at,unsigned actualEntry=0)const noexcept{
  const Binding* found=nullptr;for(unsigned i=0;i<count_;++i)if(items_[i].source==at&&(!actualEntry||items_[i].actual==actualEntry)){if(found)return nullptr;found=&items_[i];}return found;
 }
 const Binding* actual(unsigned at)const noexcept{for(unsigned i=0;i<count_;++i)if(items_[i].actual==at)return &items_[i];return nullptr;}
 std::optional<unsigned> returnPC(unsigned sourceEntry,unsigned originalReturnPC,unsigned actualEntry=0)const noexcept{
  const auto* binding=source(sourceEntry,actualEntry);if(!binding||originalReturnPC<sourceEntry||originalReturnPC-sourceEntry>=binding->words-1)return {};return binding->actual+(originalReturnPC-sourceEntry);
 }
 unsigned size()const noexcept{return count_;}
private:
 bool reserve(unsigned source,unsigned actual,unsigned words)noexcept {
  if(!words||!actual||actual>=0xc0000||words>0xc0000-actual)return false;
  for(unsigned i=0;i<count_;++i){
   const auto& binding=items_[i];
   if(binding.actual==actual)return binding.source==source&&binding.words==words;
   if(binding.source==source&&binding.words!=words)return false;
   if(actual<binding.actual+binding.words&&binding.actual<actual+words)return false;
  }
  if(count_==items_.size())return false;
  items_[count_++]={source,actual,words};
  return true;
 }
 std::array<Binding,maximumBindings> items_{};
 unsigned count_=0;
};
} // namespace virion::ti2::canonical_fx_code
