#include "../EditorBrowser.hpp"
#include "../EditorSoftControls.hpp"
#include "vstgui/lib/controls/cknob.h"
#include "vstgui/lib/controls/cbuttons.h"
#include "vstgui/uidescription/uiattributes.h"
#include "vstgui/lib/vstguiinit.h"
#if MAC
#include <CoreFoundation/CoreFoundation.h>
#elif WINDOWS
#include <windows.h>
#include <objbase.h>
#endif
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Owner {
    virion::desktop::BrowserSettings settings;
    std::vector<virion::desktop::Program> library{
        {"Bright Pad", {}, {{3, 0}}, "factory:pad", false},
        {"USER Bass", {}, {{2, 0}}, "user:bass", true}
    };
    std::size_t selected = 0;
    unsigned selections = 0,clears=0,cleared=9;
    unsigned edits=0,begins=0,ends=0;
    std::uint64_t revision=0;
    int target=10000;
    double value=.25;
    std::uint64_t plotRevision()const {return revision;}
    int softParameter(unsigned slot)const {return slot==0?target:-1;}
    double getParamNormalized(unsigned)const {return value;}
    void beginEdit(unsigned){++begins;}
    void endEdit(unsigned){++ends;}
    void editSoftParameter(unsigned,unsigned,double next){value=next;++edits;++revision;}
    std::string softCaption(unsigned slot)const {return settings.softNames[slot].empty()?"Patch Volume":settings.softNames[slot];}
    std::string softReadout(unsigned)const {return std::to_string(value);}
    void editorSettingsChanged(){++revision;}
    auto& browserSettings() { return settings; }
    const auto& programs() const { return library; }
    const auto& currentProgramEntry() const { return library[selected]; }
    void selectProgram(std::size_t index) { selected = index; ++selections; }
    void clearMatrixRow(unsigned row){++clears;cleared=row;}
    bool savePatchFile(const std::filesystem::path&) const { return false; }
    bool loadPatchFile(const std::filesystem::path&) { return false; }
};
}

int main() {
    using namespace VSTGUI;
    // Match VSTGUI's own unit-test platform bootstrap before creating fonts,
    // gradients or controls. Destroy every widget before shutting it down.
    struct Platform {
        Platform() {
#if MAC
            VSTGUI::init(CFBundleGetMainBundle());
#elif WINDOWS
            CoInitialize(nullptr);
            VSTGUI::init(GetModuleHandle(nullptr));
#else
            VSTGUI::init(nullptr);
#endif
        }
        ~Platform() {
            VSTGUI::exit();
#if WINDOWS
            CoUninitialize();
#endif
        }
    } platform;
    Owner owner;
    virion::desktop::EditorBrowser<Owner> browser(owner);
    UIAttributes attributes;
    auto search = owned(new CTextEdit(CRect(0, 0, 200, 28), nullptr, 3001));
    auto matches = owned(new COptionMenu(CRect(0, 0, 200, 28), nullptr, 3002));
    auto category = owned(new COptionMenu(CRect(0, 0, 200, 28), nullptr, 3005));
    auto star = owned(new CTextButton(CRect(0, 0, 80, 28), nullptr, 3006, "Star"));
    browser.verifyView(search, attributes, nullptr);
    browser.verifyView(matches, attributes, nullptr);
    browser.verifyView(category, attributes, nullptr);
    browser.verifyView(star, attributes, nullptr);
    require(matches->getNbEntries() == 2, "Native match menu receives the actual catalog");
    category->setCurrent(1);
    browser.valueChanged(category);
    require(matches->getNbEntries() == 1, "User category refreshes the native match menu");
    matches->setCurrent(0);
    browser.valueChanged(matches);
    require(owner.selected == 1 && owner.selections == 1, "A filtered row selects its original program identity");
    search->setText("Bright");
    browser.valueChanged(search);
    require(matches->getNbEntries() == 0 && !matches->getMouseEnabled(), "Empty intersections disable selection");
    category->setCurrent(0);
    browser.valueChanged(category);
    require(matches->getNbEntries() == 1, "Search remains active when the category changes");
    matches->setCurrent(0);
    browser.valueChanged(matches);
    require(owner.selected == 0, "The first filtered result remains selectable");
    star->setValue(1.f);
    browser.valueChanged(star);
    require(owner.settings.favorites.count("factory:pad") == 1, "Star toggles the current sound");
    search->setText(UTF8String(std::string(80, 'a')));
    browser.valueChanged(search);
    require(owner.settings.search.size() == 48 && search->getText().getString().size() == 48,
            "Search input and persisted query use the same bounded text");
    search->setText("");
    browser.valueChanged(search);
    auto next=owned(new CTextButton(CRect(0,0,40,28),nullptr,3021,">"));
    next->setValue(1.f); browser.valueChanged(next);
    require(owner.selected==1,"Next steps through filtered preset identities");
    auto previous=owned(new CTextButton(CRect(0,0,40,28),nullptr,3020,"<"));
    previous->setValue(1.f); browser.valueChanged(previous);
    require(owner.selected==0,"Previous steps through filtered preset identities");
    auto clear=owned(new CTextButton(CRect(0,0,160,28),nullptr,3052,"Clear row 3"));
    browser.verifyView(clear,attributes,nullptr);
    clear->setValue(1.f); browser.valueChanged(clear);
    require(owner.clears==0,"Matrix row clearing requires confirmation");
    browser.valueChanged(clear);
    require(owner.clears==1 && owner.cleared==2,"Confirmed clearing targets the selected matrix row");
    virion::desktop::EditorSoftControls<Owner> soft(owner);
    auto knob=owned(new CKnob(CRect(0,0,50,50),nullptr,4000,nullptr,nullptr));
    auto caption=owned(new CTextLabel(CRect(0,0,200,24),"",nullptr));
    auto name=owned(new CTextEdit(CRect(0,0,200,24),nullptr,4300));
    soft.verifyView(knob,attributes,nullptr);
    caption->setTag(4100);
    soft.verifyView(caption,attributes,nullptr);
    soft.verifyView(name,attributes,nullptr);
    require(knob->getMouseEnabled() && knob->getValueNormalized()==.25,"Soft Knob receives current target readback");
    knob->setValueNormalized(.75);
    soft.valueChanged(knob);
    require(owner.edits==0,"A soft readback without a gesture cannot alter sound");
    soft.controlBeginEdit(knob);
    knob->setValueNormalized(.75);
    soft.valueChanged(knob);
    require(owner.edits==1 && owner.value==.75 && owner.begins==1,"Soft gesture edits the canonical host target");
    owner.target=10001;
    knob->setValueNormalized(.5);
    soft.valueChanged(knob);
    require(owner.edits==1,"A changed assignment cannot redirect an active soft gesture");
    soft.controlEndEdit(knob);
    require(owner.ends==1,"Soft host gestures remain balanced when retargeted");
    owner.target=-1;
    soft.verifyView(knob,attributes,nullptr);
    require(!knob->getMouseEnabled(),"Unavailable soft targets disable the dial");
    name->setText("Brightness");
    soft.valueChanged(name);
    require(owner.settings.softNames[0]=="Brightness" && caption->getText()=="Brightness","Custom soft captions update immediately");
    std::cout << "PASS soft gestures, retargeting, readback, custom captions; native editor search/category callbacks, filtered program selection, favorites and bounded text\n";
}
