// Optional reference metadata only. Never linked into native Virion playback.
#include "virusLib/device.h"
#include "synthLib/device.h"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
int main(int argc,char** argv) {
 try {
  if(argc!=2)throw std::runtime_error("Usage: ti2-reference-info firmware.bin");
  synthLib::DeviceCreateParams params;params.romName=argv[1];
  std::ifstream input(argv[1],std::ios::binary);if(!input)throw std::runtime_error("Cannot read firmware");
  params.romData.assign(std::istreambuf_iterator<char>(input),{});
  params.hostSamplerate=params.preferredSamplerate=48000;
  params.customData=static_cast<uint32_t>(virusLib::DeviceModel::TI2);
  virusLib::Device device(params,false);device.setNonRealtime(true);
  if(!device.isValid()||!device.setSamplerate(48000))throw std::runtime_error("TI2 initialization failed");
  std::cout<<"VIRION_REFERENCE_INFO {\"model\":\"TI2\",\"sample_rate\":"<<device.getSamplerate()
   <<",\"midi_to_output_latency_frames\":"<<device.getInternalLatencyMidiToOutput()
   <<",\"input_to_output_latency_frames\":"<<device.getInternalLatencyInputToOutput()
   <<",\"extra_latency_frames\":"<<device.getExtraLatencySamples()
   <<",\"jit\":"<<(dsp56k::g_useJIT?"true":"false")<<"}\n";
  return 0;
 } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
