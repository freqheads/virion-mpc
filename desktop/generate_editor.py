"""Generate Virion's tabbed VSTGUI editor from its maintained MPC sound schema."""

import argparse
import json
from pathlib import Path
import xml.etree.ElementTree as ET

from generate_parameters import ROOT, choice_labels, visible, contextual_bindings, parameter_name


PAGES = ("Synth", "Filters", "Envelopes", "LFOs", "Matrix", "Arpeggiator", "Effects", "Settings")


def page_for(parameter):
    field = parameter.get("expression", parameter["id"])
    if field.startswith("effects."): return "Effects"
    if field.startswith("arpeggiator."): return "Arpeggiator"
    if field.startswith(("tiModulation.slots", "modulationMatrix", "matrixMode")): return "Matrix"
    if "lfo" in field.lower(): return "LFOs"
    if any(word in field.lower() for word in ("envelope", "amplitude")): return "Envelopes"
    if "filter" in field.lower() or field.startswith(("cutoff", "resonance")): return "Filters"
    if field.startswith("tiModulation.soft"): return "Settings"
    return "Synth"


def generate():
    schema = json.loads((ROOT / "mpc/Virion/parameters.json").read_text())
    contextual = contextual_bindings(schema)
    root = ET.Element("vstgui-ui-description", version="1")
    colors = ET.SubElement(root, "colors")
    for name, value in (("Background", "#131519ff"), ("Panel", "#22262dff"),
                        ("Text", "#f1f1f3ff"), ("Border", "#484c55ff"), ("Accent", "#ff294aff")):
        ET.SubElement(colors, "color", name=name, rgba=value)
    bitmaps = ET.SubElement(root, "bitmaps")
    ET.SubElement(bitmaps, "bitmap", {"name": "Logo", "path": "virion-ui-logo.png", "scale-factor": "8"})
    tags = ET.SubElement(root, "control-tags")
    for name, tag in (("Preset", 1000), ("Page", 2000), ("Search", 3001), ("Matches", 3002),
                      ("Category", 3005), ("Favorite", 3006), ("Load", 3010), ("Save", 3011), ("Status", 3012), ("Previous",3020), ("Next",3021)):
        ET.SubElement(tags, "control-tag", name=name, tag=str(tag))
    for row in range(6):
        ET.SubElement(tags,"control-tag",name="ClearRow"+str(row),tag=str(3050+row))
    for slot in range(3):
        for prefix, base in (("Soft",4000),("SoftCaption",4100),("SoftReadout",4200),("SoftName",4300)):
            ET.SubElement(tags,"control-tag",name=prefix+str(slot),tag=str(base+slot))
    for index, parameter in enumerate(schema):
        if ("expression" in parameter or index in contextual) and visible(parameter):
            ET.SubElement(tags, "control-tag", name=f"p{index}", tag=str(10000 + index))

    def view(parent, kind, origin, size, **attributes):
        return ET.SubElement(parent, "view", {"class": kind, "origin": origin, "size": size,
            **{key.replace("_", "-"): value for key, value in attributes.items()}})

    common = {"back_color": "Panel", "font_color": "Text", "frame_color": "Border", "font": "~ NormalFont",
              "style_3D_in": "false", "style_3D_out": "false", "transparent": "false"}
    main = ET.SubElement(root, "template", {"name": "view", "class": "CViewContainer", "size": "960, 760",
        "origin": "0, 0", "background-color": "Background", "transparent": "false"})
    view(main, "CView", "14, 4", "270, 90", bitmap="Logo", transparent="true")
    view(main, "CTextLabel", "306, 14", "616, 24", title="FREQHEADS  /  NATIVE DESKTOP SYNTHESIZER",
         text_alignment="left", **common)
    view(main, "COptionMenu", "306, 48", "616, 30", control_tag="Preset", **common)
    view(main, "CSegmentButton", "18, 104", "924, 34", control_tag="Page", segment_names=",".join(PAGES),
         style="horizontal", text_color="Text", text_color_highlighted="Accent", frame_color="Border")
    browser = view(main, "CViewContainer", "0, 144", "960, 610", sub_controller="PresetBrowser", background_color="Background")
    view(browser, "CTextEdit", "18, 8", "216, 30", control_tag="Search", immediate_text_change="true", **common)
    view(browser, "COptionMenu", "288, 8", "308, 30", control_tag="Matches", **common)
    view(browser, "COptionMenu", "650, 8", "198, 30", control_tag="Category", **common)
    view(browser, "CTextButton", "858, 8", "84, 30", control_tag="Favorite", title="Star", kick_style="true",
         text_color="Text", text_color_highlighted="Accent", frame_color="Border")
    for title,tag,x in (("<","Previous",244),(">","Next",602)):
        view(browser,"CTextButton",f"{x}, 8","38, 30",control_tag=tag,title=title,kick_style="true",text_color="Text",frame_color="Border")
    view(main, "UIViewSwitchContainer", "18, 202", "924, 506", template_names=",".join(PAGES),
         template_switch_control="Page", animation_time="0", background_color="Background")
    files = view(browser, "CViewContainer", "0, 570", "960, 40", background_color="Background")
    view(files, "CTextButton", "18, 3", "94, 28", control_tag="Load", title="Load Patch", kick_style="true",
         text_color="Text", text_color_highlighted="Accent", frame_color="Border")
    view(files, "CTextButton", "122, 3", "94, 28", control_tag="Save", title="Save Patch", kick_style="true",
         text_color="Text", text_color_highlighted="Accent", frame_color="Border")
    view(files, "CTextLabel", "230, 3", "712, 28", control_tag="Status", title="Native .virion patches / DAW project recall",
         text_alignment="left", style_no_frame="true", **common)
    groups = {page: [] for page in PAGES}
    for index, parameter in enumerate(schema):
        if ("expression" in parameter or index in contextual) and visible(parameter): groups[page_for(parameter)].append((index, parameter))
    for page in PAGES:
        template = ET.SubElement(root, "template", {"name": page, "class": "CViewContainer", "origin": "0, 0",
            "size": "924, 526", "background-color": "Background"})
        plots = {
            "Synth": [("Oscillator " + str(i + 1), "PlotSource" + str(i)) for i in range(3)],
            "Filters": [("Filter " + str(i + 1), "PlotFilter" + str(i)) for i in range(2)],
            "Envelopes": [(title, "PlotEnvelope" + str(i)) for i, title in enumerate(("Amplitude", "Filter", "Mod Envelope 1", "Mod Envelope 2"))],
            "LFOs": [("LFO " + str(i + 1), "PlotLfo" + str(i)) for i in range(2)],
            "Effects": [("Equalizer response", "PlotEqualizer")],
        }.get(page, [])
        soft_height = 100 if page == "Synth" else 40 if page == "Matrix" else 0
        if page == "Matrix":
            actions=view(template,"CViewContainer","0, 0","924, 40",sub_controller="PresetBrowser",background_color="Background")
            for row in range(6):
                view(actions,"CTextButton",f"{12+row*150}, 4","140, 28",control_tag="ClearRow"+str(row),title="Clear row "+str(row+1),kick_style="true",text_color="Text",frame_color="Border")
        if page == "Synth":
            soft = view(template,"CViewContainer","0, 0","924, 100",sub_controller="SoftControls",background_color="Background")
            for slot in range(3):
                x=12+slot*300
                view(soft,"CTextLabel",f"{x}, 0","280, 22",control_tag="SoftCaption"+str(slot),title="Soft Knob "+str(slot+1),**common)
                view(soft,"CKnob",f"{x}, 26","50, 50",control_tag="Soft"+str(slot),circle_drawing="true",corona_drawing="true",corona_color="Accent",handle_color="Text")
                view(soft,"CTextLabel",f"{x+60}, 27","220, 22",control_tag="SoftReadout"+str(slot),**common)
                view(soft,"CTextEdit",f"{x+60}, 55","220, 24",control_tag="SoftName"+str(slot),**common)
        plot_height = 142 if plots else 0
        height = max(526, ((len(groups[page]) + 1) // 2) * 62 + 14 + plot_height)
        scroll = view(template, "CScrollView", f"0, {soft_height}", f"924, {506-soft_height}", container_size=f"906, {height}",
                      background_color="Background", bordered="false", horizontal_scrollbar="false",
                      vertical_scrollbar="true", scrollbar_background_color="Panel", scrollbar_scroller_color="Accent")
        for index, (title, name) in enumerate(plots):
            width = 894 // len(plots)
            x = 8 + index * width
            view(scroll, "CTextLabel", f"{x}, 4", f"{width - 8}, 22", title=title,
                 text_alignment="left", style_no_frame="true", **common)
            view(scroll, "CView", f"{x}, 28", f"{width - 8}, 108", custom_view_name=name)
        for position, (index, parameter) in enumerate(groups[page]):
            x, y = 12 + 450 * (position % 2), plot_height + 8 + 62 * (position // 2)
            title = parameter_name(parameter,index)
            if parameter.get("unit"): title += " (" + parameter["unit"] + ")"
            view(scroll, "CTextLabel", f"{x}, {y}", "426, 22", title=title, text_alignment="left",
                 style_no_frame="true", **common)
            view(scroll, "COptionMenu" if choice_labels(parameter) else "CTextEdit", f"{x}, {y + 24}",
                 "426, 28", control_tag=f"p{index}", text_alignment="left", **common)
    ET.indent(root)
    return '<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(root, encoding="unicode") + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    destination = ROOT / "desktop/virion.uidesc"
    generated = generate()
    if args.check:
        if not destination.exists() or destination.read_text() != generated:
            parser.error("virion.uidesc is stale; run desktop/generate_editor.py")
    else:
        destination.write_text(generated)
