// Export actual SDK state chunks, preserving the existing program indices.
#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include <filesystem>
#include <iomanip>
#include <iostream>

int main(int argc,char** argv) {
    if(argc!=2)return 2;
    const std::filesystem::path out(argv[1]);std::filesystem::create_directories(out);
    auto plugin=std::make_unique<Virion>();VirionPresetLibrary library;library.load();
    if(library.entries.size()!=size_t(plugin->numPrograms()))return 3;
    std::ofstream metadata(out/"catalog.json");metadata<<"[\n";
    for(int index=0;index<plugin->numPrograms();++index) {
        plugin->setProgram(index);plugin->reset();
        std::array<float,kParamCount> expected{};
        for(const int p:kEditableParameters)expected[size_t(p)]=plugin->get(p);
        const auto chunk=plugin->savePresetState();
        plugin->set(0,0);
        if(!plugin->internalLoadState(chunk.data(),chunk.size(),false))return 4;
        plugin->reset();
        for(const int p:kEditableParameters)if(std::abs(plugin->get(p)-expected[size_t(p)])>1e-5f*(1+std::abs(expected[size_t(p)])))return 5;
        const auto filename=std::to_string(index)+".state";
        std::ofstream state(out/filename,std::ios::binary);state.write(reinterpret_cast<const char*>(chunk.data()),std::streamsize(chunk.size()));
        if(!state)return 6;
        if(index)metadata<<",\n";
        const auto& entry=library.entries[size_t(index)];
        metadata<<"{\"index\":"<<index<<",\"name\":"<<std::quoted(entry.name)<<",\"program\":"<<std::quoted(plugin->programName(index))
                <<",\"category\":"<<std::quoted(VirionPresetLibrary::categoryName(entry))<<",\"state\":"<<std::quoted(filename)<<"}";
    }
    metadata<<"\n]\n";
    std::cout<<"PASS: "<<plugin->numPrograms()<<" preset state chunks exported and reloaded with all native values preserved\n";
}
