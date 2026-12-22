#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace virion {
// Causal, streaming output converter for the fixed 48-kHz synthesis backend.
// prepare() is setup-only. render() uses bounded storage and never allocates.
// A render segment contains no MIDI events: finish the segment before applying
// the event at its end. Thus an event at host frame h reaches native frame
// ceil(h * 48000 / hostRate), independently of host block boundaries.
class NativeOutputRate {
public:
    void prepare(double hostRate,bool enabled) {
        if(!std::isfinite(hostRate)||hostRate<8000||hostRate>192000)
            throw std::invalid_argument("Unsupported output sample rate");
        rate_=hostRate;active_=enabled&&hostRate!=48000;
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
            // Multiply before dividing: integer-rate boundary coincidences stay
            // exact, rather than accumulating a rounded per-block ratio.
            auto target=uint64_t(std::ceil((static_cast<long double>(hostFrames_+chunk)*48000)/rate_));
            size_t needed=size_t(target-nativeFrames_);
            // Guard rounded absolute-clock boundaries without changing the
            // absolute target formula or the per-output FIR calculation.
            while(needed>input_[0].size()&&chunk>1) {
                --chunk;
                target=uint64_t(std::ceil((static_cast<long double>(hostFrames_+chunk)*48000)/rate_));
                needed=size_t(target-nativeFrames_);
            }
            source(input_[0].data(),input_[1].data(),needed);
            for(size_t i=0;i<needed;++i)for(size_t ch=0;ch<2;++ch)
                history_[ch][size_t(nativeFrames_+i)%historySize]=input_[ch][i];
            nativeFrames_=target;
            for(size_t i=0;i<chunk;++i) {
                const long double position=(static_cast<long double>(hostFrames_+i)-latency_)*48000/rate_;
                const auto center=int64_t(std::floor(position));
                const double f=double(position-center)*phases;
                const size_t phase=std::min(size_t(f),phases-1);const double blend=f-phase;
                double l=0,r=0;
                for(int tap=0;tap<taps;++tap) {
                    const int64_t index=center+tap-half;
                    if(index<0)continue;
                    const auto& a=coefficients_[phase];const auto& b=coefficients_[phase+1];
                    const double c=a[size_t(tap)]+blend*(b[size_t(tap)]-a[size_t(tap)]);
                    l+=c*history_[0][size_t(index)%historySize];r+=c*history_[1][size_t(index)%historySize];
                }
                left[i]=float(l);right[i]=float(r);
            }
            hostFrames_+=chunk;left+=chunk;right+=chunk;count-=chunk;
        }
    }
private:
    static constexpr int half=128,taps=2*half+1;
    static constexpr size_t phases=256,historySize=1024;
    size_t maxHostChunk_=192;
    double rate_=48000;bool active_=false;int latency_=0;
    uint64_t hostFrames_=0,nativeFrames_=0;
    std::array<std::array<float,taps>,phases+1> coefficients_{};
    std::array<std::array<float,historySize>,2> history_{};
    std::array<std::array<float,192>,2> input_{};
};
}
