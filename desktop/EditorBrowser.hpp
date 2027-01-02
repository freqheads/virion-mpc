#pragma once

#include "DesktopBrowser.hpp"
#include "DesktopPaths.hpp"
#include "vstgui/lib/controls/ctextedit.h"
#include "vstgui/lib/controls/cbuttons.h"
#include "vstgui/lib/controls/coptionmenu.h"
#include "vstgui/lib/controls/ctextlabel.h"
#include "vstgui/lib/cfileselector.h"
#include "vstgui/uidescription/icontroller.h"

namespace virion::desktop {

template<class Owner>
class EditorBrowser final : public VSTGUI::IController {
public:
    explicit EditorBrowser(Owner& owner) : owner_(owner) {}

    VSTGUI::CView* verifyView(VSTGUI::CView* view, const VSTGUI::UIAttributes&,
                              const VSTGUI::IUIDescription*) override {
        auto* control = dynamic_cast<VSTGUI::CControl*>(view);
        if (!control) return view;
        control->setListener(this);
        switch (control->getTag()) {
        case 3001:
            search_ = dynamic_cast<VSTGUI::CTextEdit*>(control);
            if (search_) {
                search_->setText(owner_.browserSettings().search.c_str());
                search_->setPlaceholderString("Search presets...");
            }
            break;
        case 3002: list_ = dynamic_cast<VSTGUI::COptionMenu*>(control); break;
        case 3005:
            category_ = dynamic_cast<VSTGUI::COptionMenu*>(control);
            if (category_) {
                for (const auto* title : browserCategories) category_->addEntry(title);
                category_->setCurrent(int32_t(owner_.browserSettings().category));
            }
            break;
        case 3012: status_ = dynamic_cast<VSTGUI::CTextLabel*>(control); break;
        default:
            if (control->getTag()>=3050 && control->getTag()<3056)
                clearButtons_[unsigned(control->getTag()-3050)]=dynamic_cast<VSTGUI::CTextButton*>(control);
            break;
        }
        refresh();
        return view;
    }

    void valueChanged(VSTGUI::CControl* control) override {
        switch (control->getTag()) {
        case 3001:
            if (search_) {
                auto text = search_->getText().getString();
                if (text.size() > 48) {
                    std::size_t length = 48;
                    while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xc0u) == 0x80u) --length;
                    text.resize(length);
                    search_->setText(text.c_str());
                }
                owner_.browserSettings().search = std::move(text);
                owner_.editorSettingsChanged();
            }
            refresh();
            break;
        case 3002:
            if (list_ && list_->getCurrentIndex() >= 0 && std::size_t(list_->getCurrentIndex()) < matches_.size())
                owner_.selectProgram(matches_[std::size_t(list_->getCurrentIndex())]);
            break;
        case 3005:
            if (category_ && category_->getCurrentIndex() >= 0) {
                auto& settings=owner_.browserSettings();
                if (!settings.selectedCategories && settings.category) settings.selectedCategories=1u<<settings.category;
                const auto selected=unsigned(category_->getCurrentIndex());
                settings.selectedCategories=selected ? settings.selectedCategories^(1u<<selected) : 0u;
                settings.category=0;
                owner_.editorSettingsChanged();
            }
            refresh();
            break;
        case 3006:
            if (control->getValue() > .5f) {
                const auto& program = owner_.currentProgramEntry();
                auto& favorites = owner_.browserSettings().favorites;
                if (!favorites.erase(program.favoriteKey)) favorites.insert(program.favoriteKey);
                owner_.editorSettingsChanged();
                refresh();
            }
            break;
        case 3020: case 3021:
            if (control->getValue()>.5f && !matches_.empty()) {
                const auto found=std::find_if(matches_.begin(),matches_.end(),[&](auto index) {
                    return owner_.programs()[index].favoriteKey==owner_.currentProgramEntry().favoriteKey;
                });
                const auto current=found==matches_.end()?0:std::size_t(found-matches_.begin());
                const auto next=control->getTag()==3020 ? (current+matches_.size()-1)%matches_.size() : (current+1)%matches_.size();
                owner_.selectProgram(matches_[next]);
                refresh();
            }
            break;
        case 3010: case 3011:
            if (control->getValue() > .5f) fileDialog(control, control->getTag() == 3011);
            break;
        default:
            if (control->getTag()>=3050 && control->getTag()<3056 && control->getValue()>.5f) {
                const auto row=unsigned(control->getTag()-3050);
                if (pendingClear_==int(row)) {owner_.clearMatrixRow(row);pendingClear_=-1;}
                else pendingClear_=int(row);
                for(unsigned i=0;i<6;++i) if(clearButtons_[i])
                    clearButtons_[i]->setTitle((std::string(pendingClear_==int(i)?"Confirm clear row ":"Clear row ")+std::to_string(i+1)).c_str());
            }
            break;
        }
    }

