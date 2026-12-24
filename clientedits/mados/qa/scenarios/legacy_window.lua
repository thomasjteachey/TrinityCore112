-- The Legacy window on Eternity, clicked through and photographed.
-- Run by tools/legacy/qa/run_window_qa.ps1. Needs a GM account without Legacy Points at the start (it
-- earns some with .achievement add) and leaves them behind: restore the character afterwards.
-- Lines start with "LEGQA|"; PASS and FAIL are the verdicts, SHOT names the screenshots in order.

-- the server knows a character by its first name; UnitName adds the surname where a realm has them
local function FirstName() return (UnitName("player"):match("^%S+")) end
local function L(s) table.insert(MadosSelfTestLog, "LEGQA|" .. (tostring(s):gsub("[\r\n]", " "))) end
local function Sleep(t) coroutine.yield(t) end
local function Secure(code) if MadosQASecure then MadosQASecure(code) else RunScript(code) end end
local function Cmd(s)
	if UnitIsDeadOrGhost("player") then SendChatMessage(s, "WHISPER", nil, FirstName()) else SendChatMessage(s, "SAY") end
end
local function Verdict(ok, label, detail) L((ok and "PASS|" or "FAIL|") .. label .. "|" .. tostring(detail or "")) end
local function Shot(label) Sleep(0.3) Screenshot() L("SHOT|" .. label) Sleep(0.9) end
local function Until(check, limit)
	local stop = GetTime() + limit
	while not check() and GetTime() < stop do Sleep(0.1) end
	return check()
end
seterrorhandler(function(msg) L("FAIL|Lua error|" .. tostring(msg) .. " " .. debugstack(2, 3, 0)) end)

