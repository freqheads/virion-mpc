#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>
#include <dsp_lab/runtime_clock.hpp>

namespace virion {
// Causal, streaming output converter for the fixed 48-kHz synthesis backend.
// prepare() is setup-only. render() uses bounded storage and never allocates.
// A render segment contains no MIDI events: finish the segment before applying
// the event at its end. Thus an event at host frame h reaches native frame
// ceil(h * 48000 / hostRate), independently of host block boundaries.
class NativeOutputRate {
public:
    enum class ClockMode {platformDefault,legacy,integerIfIntegral};
    // The explicit modes permit same-platform qualification. Apple AArch64
    // has binary64 long double, so it retains the legacy default. Linux
    // AArch64 binary128 would otherwise require software quad per output.
    void prepare(double hostRate,bool enabled,ClockMode clock=ClockMode::platformDefault) {
        if(!std::isfinite(hostRate)||hostRate<8000||hostRate>192000)
            throw std::invalid_argument("Unsupported output sample rate");
        rate_=hostRate;active_=enabled&&hostRate!=48000;
        bool useInteger=clock==ClockMode::integerIfIntegral;
#if defined(__aarch64__) && LDBL_MANT_DIG > 64
        useInteger=useInteger||clock==ClockMode::platformDefault;
#endif
        integerClock_=active_&&useInteger&&std::floor(hostRate)==hostRate;
        if(integerClock_)mapper_.configure(uint32_t(hostRate),48000);
        // 192 native input frames at 48 kHz permit floor(hostRate / 250)
        // event-free host frames. Integer product correction prevents a
        // rounded quotient just below a 250-Hz boundary rounding upward.
        maxHostChunk_=std::max(size_t(1),size_t(std::floor(hostRate/250.)));
        if(double(maxHostChunk_*250)>hostRate)--maxHostChunk_;
        latency_=active_?int(std::ceil((half+2)*hostRate/48000)):0;
        if(active_) {
            constexpr double pi=3.14159265358979323846;
            const double cutoff=.48*std::min(1.,hostRate/48000);
            for(size_t phase=0;phase<=phases;++phase) {
                const double fraction=double(phase)/phases;double sum=0;
                for(int tap=0;tap<taps;++tap) {
                    const double x=tap-half-fraction;
                    const double window=std::abs(x)<=half? .42+.5*std::cos(pi*x/half)+.08*std::cos(2*pi*x/half):0;
                    const double c=(std::abs(x)<1e-12?2*cutoff:std::sin(2*pi*cutoff*x)/(pi*x))*window;
                    coefficients_[phase][size_t(tap)]=float(c);sum+=c;
                }
                for(auto& c:coefficients_[phase])c=float(c/sum);
            }
        }
        // The checked integer clock repeats fractional coordinates every
        // hostRate/gcd(hostRate,48000) outputs. Cache only bounded periods and
        // preserve double interpolation plus the original float subtraction.
        // This is setup-only storage, never another sample/event clock.
        phaseRows_.clear();
        if(integerClock_) {
            const auto host=uint32_t(hostRate);
            const auto period=host/std::gcd(host,uint32_t(48000));
            if(period<=maxPhaseRows) {
                phaseRows_.resize(period);
                for(uint32_t residue=0;residue<period;++residue) {
                    dsp_lab::runtime::FrameLocation location;
                    if(!mapper_.locate(residue,uint64_t(latency_),location)) {
                        phaseRows_.clear();break;
                    }
                    const double f=location.fraction*phases;
                    const size_t phase=std::min(size_t(f),phases-1);
                    const double blend=f-phase;
                    const auto& a=coefficients_[phase];const auto& b=coefficients_[phase+1];
                    for(int tap=0;tap<taps;++tap)
                        phaseRows_[residue][size_t(tap)]=a[size_t(tap)]+blend*(b[size_t(tap)]-a[size_t(tap)]);
                }
            }
        }
        reset();
    }
    void reset() {hostFrames_=nativeFrames_=0;clearHistory();}
    void clearHistory() {for(auto& channel:history_)channel.fill(0);}
    int latency() const {return latency_;}
    bool active() const {return active_;}
    uint64_t nativeFrames() const {return nativeFrames_;}
    template<class Render> void render(float* left,float* right,size_t count,Render&& source) {
        if(!active_){source(left,right,count);hostFrames_+=count;nativeFrames_+=count;return;}
        while(count) {
            size_t chunk=std::min(count,maxHostChunk_);
            // Map the absolute event boundary, never an accumulated block
            // ratio. The legacy fallback retains its multiply-before-divide.
            auto target=nativeTarget(chunk);
            size_t needed=size_t(target-nativeFrames_);
            // Guard rounded absolute-clock boundaries without changing the
            // absolute target formula or the per-output FIR calculation.
            while(needed>input_[0].size()&&chunk>1) {
                --chunk;
                target=nativeTarget(chunk);
                needed=size_t(target-nativeFrames_);
            }
            source(input_[0].data(),input_[1].data(),needed);
            for(size_t i=0;i<needed;++i)for(size_t ch=0;ch<2;++ch)
                history_[ch][size_t(nativeFrames_+i)%historySize]=input_[ch][i];
            nativeFrames_=target;
            for(size_t i=0;i<chunk;++i) {
                dsp_lab::runtime::FrameLocation location;
                // The checked mapper supplies a mathematical floor even in
                // negative preroll. Keep the original floating expression for
                // nonintegral rates and unrepresentable mapper/FIR coordinates.
                const bool mapped=integerClock_&&i<=std::numeric_limits<uint64_t>::max()-hostFrames_&&
                    mapper_.locate(hostFrames_+i,uint64_t(latency_),location)&&
                    location.frame>=std::numeric_limits<int64_t>::min()+half&&
                    location.frame<=std::numeric_limits<int64_t>::max()-(taps-1);
                int64_t center;double f;
                if(mapped){center=location.frame;f=location.fraction*phases;}
                else {
                    const long double position=(static_cast<long double>(hostFrames_+i)-latency_)*48000/rate_;
                    center=int64_t(std::floor(position));f=double(position-center)*phases;
                }
                const size_t phase=std::min(size_t(f),phases-1);const double blend=f-phase;
                double l=0,r=0;
                if(mapped&&!phaseRows_.empty()) {
                    const auto& row=phaseRows_[size_t((hostFrames_+i)%phaseRows_.size())];
                    for(int tap=0;tap<taps;++tap) {
                        const int64_t index=center+tap-half;
                        if(index<0)continue;
                        const double c=row[size_t(tap)];
                        l+=c*history_[0][size_t(index)%historySize];r+=c*history_[1][size_t(index)%historySize];
                    }
                } else {
                    for(int tap=0;tap<taps;++tap) {
                        const int64_t index=center+tap-half;
                        if(index<0)continue;
                        const auto& a=coefficients_[phase];const auto& b=coefficients_[phase+1];
                        const double c=a[size_t(tap)]+blend*(b[size_t(tap)]-a[size_t(tap)]);
                        l+=c*history_[0][size_t(index)%historySize];r+=c*history_[1][size_t(index)%historySize];
                    }
                }
                left[i]=float(l);right[i]=float(r);
            }
            hostFrames_+=chunk;left+=chunk;right+=chunk;count-=chunk;
        }
    }
private:
    uint64_t nativeTarget(size_t chunk) const {
        uint64_t target;
        if(integerClock_&&chunk<=std::numeric_limits<uint64_t>::max()-hostFrames_&&
            mapper_.ceil(hostFrames_+chunk,target))return target;
        return uint64_t(std::ceil((static_cast<long double>(hostFrames_+chunk)*48000)/rate_));
    }
    static constexpr int half=128,taps=2*half+1;
    static constexpr size_t phases=256,historySize=1024,maxPhaseRows=147;
    size_t maxHostChunk_=192;
    double rate_=48000;bool active_=false,integerClock_=false;int latency_=0;
    dsp_lab::runtime::IntegerRateFrameMapper mapper_;
    uint64_t hostFrames_=0,nativeFrames_=0;
    std::array<std::array<float,taps>,phases+1> coefficients_{};
    std::vector<std::array<double,taps>> phaseRows_;
    std::array<std::array<float,historySize>,2> history_{};
    std::array<std::array<float,192>,2> input_{};
};
}
