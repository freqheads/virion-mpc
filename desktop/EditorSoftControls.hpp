#pragma once
#include "vstgui/lib/controls/ctextedit.h"
#include "vstgui/lib/cvstguitimer.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/controls/ctextlabel.h"
#include "vstgui/uidescription/icontroller.h"

namespace virion::desktop {
// Gestures bind once to a canonical sound/MIDI parameter. A program or mode
// change during a drag cannot redirect an already-started automation gesture.
template<class Owner>
class EditorSoftControls final : public VSTGUI::IController {
public:
    explicit EditorSoftControls(Owner& owner) : owner_(owner) {
        timer_=VSTGUI::makeOwned<VSTGUI::CVSTGUITimer>([this](VSTGUI::CVSTGUITimer*) {
            if (revision_ != owner_.plotRevision()) refresh();
        },50);
    }
    ~EditorSoftControls() override {
        for (auto& target : gestures_) if (target >= 0) owner_.endEdit(unsigned(target));
    }
    VSTGUI::CView* verifyView(VSTGUI::CView* view, const VSTGUI::UIAttributes&,
                             const VSTGUI::IUIDescription*) override {
        if (auto* control = dynamic_cast<VSTGUI::CControl*>(view)) {
            const auto tag = control->getTag();
            for (unsigned slot = 0; slot < 3; ++slot) {
                if (tag == 4000 + int(slot)) { knobs_[slot] = control; control->setListener(this); }
                if (tag == 4100 + int(slot)) labels_[slot] = dynamic_cast<VSTGUI::CTextLabel*>(control);
                if (tag == 4200 + int(slot)) readouts_[slot] = dynamic_cast<VSTGUI::CTextLabel*>(control);
                if (tag == 4300 + int(slot)) {
                    names_[slot] = dynamic_cast<VSTGUI::CTextEdit*>(control);
                    control->setListener(this);
                    if (names_[slot]) names_[slot]->setText(owner_.browserSettings().softNames[slot].c_str());
                }
            }
        }
        refresh();
        return view;
    }
    void controlBeginEdit(VSTGUI::CControl* control) override {
        const int slot = control->getTag() - 4000;
        if (slot < 0 || slot >= 3) return;
        gestures_[unsigned(slot)] = owner_.softParameter(unsigned(slot));
        if (gestures_[unsigned(slot)] >= 0) owner_.beginEdit(unsigned(gestures_[unsigned(slot)]));
    }
    void controlEndEdit(VSTGUI::CControl* control) override {
        const int slot = control->getTag() - 4000;
        if (slot < 0 || slot >= 3) return;
        auto& target = gestures_[unsigned(slot)];
        if (target >= 0) owner_.endEdit(unsigned(target));
        target = -1;
        refresh();
    }
    void valueChanged(VSTGUI::CControl* control) override {
        const int name = control->getTag() - 4300;
        if (name >= 0 && name < 3 && names_[unsigned(name)]) {
            auto text = names_[unsigned(name)]->getText().getString();
            if (text.size() > 31) {
                std::size_t length = 31;
                while (length && (static_cast<unsigned char>(text[length]) & 0xc0u) == 0x80u) --length;
                text.resize(length);
            }
            owner_.browserSettings().softNames[unsigned(name)] = text;
            owner_.editorSettingsChanged();
            names_[unsigned(name)]->setText(text.c_str());
            refresh();
            return;
        }
        const int slot = control->getTag() - 4000;
        if (slot < 0 || slot >= 3) return;
        const auto target = gestures_[unsigned(slot)];
        // Changes require a real gesture; idle/readback values never write sound.
        if (target >= 0 && target == owner_.softParameter(unsigned(slot)))
            owner_.editSoftParameter(unsigned(slot), unsigned(target), control->getValueNormalized());
        refresh();
    }
private:
    void refresh() {
        for (unsigned slot = 0; slot < 3; ++slot) {
            const auto target = owner_.softParameter(slot);
            if (knobs_[slot]) {
                if (gestures_[slot] < 0) knobs_[slot]->setValueNormalized(target >= 0 ? owner_.getParamNormalized(unsigned(target)) : 0.);
                knobs_[slot]->setMouseEnabled(target >= 0);
                knobs_[slot]->setAlphaValue(target >= 0 ? 1.f : .35f);
                knobs_[slot]->invalid();
            }
            if (names_[slot] && (!names_[slot]->getFrame() || names_[slot]->getFrame()->getFocusView()!=names_[slot]))
                names_[slot]->setText(owner_.browserSettings().softNames[slot].c_str());
            if (labels_[slot]) { labels_[slot]->setText(owner_.softCaption(slot).c_str()); labels_[slot]->invalid(); }
            if (readouts_[slot]) { readouts_[slot]->setText(owner_.softReadout(slot).c_str()); readouts_[slot]->invalid(); }
        }
        revision_ = owner_.plotRevision();
    }
    Owner& owner_;
    VSTGUI::SharedPointer<VSTGUI::CVSTGUITimer> timer_;
    std::array<VSTGUI::CControl*, 3> knobs_{};
    std::array<VSTGUI::CTextLabel*, 3> labels_{}, readouts_{};
    std::array<VSTGUI::CTextEdit*, 3> names_{};
    std::array<int, 3> gestures_{{-1,-1,-1}};
    std::uint64_t revision_ = 0;
};
} // namespace virion::desktop
