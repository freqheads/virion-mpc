#pragma once

#include "DesktopPlots.hpp"
#include "vstgui/lib/cview.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/cgraphicspath.h"

namespace virion::desktop {

template<class Owner>
class EditorPlot final : public VSTGUI::CView {
public:
    EditorPlot(Owner& owner, PlotKind kind, unsigned index)
        : VSTGUI::CView(VSTGUI::CRect(0, 0, 280, 116)), owner_(owner), kind_(kind), index_(index) {
        setWantsIdle(true);
        setMouseEnabled(false);
    }

    void onIdle() override {
        if (revision_ != owner_.plotRevision()) invalid();
    }

    void draw(VSTGUI::CDrawContext* context) override {
        if (revision_ != owner_.plotRevision()) {
            try { data_ = makePlot(owner_.plotPatch(), owner_.plotContent(), owner_.plotEngine(), kind_, index_, owner_.plotSourceMask()); }
            catch (...) { data_ = {}; }
            revision_ = owner_.plotRevision();
        }
        auto bounds = getViewSize();
        context->setFillColor(VSTGUI::CColor(20, 23, 29));
        context->drawRect(bounds, VSTGUI::kDrawFilled);
        context->setFrameColor(VSTGUI::CColor(55, 61, 72));
        context->setLineWidth(1.);
        context->drawLine({bounds.left, bounds.getCenter().y}, {bounds.right, bounds.getCenter().y});
        bounds.inset(4., 4.);
        for (const auto& line : data_.lines) {
            if (line.levels.size() < 2) continue;
            auto path = VSTGUI::owned(context->createGraphicsPath());
            if (!path) continue;
            for (std::size_t point = 0; point < line.levels.size(); ++point) {
                const VSTGUI::CPoint position(bounds.left + bounds.getWidth() * point / double(line.levels.size() - 1),
                    bounds.bottom - bounds.getHeight() * std::clamp(double(line.levels[point]), 0., 1.));
                if (point == 0) path->beginSubpath(position); else path->addLine(position);
            }
            context->setFrameColor(line.highlighted ? VSTGUI::CColor(255, 41, 74) : VSTGUI::CColor(88, 96, 112));
            context->setLineWidth(line.highlighted ? 1.75 : .75);
            context->drawGraphicsPath(path, VSTGUI::CDrawContext::kPathStroked);
        }
        if (!data_.available) {
            context->setFont(VSTGUI::kNormalFontSmall);
            context->setFontColor(VSTGUI::CColor(190, 190, 198));
            context->drawString("Required resources unavailable", bounds);
        }
        setDirty(false);
    }

private:
    Owner& owner_;
    PlotKind kind_;
    unsigned index_;
    std::uint64_t revision_ = std::numeric_limits<std::uint64_t>::max();
    PlotData data_;
};

} // namespace virion::desktop
