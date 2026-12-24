-- A realm without the Legacy system must show no trace of it. Only looks; changes nothing.
-- CenturionDev: mf-qa.ps1 -Exe <automation build> -Scenario legacy_absent.lua.
-- Lines start with "LEGQA|".
local function L(s) table.insert(MadosSelfTestLog, "LEGQA|" .. (tostring(s):gsub("[\r\n]", " "))) end
local function Sleep(t) coroutine.yield(t) end
local function Verdict(ok, label, detail) L((ok and "PASS|" or "FAIL|") .. label .. "|" .. tostring(detail or "")) end
seterrorhandler(function(msg) L("FAIL|Lua error|" .. tostring(msg) .. " " .. debugstack(2, 3, 0)) end)

local records, said = 0, nil
local ear = CreateFrame("Frame")
ear:RegisterEvent("CHAT_MSG_ADDON") ear:RegisterEvent("CHAT_MSG_SYSTEM")
ear:SetScript("OnEvent", function(_, event, a, b)
	if event == "CHAT_MSG_SYSTEM" then
		said = a
	elseif a == "CCGAME" and (b:find("^LEGACY:") or b:find("^HARDCORE:")) then
		records = records + 1
	end
end)

-- every text on the screen that names it
local function Seen()
	local found = {}
	local function Look(frame)
		for _, region in ipairs({ frame:GetRegions() }) do
			local text = region:IsVisible() and region.GetText and region:GetText()
			if text and text:find("Legacy") then found[#found + 1] = text end
		end
		for _, child in ipairs({ frame:GetChildren() }) do if child:IsVisible() then Look(child) end end
	end
	Look(UIParent)
	return table.concat(found, " / ")
end

local function Main()
	L(string.format("WHO|%s|%s|level %d", GetRealmName(), UnitName("player"), UnitLevel("player")))
	Verdict(CenturionLegacy, "this client has the Legacy window built in")
	Verdict(records == 0, "no Legacy or Hardcore record came", records)
	SendAddonMessage("CCGAMEREQ", "LEGACY:DEFS", "WHISPER", (UnitName("player"):match("^%S+")))
	Sleep(3)
	Verdict(records == 0 and not CenturionLegacy.IsActive(), "none comes when asked either", records)
	local _, beside = AchievementMicroButton:GetPoint(1)
	Verdict(not CenturionLegacyMicroButton:IsShown() and beside ~= CenturionLegacyMicroButton, "no micro button and no gap for one", beside and beside:GetName())
	CenturionLegacy_Toggle()
	Verdict(not CenturionLegacyFrame:IsShown(), "the window cannot be opened")
	Verdict(SHOW_TALENT_LEVEL == 10 and TalentMicroButton.minLevel == 10, "talents start at level 10", SHOW_TALENT_LEVEL)

	local listed, commands = nil, GetNumBindings()
	for i = 1, commands do
		local command = GetBinding(i)
		if command and command:find("LEGACY") then listed = command end
	end
	Verdict(not listed and commands > 100, "no key binding in the list", listed or commands .. " rows")
	KeyBindingFrame_LoadUI() ShowUIPanel(KeyBindingFrame)
	local bar = _G.KeyBindingFrameScrollFrameScrollBar
	bar:SetValue((select(2, bar:GetMinMaxValues()))) Sleep(0.5)
	Verdict(KeyBindingFrame:IsVisible() and Seen() == "", "nor on the Key Bindings screen", Seen())
	Screenshot() Sleep(1) HideUIPanel(KeyBindingFrame)

	AchievementFrame_LoadUI() ShowUIPanel(AchievementFrame) Sleep(1)
	local category
	for _, id in ipairs(GetCategoryList()) do if GetCategoryInfo(id):find("Legacy") then category = GetCategoryInfo(id) end end
	Verdict(not category and Seen() == "", "no challenge in the achievement window", category or Seen())
	Screenshot() Sleep(1) HideUIPanel(AchievementFrame)
	Verdict(not GetSpellInfo(96144) and not GetItemInfo(96205), "its spells and items are not in this realm's data", GetSpellInfo(96144))

	said = nil
	SendChatMessage(".legacy measure", "SAY") Sleep(1.5)
	Verdict(not said or said:find("no such command"), "no GM command", said)
	Verdict(Seen() == "", "nothing on the screen names it", Seen())
	L("DONE")
end

function AbsentQAStart()
	local co = coroutine.create(Main)
	local pump, due = CreateFrame("Frame"), 0
	pump:SetScript("OnUpdate", function()
		if GetTime() < due then return end
		local ok, wait = coroutine.resume(co)
		if not ok then L("FAIL|driver|" .. tostring(wait)) end
		if not ok or coroutine.status(co) == "dead" then
			pump:SetScript("OnUpdate", nil)
			ForceQuit()
			return
		end
		due = GetTime() + (wait or 0)
	end)
end

MadosSelfTestScenario = { { "wait", 9 }, { "run", "AbsentQAStart()" } }
