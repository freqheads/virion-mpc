#include "../include/virion/engine.hpp"
#include "../mpc/Virion/src/Visuals.hpp"
#include <iostream>

int main() {
    // Compare the display transfer function with the actual native DSP impulse
    // response, independently of its analytic formula and UI encoding.
    for(const double rate:{44100.,48000.})for(int mode=0;mode<=6;++mode)
    for(const double cutoff:{80.,1200.,16000.})for(const double q:{.5,.707,3.,10.}) {
        virion::Filter filter;filter.configure(cutoff,q,rate);
        std::array<std::complex<double>,4> sum{},phase{},rotation{};
        constexpr std::array<double,4> frequencies{80,800,8000,18000};
        for(size_t f=0;f<frequencies.size();++f){phase[f]=1;rotation[f]=std::polar(1.,-2*virion::pi*frequencies[f]/rate);}
        for(int sample=0;sample<65536;++sample) {
            const double value=filter.process(sample==0?1.:0.,virion::FilterMode(mode));
            for(size_t f=0;f<frequencies.size();++f){sum[f]+=value*phase[f];phase[f]*=rotation[f];}
        }
        for(size_t f=0;f<frequencies.size();++f) {
            const double actual=std::abs(sum[f]);
            const double shown=virion_visual::response(virion::FilterMode(mode),cutoff,q,frequencies[f],rate);
            if(std::abs(actual-shown)>2e-6*std::max(1.,actual)) {
                std::cerr<<"FAIL: filter plot/DSP mismatch: "<<mode<<" cutoff "<<cutoff<<" Q "<<q<<" frequency "<<frequencies[f]<<" shown "<<shown<<" actual "<<actual<<'\n';return 1;
            }
        }
    }
    for(int mode=7;mode<=10;++mode)if(virion_visual::response(virion::FilterMode(mode),1000,1,1000,48000)!=0)return 2;
    const double peak=20*std::log10(virion_visual::response(virion::FilterMode::lowpass24,1000,10,1000,48000));
    if(peak>virion_visual::filterDbMax || peak<39)return 3;
    std::cout<<"PASS: all seven native filter responses match DSP at 44.1/48 kHz across cutoff/Q/frequency sweeps; high resonance fits the plot, analog is not misrepresented\n";
}
