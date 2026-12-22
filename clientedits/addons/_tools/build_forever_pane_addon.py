#!/usr/bin/env python3
"""Package the Forever pane as a normal 3.3.5 addon for stock FrameXML."""

import argparse
from pathlib import Path
import shutil

from build_framexml import SRC, expand_xml, read_toc


MODULE = "CENTURION_CharacterPane"
ADDON = "CENTURION_ForeverPane"
SAVED_SETTING = "CENTURION_FOREVER_PANE_ENABLED"
GUARD = "if not CenturionForeverPaneStandalone then return end;\n"
BOOTSTRAP = """\
CenturionForeverPaneStandalone = not CenturionExpandedCharacterPaneCheck;
if not CenturionForeverPaneStandalone or CenturionOptionsPanel then return end;

local panel = CreateFrame("Frame", "CenturionOptionsPanel", UIParent);
panel.name = "Centurion";
panel:Hide();
CenturionForeverPaneOwnOptions = true;

local title = panel:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge");
title:SetPoint("TOPLEFT", 16, -16);
title:SetText("Centurion");
InterfaceOptions_AddCategory(panel, "CENTURION_ForeverPane");
"""


def build(output):
    source = Path(SRC) / MODULE
    metadata, includes = read_toc(MODULE)
    scripts = []
    for include in includes:
        scripts.extend(expand_xml(MODULE, include) if include.endswith(".xml") else [include])

    addon = output / ADDON
    addon.mkdir(parents=True, exist_ok=False)
    shutil.copytree(source / "Forever", addon / "Forever")
    (addon / "Standalone.lua").write_text(BOOTSTRAP, encoding="utf-8")

    for filename in scripts:
        lua = (source / filename).read_text(encoding="utf-8-sig")
        if filename == "ExpandedCharacterPane.lua":
            lua = lua.replace("Interface\\\\Centurion\\\\CharacterPane", f"Interface\\\\AddOns\\\\{ADDON}")
            lua = lua.replace(metadata["SavedVariables"], SAVED_SETTING)
            anchor = 'check:SetPoint("BOTTOMLEFT", CenturionOptionsPanel, "BOTTOMLEFT", 14, 19);'
            if lua.count(anchor) != 1:
                raise ValueError("The character pane checkbox anchor changed")
            lua = lua.replace(anchor, """
if CenturionForeverPaneOwnOptions then
	check:SetPoint("TOPLEFT", CenturionOptionsPanel, "TOPLEFT", 14, -50);
else
	""" + anchor + """
end;""".strip())
        (addon / filename).write_text(GUARD + lua, encoding="utf-8")

    toc = [
        f"## Interface: {metadata['Interface']}",
        "## Title: Centurion Forever Pane",
        "## Notes: Optional WoW Forever character pane for Centurion.",
        "## DefaultState: Enabled",
        f"## SavedVariables: {SAVED_SETTING}",
        "",
        "Standalone.lua",
        *scripts,
    ]
    (addon / f"{ADDON}.toc").write_text("\n".join(toc) + "\n", encoding="utf-8")
    return addon


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    print(build(parser.parse_args().out))
