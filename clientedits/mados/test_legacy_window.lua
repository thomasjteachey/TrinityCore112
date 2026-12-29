-- Loaded last by test_legacy_window.py.
local function check(cond, msg)
	if not cond then error("FAIL: " .. msg, 2) end
	print("ok   " .. msg)
end
local function near(a, b) return a and b and math.abs(a - b) <= 0.01 end

local L, UI = CenturionLegacy, CenturionLegacyUI
local function hear(line) FireEvent("CHAT_MSG_ADDON", "CCGAME", "LEGACY:" .. line) end
local function lastSent() return LG.sent[#LG.sent] end
local function click(button, mouse) button.scripts.OnClick(button, mouse or "LeftButton") end
local function enter(button) button.scripts.OnEnter(button) return GameTooltip:Text() end
-- every frame of a parent with this field, shown ones only
local function shown(field)
	local list = {}
	for _, f in ipairs(AllFrames()) do
		if f[field] ~= nil and f:IsVisible() then list[#list + 1] = f end
	end
	return list
end

-- a realm without the system ----------------------------------------------------
local function anchor() local _, to = AchievementMicroButton:GetPoint(1) return to end
UpdateMicroButtons()
check(not CenturionLegacyMicroButton:IsShown() and anchor() == TalentMicroButton, "no Legacy button on a realm that sends nothing")
CenturionLegacy_Toggle()
check(not CenturionLegacyFrame:IsShown(), "and the key does nothing")
check(LG.fare == 100 and SHOW_TALENT_LEVEL == 10, "flights at full price, talents at 10")
local function bindingList()
	local list = {}
	for i = 1, GetNumBindings() do list[i] = (GetBinding(i)) end
	return table.concat(list, " ")
end
check(bindingList() == "HEADER_MOVEMENT JUMP HEADER_ADDON ADDONKEY", "the key binding is not listed there")
check(select(2, GetBinding(4)) == "KEY6", "the bindings after it keep their keys")
FireEvent("PLAYER_ENTERING_WORLD")
CenturionLegacyLink.scripts.OnUpdate(CenturionLegacyLink, 5)
check(lastSent() == "LEGACY:SYNC", "the client asks once when nothing came")

-- the records ---------------------------------------------------------------------
-- tree 1188: A(1) -> B(2) behind gate 5; C(3) open, 5 ranks; D(4) not for sale; Talented, Flier
local function defs(rewardCount)
	hear("DEFS 1 7 50 0")
	hear("TREE 1188 1 0 2") hear("TREE 1187 1 0 1")
	hear("NODE 1 1188 2400 850 0 0 2 0 0") hear("ENTRY 1 1 11 0 2 501")
	hear("NODE 2 1188 3300 850 0 0 1 5 0") hear("ENTRY 2 1 12 0 1 502")
	hear("NODE 3 1188 2400 1750 0 0 5 0 10") hear("ENTRY 3 1 13 0 5 503,513,523,533,543")
	hear("NODE 4 1188 3300 1750 0 2 1 0 0") hear("ENTRY 4 1 14 0 1 504")
	hear("NODE 5 1187 2400 850 0 0 1 0 12") hear("ENTRY 5 1 15 0 1 505")
	hear("EDGE 1 2")
	hear("CHAL 201:1:0,202:2:0,203:1:0,204:1:0,205:3:1")
	hear("TRWD 9 40 6 9003 0 0") hear("TRWD 8 15 6 9001 0 0") hear("TRWD 7 25 1 9002 1 0") hear("TRWD 6 55 4 500 0 0")
	hear("DEFSEND 2 5 5 1 5 " .. rewardCount)
end
defs(5)
check(not L.IsActive() and lastSent() == "LEGACY:DEFS", "a block with a record missing is asked for again, not shown")
defs(4)
local function status(earned, level, ranks, more)
	local spent = 0
	for rank in (ranks or ""):gmatch(":(%d+)") do spent = spent + tonumber(rank) end
	hear("STATE " .. earned .. " " .. (math.min(50, earned) - spent) .. " 50 " .. spent .. " " .. level .. " 55 0 1")
	if ranks then hear("RANKS " .. ranks) end
	for _, line in ipairs(more or {}) do hear(line) end
	hear("STATEEND")
end
status(0, 0)
check(L.IsActive() and not L.IsUnlocked(), "the system is there, the window waits for the first point")
check(bindingList():find("TOGGLELEGACYSYSTEM") and GetNumBindings() == 6, "and its key binding is listed")
check(CenturionLegacyMicroButton:IsShown() and CenturionLegacyMicroButton:IsEnabled() == false and anchor() == CenturionLegacyMicroButton,
	"its button stands greyed between Talents and Achievements")
check(enter(CenturionLegacyMicroButton):find("first Legacy Point"), "and says why")
CenturionLegacy_Toggle()
check(not CenturionLegacyFrame:IsShown(), "the window stays shut")

status(25, 25, nil, { "EARNED 201:1000:1:Tester,204:900:0:Alt", "CLAIMED 8" })
check(CenturionLegacyMicroButton:IsEnabled(), "a point opens it")
CenturionLegacy_Toggle()
check(CenturionLegacyFrame:IsShown() and UI.Track:IsVisible() and CenturionLegacyMicroButton.state == "PUSHED",
	"the button opens the window on the reward track")

-- reward track ----------------------------------------------------------------------
local cards = shown("Square")
check(#cards == 4 and cards[1].Level.text == 15 and cards[4].Level.text == 55, "four cards, lowest level first")
check(cards[1].Note.text == "Collected" and cards[2].Note.text == "Click to claim" and cards[3].Note.text == "",
	"collected, to claim, not reached")
check(not cards[2].Icon.grey and cards[3].Icon.grey and cards[1].Check:IsShown() and not cards[3].Check:IsShown(),
	"reached cards are lit and ticked, the others grey")
check(cards[4].Name.text == "500c", "gold shows as coins")
click(cards[3])
check(lastSent() ~= "LEGACY:CLAIM 9", "a card out of reach claims nothing")
click(cards[2])
check(lastSent() == "LEGACY:CLAIM 7", "a click claims")
check(enter(cards[3]):find("40 Legacy Points") and cards[3].Light[1]:IsShown(), "the tooltip says when a reward comes")
cards[3].scripts.OnLeave(cards[3])
do
	local rewards = L.GetRewards()
	check(near(UI.TrackPosition(rewards, 1, 0), 0) and near(UI.TrackPosition(rewards, 1, 15) * 850, 108)
		and near(UI.TrackPosition(rewards, 1, 20) * 850, 108 + 211 / 2) and near(UI.TrackPosition(rewards, 1, 90) * 850, 108 + 3 * 211),
		"the bar runs evenly from card to card and stops at the last")
end
LG.noItems = true
UI.Track:Refresh()
check(cards[1].Name.text == "..." and UI.Track.waiting, "an item the client does not know yet is waited for")
LG.noItems = nil
UI.Track.scripts.OnUpdate(UI.Track, 1)
check(cards[1].Name.text == "Item9001" and not UI.Track.waiting, "and drawn when it is there")

-- trees -------------------------------------------------------------------------------
UI.SelectPage(UI.PAGE_TREES)
local T = UI.Trees
check(T:IsVisible() and not UI.Track:IsVisible() and T.tree == 1187, "the third tab shows the trees, the first one chosen")
T:SelectTree(1188)
local function node(id)
	for _, b in ipairs(shown("Box")) do if b.node.id == id then return b end end
end
local x, y = select(4, node(2):GetPoint(1))
check(#shown("node") == 4 and x == 330 and y == -85, "perks stand where the server puts them")
check(node(1).Rank.text == "0/2" and T.NodeLook(L.GetNode(1)) == "open" and T.NodeLook(L.GetNode(2)) == "closed"
	and node(2).Lock:IsShown() and not node(4).Box:IsVisible(), "open, locked and not-for-sale perks look their part")
local tip = enter(node(2))
check(tip:find("Spend 5 more points") and tip:find("every rank of Spell501"), "a locked perk says what it needs")
check(enter(node(4)):find("Not available"), "one that is not for sale says so")
local apply = CenturionLegacyApplyButton
check(apply:IsEnabled() == false, "nothing to apply yet")
click(node(1)) click(node(1)) click(node(1))
check(L.GetRank(1) == 2 and T.NodeLook(L.GetNode(1)) == "maxed" and L.GetAvailable() == 23, "clicks place points, up to the last rank")
click(node(2))
check(L.GetRank(2) == 0, "the gate still holds")
click(node(3)) click(node(3)) click(node(3))
check(L.CanPurchase(2) == true, "five points open it")
click(node(2))
check(L.GetRank(2) == 1 and L.GetSpent(1188) == 6 and apply:IsEnabled(), "and the perk behind it can be had")
click(node(1), "RightButton")
check(L.GetRank(1) == 1 and L.GetRank(2) == 0 and L.CanRestore(1), "taking a point back takes what stood on it")
LG.shift = true
click(node(1))
LG.shift = false
check(L.GetRank(1) == 2 and L.GetRank(2) == 1, "shift-click brings all of it back")
LG.modified, LG.chat = "CHATLINK", {}
click(node(3))
check(LG.links[1] == "[Spell523]" and L.GetRank(3) == 3, "with a chat line open the same click links the perk's rank")
LG.modified, LG.chat = nil, nil
click(apply)
check(lastSent() == "LEGACY:SET 1=2,2=1,3=3" and L.IsCommitting() and apply.text == "Applying...", "Apply sends the ranks")
click(node(3))
check(L.GetRank(3) == 3, "and nothing moves until the answer")
hear("RESULT SET 7")
check(not L.IsCommitting() and L.HasChanges() and MOCK.errors[#MOCK.errors]:find("Reset your talents"), "a refusal keeps the points and says why")
click(apply)
status(25, 25, "1:2,2:1,3:3", { "EARNED 201:1000:1:Tester,204:900:0:Alt" })
hear("RESULT SET 0")
check(not L.HasChanges() and L.GetAppliedRank(3) == 3, "applied")
check(SHOW_TALENT_LEVEL == 7 and TalentMicroButton.minLevel == 7, "Talented brings the talents three levels sooner")
do
	local back
	for _, f in ipairs(shown("Light")) do if f.scripts.OnClick and f.Icon and not f.node and not f.reward and f:GetWidth() == 26 then back = f end end
	check(back and enter(back):find("Reset Tree"), "Reset stands beside Apply when nothing is pending")
	click(back)
	check(L.GetSpent(1188) == 0 and L.HasChanges() and enter(back):find("Undo"), "it clears the tree, which can be undone")
	click(back)
	check(L.GetSpent(1188) == 6 and not L.HasChanges(), "Undo")
end
click(node(3))
L.Apply()
LG.now = LG.now + 11
CenturionLegacyLink.scripts.OnUpdate(CenturionLegacyLink, 1)
check(not L.IsCommitting() and lastSent() == "LEGACY:STATE", "without an answer the client asks where it stands")
L.Undo()
T.SearchBox:SetText("SPELL505")
check(#T.FindPerks("spell505") == 1 and #T.FindPerks("(") == 0, "search finds perks in every tree and takes any character")
T.SearchBox:OnAccept()
check(T.tree == 1187 and T.marked == 5, "Enter goes to the first of them")
T.SearchBox:SetText("")
click(node(5))
L.Apply()
status(25, 25, "1:2,2:1,3:3,5:1", { "EARNED 201:1000:1:Tester,204:900:0:Alt" })
hear("RESULT SET 0")
check(LG.fare == 50, "Frequent Flier halves the fares on the map")

-- challenges ----------------------------------------------------------------------------
UI.SelectPage(UI.PAGE_CHALLENGES)
local C = UI.Challenges
local function rows()
	local names = {}
	for _, b in ipairs(shown("Sign")) do if b.row then names[#names + 1] = b.row.category.name end end
	return table.concat(names, " ")
end
local function row(name)
	for _, b in ipairs(shown("Sign")) do if b.row and b.row.category.name == name then return b end end
end
local function card(id)
	for _, b in ipairs(shown("Ribbon")) do if b.id == id then return b end end
end
check(C.category == 15582 and rows() == "Classes Rogue Trades Cooking Fishing", "it opens on the player's class; ordinary categories are not there")
check(card(204) and card(205) and #shown("Ribbon") == 2, "with that category's challenges")
check(card(204).Note.text == "Earned by Alt" and card(204).Icon.grey and card(205).Shield.Points.text == 3,
	"one another character earned is dimmed and names it")
click(row("Fishing"))
check(card(201).Note.text == "day1000" and card(201).Check:IsShown() and not card(201).Icon.grey, "a finished one has its date")
click(card(202))
local height = card(202):GetHeight()
click(card(201))
check(height > 122 and card(202):GetHeight() == 122 and card(201):GetHeight() > 122, "one card is open at a time")
do
	local o = C.GetObjectives(201, true)[1]
	check(o.quantity == 5 and o.done, "a finished challenge's bar is full")
	click(row("Cooking"))
	click(card(203))
	local bar = card(203).Objectives[1].Bar
	check(near(bar.progress, 0.3) and bar.Text.text == "3 / 10", "an open one shows how far it is")
	check(card(203).Text.h > 26, "and the whole text")
end
click(row("Trades"))
check(rows() == "Classes Rogue Trades", "a parent folds its categories")
click(row("Trades"))
check(rows() == "Classes Rogue Trades Cooking Fishing", "and unfolds them")
C.SearchBox:SetText("fish")
check(rows() == "Trades Fishing" and card(201), "search leaves the categories with a match")
C.SearchBox:SetText("(100%)")
check(rows() == "Classes Rogue", "and reads signs as signs")
C.SearchBox:SetText("nowhere")
check(rows() == "" and #shown("Ribbon") == 0, "nothing found, nothing shown")
C.SearchBox:SetText("")
C.SetFilter("incomplete", false)
check(rows() == "Trades Fishing" and #shown("Ribbon") == 1, "Earned alone shows this character's own")
C.SetFilter("incomplete", true) C.SetFilter("earned", false)
check(card(202) and not card(201), "Incomplete alone the others")
check(UI.OpenChallenge(201) and card(201) and UI.GetSelectedChallenge() == 201, "opening a hidden challenge resets the filter")

LG.modified = "QUESTWATCHTOGGLE"
click(card(202))
check(LG.tracked[1] == 202 and card(202).Track:IsShown() and card(202).Track:GetChecked(), "shift-click tracks")
click(card(202))
check(#LG.tracked == 0, "and stops")
click(card(201))
check(#LG.tracked == 0 and MOCK.errors[#MOCK.errors] == "Already done.", "a finished one cannot be tracked")
for i = 1, 10 do LG.tracked[i] = 1000 + i end
click(card(202))
check(#LG.tracked == 10 and MOCK.errors[#MOCK.errors] == "At most 10.", "nor an eleventh")
LG.tracked, LG.modified = {}, nil

hear("EARN 203 1 1 2")
C.scripts.OnUpdate(C)
check(L.HasUnviewed() and row("Trades").Notice:IsShown() and row("Cooking").Notice:IsShown() and not row("Fishing").Notice:IsShown(),
	"a new challenge marks its category and the parent")
click(row("Cooking"))
check(not L.HasUnviewed() and not row("Trades").Notice:IsShown(), "until it is looked at")

-- everywhere else -------------------------------------------------------------------------
CenturionLegacyFrame:Hide()
WatchFrameLinkButtonTemplate_OnLeftClick({ type = "ACHIEVEMENT", index = 100 }, "LeftButton")
check(LG.stock == "link" and not CenturionLegacyFrame:IsShown(), "an ordinary achievement in the tracker goes the usual way")
WatchFrameLinkButtonTemplate_OnLeftClick({ type = "ACHIEVEMENT", index = 205 }, "LeftButton")
check(CenturionLegacyFrame:IsShown() and C:IsVisible() and card(205), "a challenge opens here")
WatchFrame_OpenAchievementFrame(nil, 205)
check(not CenturionLegacyFrame:IsShown(), "and again closes")
AchievementAlertFrame_ShowAlert(203)
check(AchievementAlertFrame1Shield.points.shown == 1, "a challenge's toast shows its Legacy Points")
AchievementAlertFrame_OnClick({ id = 203 })
check(card(203), "a click on the toast opens it")
LG.lists = 0
function AchievementFrameCategories_GetCategoryList(list)
	for i in ipairs(list) do list[i] = nil end
	for i, id in ipairs({ 1, 15568, 15582, 10 }) do list[i] = { id = id } end
end
function AchievementFrame_SelectAchievement() LG.stock = "window" end
AchievementFrame = CreateFrame("Frame", "AchievementFrame", UIParent)
FireEvent("ADDON_LOADED", "Blizzard_AchievementUI")
local list = {}
AchievementFrameCategories_GetCategoryList(list)
check(#list == 1 and list[1].id == 1, "the achievement window lists the ordinary categories only")
AchievementFrame_SelectAchievement(201)
check(not AchievementFrame:IsShown() and card(201), "and hands challenges over")
AchievementFrame_SelectAchievement(100)
check(LG.stock == "window", "but keeps its own")

TalentMicroButton:SetParent(VehicleMenuBarArtFrame)
UpdateMicroButtons()
check(anchor() == TalentMicroButton and select(2, CenturionLegacyMicroButton:GetPoint(1)) == HelpMicroButton,
	"on a vehicle's bar the button stands last")
TalentMicroButton:SetParent(MainMenuBarArtFrame)
UpdateMicroButtons()
check(anchor() == CenturionLegacyMicroButton, "and goes back after")

-- Tournament allowance, including a relog with everything spent and a return to world mode.
HideUIPanel(CenturionLegacyFrame)
CenturionLegacyFrame.page = nil
hear("STATE 0 16 16 0 0 55 0 1")
hear("STATEEND")
check(L.GetEarned() == 0 and L.GetTrack() == 0 and L.GetAvailable() == 16, "tournament points leave account progress alone")
check(L.IsUnlocked() and CenturionLegacyMicroButton:IsEnabled(), "tournament unlocks Legacy on a new account")
CenturionLegacy_Toggle()
check(UI.Trees:IsVisible() and L.Purchase(1) and L.GetAvailable() == 15, "tournament opens on perks and spends points")
L.Undo()
hear("STATE 0 0 2 2 0 55 0 1")
hear("RANKS 1:2")
hear("STATEEND")
check(L.IsUnlocked() and L.GetAvailable() == 0 and L.Refund(1) and L.GetAvailable() == 1,
	"a fully spent tournament allowance stays unlocked and refundable")
status(0, 0)
check(not L.IsUnlocked() and not L.HasChanges() and not CenturionLegacyFrame:IsShown(), "world mode removes the tournament allowance")

hear("OFF")
check(not bindingList():find("LEGACY"), "a character the system leaves out has no key binding for it either")
check(not CenturionLegacyFrame:IsShown() and not CenturionLegacyMicroButton:IsShown() and anchor() == TalentMicroButton
	and LG.fare == 100 and SHOW_TALENT_LEVEL == 10, "switched off, all of it goes away")

-- the end of a Hardcore run -------------------------------------------------------------------
local function hardcore(line) FireEvent("CHAT_MSG_ADDON", "CCGAME", "HARDCORE:" .. line) end
local DEATH, HANDOFF = "CENTURION_HARDCORE_DEATH", "CENTURION_HARDCORE_HANDOFF"
LG.isDead = true
StaticPopup_Show("DEATH")
hardcore("STATE 2 0 0 1 1 0 0")
check(MOCK.popups.DEATH and not MOCK.popups[DEATH], "another mode's death keeps the usual dialog")
hardcore("STATE 1 1 1 0 0 0 0")
check(not MOCK.popups.DEATH and MOCK.popups[DEATH], "a Hardcore death gets its own")
PressPopup(DEATH, 1)
check(LG.loggedOut and MOCK.popups[DEATH], "New Character logs out")
PressPopup(DEATH, 2)
check(LG.released, "or the spirit is released")
MOCK.popups[DEATH] = nil
LG.released = nil
hardcore("STATE 1 1 1 0 0 1 9")
local dialog = MOCK.popups[HANDOFF]
check(dialog and not MOCK.popups[DEATH] and not dialog.button1:IsEnabled(), "a guild leader is asked for a successor first")
local function type_(text)
	dialog.editBox:SetText(text)
	dialog.info.OnUpdate(dialog, 0.5)
end
type_("bob Stranger")
check(lastSent() == "HARDCORE:MEMBER bob Stranger", "a typed name is looked up once the typing stops")
hardcore("MEMBER Bob 0")
check(not dialog.button1:IsEnabled(), "a stranger will not do")
type_("Ann")
hardcore("MEMBER Bob 1")
check(not dialog.button1:IsEnabled(), "nor a late answer about another name")
hardcore("MEMBER Ann 1")
check(dialog.button1:IsEnabled(), "a member will")
PressPopup(HANDOFF, 1)
check(lastSent() == "HARDCORE:SETLEADER Ann" and MOCK.popups[HANDOFF], "Accept hands the guild over")
hardcore("SETLEADER 3 Ann")
check(MOCK.popups[HANDOFF] and MOCK.errors[#MOCK.errors]:find("No member"), "a refusal leaves the question up")
hardcore("SETLEADER 0 Ann")
check(not MOCK.popups[HANDOFF] and MOCK.popups[DEATH], "once it is done the run's end is shown")
FireEvent("PLAYER_ALIVE")
check(not MOCK.popups[DEATH], "a living character sees neither")
print("all passed")
