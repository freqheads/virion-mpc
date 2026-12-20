// Optional reference adapter. Links to the separately obtained GPL Gearmulator
// libraries; it is not linked into or used by the native Virion engine.
#include "virusLib/device.h"
#include "synthLib/device.h"
#include "synthLib/midiTypes.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
size_t number(const char* value, size_t low, size_t high) {
    const std::string text(value);
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) throw std::runtime_error("Expected unsigned integer");
    const auto n = std::stoull(text);
    if (n < low || n > high) throw std::runtime_error("Argument outside range");
    return static_cast<size_t>(n);
}
void little(std::ostream& output, uint32_t value, int bytes) {
    for (int i=0; i<bytes; ++i) output.put(static_cast<char>((value>>(8*i))&255));
}
struct Timed { size_t frame; synthLib::SMidiEvent event; };
class Reference {
public:
    Reference(const char* firmware, const char* patch, size_t rate, size_t block) : rate_(rate), block_(block) {
        params_.romName=firmware; params_.customData=static_cast<uint32_t>(virusLib::DeviceModel::TI2);
        params_.hostSamplerate=params_.preferredSamplerate=static_cast<float>(rate);
        std::ifstream input(firmware,std::ios::binary);
        if (!input) throw std::runtime_error("Cannot read firmware");
        params_.romData.assign(std::istreambuf_iterator<char>(input),{});
        std::ifstream preset(patch,std::ios::binary);
        sysex_.assign(std::istreambuf_iterator<char>(preset),{});
        if (sysex_.size()!=524 || sysex_[0]!=0xf0 || sysex_[6]!=0x10 || sysex_.back()!=0xf7)
            throw std::runtime_error("Expected TI single-preset SysEx");
        const auto checksum=[this](size_t end) { unsigned sum=0; for(size_t i=5;i<end;++i) sum+=sysex_[i]; return sum&127; };
        if (checksum(265)!=sysex_[265] || checksum(522)!=sysex_[522]) throw std::runtime_error("Preset checksum mismatch");
        // Address the single edit buffer and recompute both checksums.
        sysex_[7]=0;sysex_[8]=0x40;sysex_[265]=static_cast<uint8_t>(checksum(265));sysex_[522]=static_cast<uint8_t>(checksum(522));
        left.resize(block);right.resize(block);zero_.resize(block);
        inputs_.fill(zero_.data()); outputs_.fill(nullptr); outputs_[0]=left.data();outputs_[1]=right.data();
    }
    void reset() {
        device_.reset(); device_=std::make_unique<virusLib::Device>(params_,false);
        if (!device_->isValid()) throw std::runtime_error("Invalid TI2 device");
        device_->setNonRealtime(true);
        // The constructor chooses DSP clocks, but the firmware boots with its
        // own rate setting. Notify it explicitly, as the upstream plugin does.
        // getSamplerate() alone only reports the adapter's cached rate.
        if (!device_->setSamplerate(static_cast<float>(rate_))) throw std::runtime_error("TI2 samplerate setup failed");
        renderSilence(rate_);
        synthLib::SMidiEvent patch(synthLib::MidiEventSource::Host);patch.sysex.assign(sysex_.begin(),sysex_.end());events.push_back(patch);
        renderSilence(rate_);
        if (std::abs(device_->getSamplerate()-static_cast<float>(rate_))>.1f) throw std::runtime_error("Device rate differs from requested rate");
    }
    void process(size_t frames) {
        response_.clear();device_->process(inputs_,outputs_,frames,events,response_);events.clear();
    }
    void renderSilence(size_t frames) { for(size_t position=0;position<frames;) { const auto n=std::min(block_,frames-position);process(n);position+=n; } }
    std::vector<float> left,right;
    std::vector<synthLib::SMidiEvent> events;
private:
    size_t rate_,block_;
    synthLib::DeviceCreateParams params_;
    std::vector<uint8_t> sysex_;
    std::unique_ptr<virusLib::Device> device_;
    std::vector<float> zero_;
    synthLib::TAudioInputs inputs_{}; synthLib::TAudioOutputs outputs_{};
    std::vector<synthLib::SMidiEvent> response_;
};
std::vector<Timed> loadEvents(const char* path,size_t frames) {
    std::ifstream input(path);if(!input)throw std::runtime_error("Cannot read events");
    std::vector<Timed> result;std::string line;
    while(std::getline(input,line)) {
        if(line.empty()||line[0]=='#')continue;
        std::istringstream row(line);std::string offset,kind,extra;int note;double value;
        if(!(row>>offset>>kind>>note>>value)||(row>>extra)||!std::isfinite(value))throw std::runtime_error("Malformed event");
        Timed item{number(offset.c_str(),0,frames),synthLib::SMidiEvent(synthLib::MidiEventSource::Host)};
        if(kind=="note_on"||kind=="note_off") {
            if(note<0||note>127||value<0||value>127||value!=std::floor(value))throw std::runtime_error("Invalid note");
            item.event.a=kind=="note_on"?0x90:0x80;item.event.b=static_cast<uint8_t>(note);item.event.c=static_cast<uint8_t>(value);
        } else if(kind=="parameter") {
            if(note<0||note>511||value<0||value>127||value!=std::floor(value))throw std::runtime_error("Invalid TI parameter probe");
            constexpr std::uint8_t pages[]{0x70,0x71,0x6e,0x6f};
            item.event.sysex={0xf0,0,0x20,0x33,1,0x10,pages[note/128],0x40,
                static_cast<std::uint8_t>(note%128),static_cast<std::uint8_t>(value),0xf7};
        } else if(kind=="bend") {
            if(value < -2 || value > 2)throw std::runtime_error("Reference fixture bend range is +/-2 semitones");
            const int bend=std::clamp(static_cast<int>(std::lround(value*8192/2))+8192,0,16383);
            item.event.a=0xe0;item.event.b=bend&127;item.event.c=(bend>>7)&127;
        } else if(kind=="wheel"||kind=="pressure"||kind=="sustain") {
            if(value<0||value>1)throw std::runtime_error("Controller outside range");
            item.event.a=kind=="pressure"?0xd0:0xb0;
            item.event.b=kind=="pressure"?static_cast<uint8_t>(std::lround(value*127)):kind=="wheel"?1:64;
            item.event.c=kind=="pressure"?0:static_cast<uint8_t>(std::lround(value*127));
        } else throw std::runtime_error("Unknown event");
        if(!result.empty()&&item.frame<result.back().frame)throw std::runtime_error("Unsorted events");
        result.push_back(item);
    }
    return result;
}
}
int main(int argc,char** argv) {
    try {
        if(argc<2)throw std::runtime_error("Usage: ti2-reference render firmware patch events rate frames block output.wav | bench firmware patch rate block voices seconds trials output.json [first-note]");
        const std::string mode(argv[1]);
        if(mode=="render"&&argc==9) {
            const auto rate=number(argv[5],44100,48000),frames=number(argv[6],1,48000*600),block=number(argv[7],1,65536);
            const auto sequence=loadEvents(argv[4],frames);
            Reference reference(argv[2],argv[3],rate,block);reference.reset();
            std::ofstream output(argv[8],std::ios::binary|std::ios::trunc);if(!output)throw std::runtime_error("Cannot create WAV");
            const auto bytes=static_cast<uint32_t>(frames*6);
            output.write("RIFF",4);little(output,36+bytes,4);output.write("WAVEfmt ",8);
            little(output,16,4);little(output,1,2);little(output,2,2);little(output,static_cast<uint32_t>(rate),4);
            little(output,static_cast<uint32_t>(rate*6),4);little(output,6,2);little(output,24,2);output.write("data",4);little(output,bytes,4);
            size_t next=0;double peak=0;
            for(size_t position=0;position<frames;) {
                const auto count=std::min(block,frames-position);
                while(next<sequence.size()&&sequence[next].frame<position+count) {
                    auto event=sequence[next].event;event.offset=static_cast<uint32_t>(sequence[next].frame-position);reference.events.push_back(event);++next;
                }
                reference.process(count);
                for(size_t i=0;i<count;++i)for(float value:{reference.left[i],reference.right[i]}) {
                    if(!std::isfinite(value)||std::abs(value)>1)throw std::runtime_error("Nonfinite or out-of-PCM-range reference");
                    peak=std::max(peak,std::abs(double(value)));
                    little(output,static_cast<uint32_t>(static_cast<int32_t>(std::lrint(value*8388607))),3);
                }
                position+=count;
            }
            output.close();if(!output)throw std::runtime_error("WAV write failed");
            if(peak<1e-8)throw std::runtime_error("Silent reference");
            std::cout<<"RENDERED peak="<<peak<<'\n';return 0;
        }
        if(mode=="bench"&&(argc==10||argc==11)) {
            const auto rate=number(argv[4],44100,48000),block=number(argv[5],1,65536),voices=number(argv[6],0,16);
            const auto seconds=number(argv[7],1,600),trials=number(argv[8],1,30);
            const auto firstNote=argc==11?number(argv[10],0,127):48;
            if(voices&&firstNote+voices-1>127)throw std::runtime_error("Requested note range exceeds MIDI127");
            Reference reference(argv[2],argv[3],rate,block);
            std::ofstream report(argv[9]);if(!report)throw std::runtime_error("Cannot create report");
            report<<"{\"engine\":\"ostirus-core-2.2.30\",\"model\":\"TI2\",\"rate\":"<<rate<<",\"block\":"<<block<<",\"voices_requested\":"<<voices<<",\"seconds\":"<<seconds<<",\"first_note\":"<<firstNote<<",\"trials\":[";
            for(size_t trial=0;trial<trials;++trial) {
                reference.reset();
                for(size_t i=0;i<voices;++i)reference.events.emplace_back(synthLib::MidiEventSource::Host,0x90,static_cast<uint8_t>(firstNote+i),100);
                reference.renderSilence(rate);
                const auto cpuStart=std::clock();const auto start=std::chrono::steady_clock::now();double checksum=0;
                for(size_t frame=0;frame<rate*seconds;) {
                    const auto count=std::min(block,rate*seconds-frame);reference.process(count);
                    checksum+=reference.left[0]+reference.right[count-1];frame+=count;
                }
                const auto wallEnd=std::chrono::steady_clock::now();const auto cpuEnd=std::clock();
                const double cpu=double(cpuEnd-cpuStart)/CLOCKS_PER_SEC,wall=std::chrono::duration<double>(wallEnd-start).count();
                double peak=0;for(const auto* channel:{&reference.left,&reference.right})for(float v:*channel)peak=std::max(peak,std::abs(double(v)));
                if(!std::isfinite(checksum)||(voices&&peak<1e-8))throw std::runtime_error("Silent/nonfinite reference benchmark");
                if(trial)report<<',';
                report<<"{\"cpu_seconds\":"<<cpu<<",\"wall_seconds\":"<<wall<<",\"core_percent\":"<<cpu/seconds*100<<",\"peak_final_block\":"<<peak<<",\"checksum\":"<<checksum<<'}';
            }
            report<<"]}\n";report.close();if(!report)throw std::runtime_error("Report write failed");return 0;
        }
        throw std::runtime_error("Invalid arguments");
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