-- the shown frames under the window that have this field
local function Shown(field)
	local list = {}
	local function Look(frame)
		for _, child in ipairs({ frame:GetChildren() }) do
			if child:IsVisible() then
				if child[field] ~= nil then list[#list + 1] = child end
				Look(child)
			end
		end
	end
	Look(CenturionLegacyFrame)
	return list
end

local function Main()
	local Legacy, UI = CenturionLegacy, CenturionLegacyUI
	L(string.format("WHO|%s|%s|%dx%d scale %.2f", GetRealmName(), UnitName("player"), GetScreenWidth(), GetScreenHeight(), UIParent:GetScale()))
	if UnitIsDeadOrGhost("player") then Cmd(".revive") Sleep(3) end
	Verdict(Until(Legacy.IsActive, 8), "the realm's Legacy records arrived", "")
	Verdict(CenturionLegacyMicroButton:IsVisible(), "the micro button is there", "")
	L("POINTS|" .. Legacy.GetEarned())
	if Legacy.GetEarned() == 0 then
		Verdict(CenturionLegacyMicroButton:IsEnabled() == 0, "greyed before the first point", tostring(CenturionLegacyMicroButton:IsEnabled()))
		CenturionLegacy_Toggle()
		Verdict(not CenturionLegacyFrame:IsShown(), "the window stays shut", "")
		CenturionLegacyMicroButton:GetScript("OnEnter")(CenturionLegacyMicroButton)
		Shot("micro button before the first point")
		GameTooltip:Hide()
	end

	-- points: this class first, so its page has finished ones, then others
	local _, class = UnitClass("player")
	local ids = {}
	for _, category in ipairs(Legacy.GetCategories()) do
		for _, child in ipairs(category.children) do for i, id in ipairs(child.challenges) do ids[#ids + 1] = { i, child.id, id } end end
		for i, id in ipairs(category.challenges) do ids[#ids + 1] = { i, category.id, id } end
	end
	table.sort(ids, function(a, b) if a[1] ~= b[1] then return a[1] < b[1] end return a[2] < b[2] end)
	L("CHALLENGES|" .. #ids .. "|" .. Legacy.GetTotalPoints())
	local first = true
	for _, entry in ipairs(ids) do
		if Legacy.GetEarned() >= 26 then break end
		local challenge = Legacy.GetChallenge(entry[3])
		if not challenge.hardcore and not challenge.earned then
			local before = Legacy.GetEarned()
			Cmd(".achievement add " .. entry[3])
			Until(function() return Legacy.GetEarned() > before end, 3)
			if first then first = false Shot("the toast of a challenge") end
		end
	end
	Verdict(Legacy.GetEarned() >= 26, "points come in as challenges are finished", Legacy.GetEarned())
	Verdict(CenturionLegacyMicroButton:IsEnabled() == 1, "the first point opens the button", "")
	Verdict(Legacy.HasUnviewed(), "new challenges are marked", "")
	Sleep(6)

	-- the reward track
	CenturionLegacyMicroButton:Click()
	Verdict(CenturionLegacyFrame:IsVisible() and UI.Track:IsVisible(), "the button opens the reward track", "")
	Until(function() return not UI.Track.waiting end, 5)
	Shot("reward track")
	local cards = Shown("Square")
	Verdict(#cards == 4, "four rewards", #cards)
	for i, card in ipairs(cards) do L("CARD|" .. table.concat({ card.reward.level, tostring(card.Name:GetText()), tostring(card.Note:GetText()), tostring(card.Icon:GetTexture()) }, "|")) end
	cards[3]:GetScript("OnEnter")(cards[3])
	Shot("reward tooltip")
	cards[3]:GetScript("OnLeave")(cards[3])

	-- challenges
	UI.SelectPage(UI.PAGE_CHALLENGES)
	Sleep(1)
	Shot("challenges, the class's own")
	local list = Shown("Ribbon")
	Verdict(#list > 0, "the class's challenges", #list)
	local open
	for _, card in ipairs(list) do if not card.mine and not open then open = card end end
	open:Click()
	Shot("a challenge opened")
	Verdict(UI.GetSelectedChallenge() == open.id, "a click opens a card", open.id)
	UI.Challenges.ToggleTracking(open.id)
	Sleep(0.3)
	Verdict(select("#", GetTrackedAchievements()) == 1 and open.Track:GetChecked(), "tracking", tostring(GetTrackedAchievements()))
	local tracked = open.id
	Shot("tracked")
	UI.Challenges.SearchBox:SetText("alch")
	Shot("search: alch")
	Verdict(#Shown("Ribbon") > 0, "search finds alchemy", #Shown("Ribbon"))
	UI.Challenges.SearchBox:SetText("no such thing")
	Shot("search without a result")
	UI.Challenges.SearchBox:SetText("")
	UI.Challenges.SetFilter("incomplete", false)
	Shot("filter: earned only")
	UI.Challenges.SetFilter("incomplete", true)
	CenturionLegacyFilterButton:Click()
	Shot("filter menu")
	CloseDropDownMenus()
	for _, row in ipairs(Shown("Notice")) do L("ROW|" .. row.row.category.name .. "|" .. #row.row.ids .. "|" .. (row.Notice:IsShown() and "new" or "")) end
	CenturionLegacyFrame:Hide()
	WatchFrame_OpenAchievementFrame(nil, tracked)
	Verdict(CenturionLegacyFrame:IsVisible() and UI.GetSelectedChallenge() == tracked, "the tracker opens the challenge here", "")
	Shot("opened from the tracker")
	UI.Challenges.ToggleTracking(tracked)

	-- trees
	UI.SelectPage(UI.PAGE_TREES)
	for _, tree in ipairs(Legacy.GetTrees()) do
		UI.Trees:SelectTree(tree.id)
		Shot("tree " .. tree.id)
	end
	UI.Trees:SelectTree(1188)
	local function Node(id) for _, b in ipairs(Shown("Box")) do if b.node.id == id then return b end end end
	local function Buy(id, times)
		for i = 1, times do Node(id):Click("LeftButton") end
	end
	-- Adventure: Well Rested opens Talented, ten points open Frequent Flier
	Node(110301):Click("LeftButton")
	Node(110298):Click("LeftButton")
	Verdict(Legacy.GetRank(110301) == 1 and Legacy.GetRank(110298) == 0, "Talented waits for Well Rested", "")
	Buy(110301, 4)
	Buy(110298, 5)
	Verdict(Legacy.GetRank(110298) == 5, "five clicks, five ranks", Legacy.GetRank(110298))
	Buy(110300, 1)
	Verdict(Legacy.GetRank(110300) == 1, "Frequent Flier behind ten points", Legacy.GetRank(110300))
	local button = Node(110300)
	button:GetScript("OnEnter")(button)
	Shot("Adventure with points placed")
	L("TIP|" .. tostring(GameTooltipTextLeft1:GetText()) .. "|" .. tostring(GameTooltipTextLeft3:GetText()))
	button:GetScript("OnLeave")(button)
	Verdict(Legacy.HasChanges(), "changes wait for Apply", Legacy.GetSpent())
	local spent = Legacy.GetSpent()
	CenturionLegacyApplyButton:Click()
	Verdict(Until(function() return not Legacy.IsCommitting() and not Legacy.HasChanges() end, 6), "Apply is accepted", "")
	Verdict(Legacy.GetAppliedRank(110298) == 5 and Legacy.GetSpent() == spent, "the server has the same ranks", Legacy.GetSpent() .. " of " .. spent)
	Verdict(SHOW_TALENT_LEVEL == 5, "Talented: talents from level 5", SHOW_TALENT_LEVEL)
	Verdict(UI.fare == (Legacy.GetAppliedRank(110300) > 0 and 50 or 100), "the fare follows Frequent Flier", tostring(UI.fare))
	Shot("applied")
	local taken = Node(110298)
	taken:Click("RightButton")
	Shot("a point taken back, with what stood on it")
	Verdict(Legacy.GetRank(110298) == 4 and Legacy.GetRank(110300) == 0, "right click takes one back, and Frequent Flier with it", Legacy.GetRank(110298))
	Legacy.Undo()
	Verdict(Legacy.GetRank(110298) == 5 and not Legacy.HasChanges(), "Undo", "")
	UI.Trees.SearchBox:SetText("fish")
	Shot("perk search")
	UI.Trees.SearchBox:OnAccept()
	Shot("the perk found")
	UI.Trees.SearchBox:SetText("")
	UI.Trees:SelectTree(1188)
	Legacy.ResetTree(1188)
	Legacy.Apply()
	Verdict(Until(function() return not Legacy.IsCommitting() and Legacy.GetAppliedRank(110298) == 0 end, 6), "reset and applied", Legacy.GetSpent())
	Verdict(SHOW_TALENT_LEVEL == 10, "talents from level 10 again", SHOW_TALENT_LEVEL)
	Shot("after the reset")

	-- the ordinary achievement window
	CenturionLegacyFrame:Hide()
	ToggleAchievementFrame()
	Sleep(1)
	Shot("the achievement window without the challenges")
	if AchievementFrame then
		AchievementFrame_SelectAchievement(tracked)
		Verdict(CenturionLegacyFrame:IsVisible() and not AchievementFrame:IsShown(), "a challenge picked there opens here", "")
	end
	CenturionLegacyFrame:Hide()

	-- the death dialogs: a real death, with the record a Hardcore character would get
	Cmd(".gm fly off") Cmd(".gm off")
	Cmd(".go xyz -13207 275 160 0")      -- a fall: .die needs a target, which a script may not pick
	if Until(function() return UnitIsDead("player") end, 20) then
		Sleep(1)
		CenturionHardcore.OnMessage("HARDCORE:STATE 1 1 1 0 0 1 9")
		Verdict(StaticPopup_Visible("CENTURION_HARDCORE_HANDOFF") and not StaticPopup_Visible("DEATH"), "guild leader: who leads from now on", "")
		Shot("guild hand-over")
		CenturionHardcore.OnMessage("HARDCORE:SETLEADER 0 Someone")
		Verdict(StaticPopup_Visible("CENTURION_HARDCORE_DEATH") and not StaticPopup_Visible("DEATH"), "then the end of the run", "")
		Shot("Hardcore death")
		StaticPopup_Hide("CENTURION_HARDCORE_DEATH")
		Cmd(".revive")
		Sleep(2)
	else
		L("FAIL|could not die|")
	end
	L("DONE")
end

local co, due = nil, 0
local pump = CreateFrame("Frame")
function LegacyWindowQAStart()
	co = coroutine.create(Main)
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

MadosSelfTestScenario = { { "wait", 9 }, { "run", "LegacyWindowQAStart()" } }
