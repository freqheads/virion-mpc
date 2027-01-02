#pragma once
#include "ti2_classic_delay.hpp"

namespace virion::ti2::classic_delay {
// Sample-order projection of the original two-channel channel() calls. This
// only admits fixed, unmodulated read positions which cannot address either
// channel's current 64-word write interval. That dependency condition allows
// right/left interleaving without buffering or changing the shared-ring result.
// The caller supplies actual word-domain controls and owns activation/reset.
class StaticStream final {
public:
    bool clear(const State& state) noexcept {
        ring_.words.fill(0);ring_.cursor=0;return restore(ring_,state);
    }
    bool restore(const Ring& ring,const State& state) noexcept {
        if(!ring.valid() || !state.valid() || state.modeX64<=0 || state.depthY69 ||
           state.depthX69 || state.currentY66!=state.targetX66)return false;
        std::array<I,2> times{{2*I(state.currentY66)*state.rightY6B,
                               2*I(state.currentY66)*state.rightY6B}};
        if(times[0]<0)times[0]=I(state.currentY66)*unit;
        if(times[1]>0)times[1]=I(state.currentY66)*unit;
        if(times[1]<0)times[1]=-times[1];
        for(unsigned i=0;i<2;++i) {
            const auto start=ramp(state.history[i],times[i],0,0,1024,state.stampY6F!=0);
            const auto offset=raw(rt::detail::floorShiftI64<24>(start.phase));
            // One interpolation neighbor plus the complete current vector.
            if(start.step || offset<65 || offset>Word(Ring::count-65))return false;
        }
        ring_=ring;state_=state;times_=times;frame_=0;ready_=true;return true;
    }
    bool ready()const noexcept{return ready_;}
    const Ring& ring()const noexcept{return ring_;}
    const State& state()const noexcept{return state_;}
    unsigned index()const noexcept{return frame_;}
    // Receiver113/115/119 change these carriers without rebuilding the ring.
    // The sample projection retains the original vector's shared controls;
    // publish the next visit's words only at its real 64-sample boundary.
    bool setControls(Word wetX63,Word dryY63,Word feedbackY6A,const Coefficients& filter) noexcept {
        if(!ready_ || frame_)return false;
        for(auto value:{wetX63,dryY63,feedbackY6A,filter.b0,filter.b1,filter.feedback})
            if(!word(value))return false;
        state_.wetX63=wetX63;state_.dryY63=dryY63;
        state_.feedbackY6A=feedbackY6A;state_.filter=filter;
        return true;
    }
    std::optional<std::array<Word,2>> step(std::array<Word,2> input) noexcept {
        if(!ready_ || !word(input[0]) || !word(input[1]))return {};
        if(!frame_) {
            for(unsigned i=0;i<2;++i) {
                const auto start=ramp(state_.history[i],times_[i],0,0,1024,state_.stampY6F!=0);
                phase_[i]=start.phase;position_[i]=base_+ring_.cursor;
                const auto offset=raw(rt::detail::floorShiftI64<24>(phase_[i]));
                if(start.step || !advance(position_[i],offset,rt::AddressDirection::subtract))return {};
            }
        }
        const auto gain=transfer(rt::detail::floorShiftI64<1>(I(state_.wetX63)*unit));
        const auto mono=transfer(2*I(gain)*(I(input[0])+input[1]));
        if(state_.dryY63<=0x7ff000)for(auto& sample:input)
            sample=transfer(2*I(sample)*state_.dryY63);
        // Exactly the original right-then-left order, with separate filter
        // histories and a common ring. The admission proof excludes future
        // dependencies on writes moved from later in the right-hand vector.
        for(unsigned i=0;i<2;++i) {
            auto& b=phase_[i];auto& at=position_[i];auto& h=state_.history[i];
            const auto offset=raw(rt::detail::floorShiftI64<24>(b));
            b=high(b,(unsigned(raw(rt::detail::floorShiftI64<24>(b)))<<1)&0xffffffu);
            b=rt::detail::floorShiftI64<1>(b);const auto fraction=raw(b);
            b=shift(b,1);b=high(b,(unsigned(raw(rt::detail::floorShiftI64<24>(b)))&0xffffffu)>>1);
            if(!contains(at))return {};
            const auto first=ring_.words[at-base_];
            if(!advance(at,1,rt::AddressDirection::subtract) || !contains(at))return {};
            const auto second=ring_.words[at-base_];
            if(!advance(at,offset,rt::AddressDirection::add) || !contains(at))return {};
            const auto interpolated=transfer(I(first)*unit+2*I(fraction)*(I(second)-first));
            const auto& c=state_.filter;
            const auto filtered=transfer(2*(I(c.feedback)*interpolated+I(c.b1)*h.input+I(c.b0)*h.output));
            h.input=interpolated;h.output=filtered;
            ring_.words[at-base_]=transfer(I(mono)*unit-2*I(filtered)*state_.feedbackY6A);
            input[1-i]=transfer((I(input[1-i])+filtered)*unit);
            if(frame_<63) {
                if(!advance(at,offset,rt::AddressDirection::subtract))return {};
            } else {
                h.delayHigh=raw(rt::detail::floorShiftI64<24>(b));
                h.delayLow=std::uint32_t(std::uint64_t(b)&0xffffffu);
            }
        }
        if(++frame_==64) {
            frame_=0;ring_.cursor=ring_.index(I(ring_.cursor)-64);state_.stampY6F=0;
        }
        return input;
    }
private:
    static constexpr unsigned base_=0x80000;
    static bool contains(unsigned address) noexcept{return address>=base_&&address<base_+Ring::count;}
    static bool advance(unsigned& address,Word displacement,rt::AddressDirection direction) noexcept {
        const auto next=rt::advanceCircularAddress24(address,displacement,{Ring::count,0x7fff},direction);
        if(!next)return false;address=*next;return true;
    }
    Ring ring_{};State state_{};std::array<I,2> times_{},phase_{};
    std::array<unsigned,2> position_{};unsigned frame_=0;bool ready_=false;
};
} // namespace virion::ti2::classic_delay