private:
    void refresh() {
        if(category_) {
            const auto& settings=owner_.browserSettings();
            const auto mask=settings.selectedCategories ? settings.selectedCategories : settings.category ? 1u<<settings.category : 0u;
            for(unsigned index=0;index<std::size(browserCategories);++index)
                if(auto* entry=category_->getEntry(int(index))) entry->setChecked(index ? (mask&(1u<<index))!=0 : mask==0);
        }
        if (!list_) return;
        matches_ = browserMatches(owner_.programs(), owner_.browserSettings());
        list_->removeAllEntry();
        for (const auto index : matches_) {
            const auto& program = owner_.programs()[index];
            const bool favorite = owner_.browserSettings().favorites.count(program.favoriteKey) != 0;
            list_->addEntry((favorite ? "* " : "") + program.name);
        }
        list_->setMouseEnabled(!matches_.empty());
        if (!matches_.empty()) {
            const auto found=std::find_if(matches_.begin(),matches_.end(),[&](auto index) {
                return owner_.programs()[index].favoriteKey==owner_.currentProgramEntry().favoriteKey;
            });
            list_->setCurrent(found==matches_.end()?0:int(found-matches_.begin()));
        }
        list_->invalid();
        if (status_) {
            status_->setText((std::to_string(matches_.size()) + " matching presets").c_str());
            status_->invalid();
        }
    }

    void fileDialog(VSTGUI::CControl* control, bool save) {
        auto* selector = VSTGUI::CNewFileSelector::create(control->getFrame(),
            save ? VSTGUI::CNewFileSelector::kSelectSaveFile : VSTGUI::CNewFileSelector::kSelectFile);
        if (!selector) return;
        selector->setTitle(save ? "Save Virion Patch" : "Load Virion Patch");
        selector->addFileExtension(VSTGUI::CFileExtension("Virion Patch", "virion"));
        selector->setDefaultExtension(VSTGUI::CFileExtension("Virion Patch", "virion"));
        selector->setDefaultSaveName("My Patch.virion");
        const auto folder = userPresetFolder();
        if (!folder.empty()) selector->setInitialDirectory(folder.u8string().c_str());
        if (selector->runModal() && selector->getNumSelectedFiles() > 0) {
            auto path = std::filesystem::u8path(selector->getSelectedFile(0));
            if (save && path.extension().empty()) path += ".virion";
            const bool succeeded = save ? owner_.savePatchFile(path) : owner_.loadPatchFile(path);
            if (status_) {
                const auto message = succeeded ? std::string(save ? "Saved: " : "Loaded: ") + path.filename().u8string() :
                    "Could not load/save patch; check file permissions and required TI2 resources";
                status_->setText(message.c_str());
                status_->invalid();
            }
        }
        selector->forget();
    }

    Owner& owner_;
    std::array<VSTGUI::CTextButton*,6> clearButtons_{};
    int pendingClear_=-1;
    VSTGUI::CTextEdit* search_ = nullptr;
    VSTGUI::COptionMenu* list_ = nullptr;
    VSTGUI::COptionMenu* category_ = nullptr;
    VSTGUI::CTextLabel* status_ = nullptr;
    std::vector<std::size_t> matches_;
};

} // namespace virion::desktop
