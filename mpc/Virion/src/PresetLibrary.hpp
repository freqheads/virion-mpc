#pragma once
#include "../../../include/virion/preset_io.hpp"
#include <filesystem>
#include <cctype>

struct VirionPresetEntry {
    std::string name;
    std::array<unsigned,2> categories{};
    bool user=false;
    virion::VirusPerformance performance{};
};
struct VirionPresetLibrary {
    inline static constexpr size_t patchesPerFactoryBank=128;
    inline static constexpr size_t factoryCount=2*patchesPerFactoryBank;
    std::vector<VirionPresetEntry> entries;
    std::array<std::vector<int>,25> categories;
    size_t rejectedFiles=0,userCount=0;
    std::string userDirectory;
    inline static constexpr std::array<const char*,23> categoryNames{{
        "Uncategorized","Lead","Bass","Pad","Decay","Pluck","Acid","Classic",
        "Arpeggiator","Effects","Drums","Percussion","Input","Vocoder",
        "Favourite 1","Favourite 2","Favourite 3","Organ","Piano","String","FM","Digital","Atomizer"}};
    static unsigned categoryCode(const VirionPresetEntry& entry) {
        for(const auto code:entry.categories)if(code>0 && code<categoryNames.size())return code;
        return 0;
    }
    static std::string categoryName(const VirionPresetEntry& entry){return categoryNames[categoryCode(entry)];}
    static std::string hostName(const VirionPresetEntry& entry) {
        const auto category=categoryCode(entry);
        const auto start=entry.user && entry.name.rfind("USER: ",0)!=0?entry.name.rfind(": ")+2:6;
        return std::string(category?categoryNames[category]:"Other")+" / "+entry.name.substr(start);
    }
    void load() {load([](size_t,const VirionPresetEntry&,const virion::Patch&){});}
    template<class Visitor> void load(Visitor&& visit) {
        for(int bank=1;bank<=2;++bank) {
            const auto path=mpc::contentPath("Presets/EDM-Soundbank-"+std::to_string(bank)+".mid");
            if(!loadFile(path,false,bank,visit))throw std::runtime_error("Missing or invalid EDM bank: "+path);
        }
        namespace fs=std::filesystem;
        const fs::path folder(mpc::pluginFolder());
        if(folder.parent_path().filename()=="VST2 Plugins") {
            const auto directory=folder.parent_path().parent_path()/"Virion";
            userDirectory=directory.string();std::error_code error;
            fs::create_directory(directory,error);error.clear();
            std::vector<fs::path> files;
            for(fs::directory_iterator it(directory,fs::directory_options::skip_permission_denied,error),end;!error && it!=end;it.increment(error)) {
                if(it->is_symlink(error) || !it->is_regular_file(error)){error.clear();continue;}
                const auto ext=extension(it->path());
                if(ext==".syx" || ext==".sysex" || ext==".mid" || ext==".midi" || ext==".virion")files.push_back(it->path());
            }
            std::sort(files.begin(),files.end());
            // Keep existing SysEx/MIDI program numbers when native files are added.
            std::stable_partition(files.begin(),files.end(),[](const fs::path& file){return extension(file)!=".virion";});
            for(const auto& file:files) {
                const auto size=fs::file_size(file,error);
                if(error || size>8*1024*1024)++rejectedFiles;
                else if(extension(file)==".virion") {
                    std::ifstream input(file,std::ios::binary);virion::Patch patch;
                    if(entries.size()>=8192 || !input || !virion::loadPreset(input,patch))++rejectedFiles;
                    else addEntry({"USER: "+file.stem().string(),{},true},patch,visit);
                } else if(!loadFile(file.string(),true,0,visit))++rejectedFiles;
                error.clear();
            }
        }
        for(auto& group:categories)std::stable_sort(group.begin(),group.end(),[&](int a,int b){return hostName(entries[size_t(a)])<hostName(entries[size_t(b)]);});
    }
private:
    static std::string extension(const std::filesystem::path& file) {
        auto ext=file.extension().string();
        for(auto& ch:ext)ch=char(std::tolower(static_cast<unsigned char>(ch)));
        return ext;
    }
    template<class Visitor> void addEntry(VirionPresetEntry entry,const virion::Patch& patch,Visitor& visit) {
        const int index=int(entries.size());
        entries.push_back(std::move(entry));
        const auto& preset=entries.back();
        visit(size_t(index),preset,patch);
        categories[0].push_back(index);
        if(preset.user){categories[1].push_back(index);++userCount;}
        const auto a=preset.categories[0],b=preset.categories[1];bool classified=false;
        if(a>0 && a<23){categories[a+2].push_back(index);classified=true;}
        if(b>0 && b<23 && b!=a){categories[b+2].push_back(index);classified=true;}
        if(!classified)categories[2].push_back(index);
    }
    template<class Visitor> bool loadFile(const std::string& path,bool user,int bank,Visitor& visit) {
        std::ifstream input(path,std::ios::binary);virion::VirusBank data;
        if(!input || !virion::loadVirusBank(input,data) || data.patches.empty() || (!user && data.patches.size()!=patchesPerFactoryBank))return false;
        for(size_t i=0;i<data.patches.size();++i) {
            if(entries.size()>=8192)return false;
            const auto& source=data.patches[i];
            char prefix[16];std::snprintf(prefix,sizeof(prefix),"%d:%03u ",bank,unsigned(i+1));
            const auto name=user?"USER "+std::filesystem::path(path).stem().string().substr(0,12)+": "+source.name():std::string(prefix)+source.name();
            const auto imported=virion::importVirusSingle(source);
            addEntry({name,{{source.parameters[251],source.parameters[252]}},user,imported.performance},imported.patch,visit);
        }
        return true;
    }
};
