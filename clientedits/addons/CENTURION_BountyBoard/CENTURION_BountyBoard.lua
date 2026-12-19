-- CENTURION_BountyBoard: the board in every contested-zone inn.
--
-- Every inn in a contested zone has a wanted board. Clicking it opens this: the
-- contested zones down the left, the notices for the chosen one pinned on the
-- right, and any notice opened into a full poster - what the bot is, what it
-- has killed, and every piece of gear its death would leave in the cache.
--
-- It is the GM Bot Stats window cut down to what a death pays out. Where a bot
-- stands, how aggressive it is and what coin it carries stay with the GMs; the
-- server never sends them here (scripts/Custom/custom_bounty_board.cpp).
--
--   receives  CCGAME     BBOP:<zoneId>                       a board was clicked
--                        BBZL:<zoneId>,<count>,<name>;...    zones with notices
--                        BBZE:<zones>                        end of the zone list
--                        BBRS:<zoneId>|<notice>;...          one zone's notices
--                        BBRE:<zoneId>|<count>               end of them
--                        BBPI:<guid>|<spoil>;...             one bot's spoils
--                        BBPT:<guid>|<t1>,<t2>,<t3>|           the talent split
--                        BBPE:<guid>|<1 still here, 0 gone>
--                        BBCL:far                            walked away
--   sends     CCGAMEREQ  BOUNTY:OPEN:<zoneId> | ZONE:<zoneId> | BOT:<guid>
--
-- Notices (scripts/Custom/custom_bounty_notices.cpp) - taking one off the board:
--
--   receives  CCGAME     BBRX:<zoneId>|<guid>,<flags>,<temper>,<coin>,<area>;...
--                            flags 1 yours, 2 carries your gear, 4 a Mok'gora is out;
--                            temper/coin -1 and area empty below the Ledger rank
--                        BBPO:<guid>|<slot>,<itemId>,<owner>;...  taken from a body
--                        BBPX:<guid>|<hunt>,<mokgora>,<recovery>  "ok" or why not
--                        BBLG:<rank>,<collected>,<next>,<seals>,<hunts>,<mokgora>,
--                             <recovered>,<zonesDone>,<zonesTotal>,<pardonIn>,
--                             <maxNotices>,<pardonStacks>,<pardonSeals>,<notoriety>
--                        BBNA:<kind>,<slot>,<guid>,<level>,<class>,<zoneId>,
--                             <complete>,<expiresIn>,<name>;...   your notices
--                        BBNE:<count>
--                        BBMS:<1|0>|<text>                     what taking one did
--   sends     CCGAMEREQ  BOUNTY:TAKE:<guid>:<H|M|R> | DROP:<H|M|R>:<slot> |
--                        LEDGER:0 | PARDON:0
--
-- A finished notice is handed in by touching any board: the server pays it
-- out before the board even opens.
--
-- Notices can be filtered by class and by a level range, so a player can hunt
-- for the gear they want; the filter is remembered per character. "Every
-- contested zone" heads the zone list and reads all of them at once - asked for
-- one zone at a time, a few a second, inside the server's request budget.
--
-- The board click itself still opens an ordinary gossip menu - that is what a
-- client without this addon reads the notices through - so the menu is closed
-- here the moment the board takes over.

local REQUEST_PREFIX = "CCGAME" .. "REQ"

local FW, FH = 768, 500
local NOTICES_PER_PAGE = 9

local INK   = { 40 / 255, 24 / 255, 6 / 255 }
local BLOOD = { 110 / 255, 12 / 255, 8 / 255 }

local CLASS_TOKEN = {
	[1] = "WARRIOR", [2] = "PALADIN", [3] = "HUNTER", [4] = "ROGUE",
	[5] = "PRIEST",  [6] = "DEATHKNIGHT", [7] = "SHAMAN", [8] = "MAGE",
	[9] = "WARLOCK", [11] = "DRUID",
}

local RACE_NAME = {
	[1] = "Human", [2] = "Orc", [3] = "Dwarf", [4] = "Night Elf", [5] = "Undead",
	[6] = "Tauren", [7] = "Gnome", [8] = "Troll", [10] = "Blood Elf", [11] = "Draenei",
}

-- TalentTab.dbc, in the server's 0/1/2 order. The client can only ask
-- GetTalentTabInfo about its own class, so the names and icons of everybody
-- else's trees are kept here.
local TREES = {
	[1] = { { "Arms", "Ability_Rogue_Eviscerate" }, { "Fury", "Ability_Warrior_InnerRage" }, { "Protection", "INV_Shield_06" } },
	[2] = { { "Holy", "Spell_Holy_HolyBolt" }, { "Protection", "Spell_Holy_DevotionAura" }, { "Retribution", "Spell_Holy_AuraOfLight" } },
	[3] = { { "Beast Mastery", "Ability_Hunter_BeastTaming" }, { "Marksmanship", "Ability_Marksmanship" }, { "Survival", "Ability_Hunter_SwiftStrike" } },
	[4] = { { "Assassination", "Ability_Rogue_Eviscerate" }, { "Combat", "Ability_BackStab" }, { "Subtlety", "Ability_Stealth" } },
	[5] = { { "Discipline", "Spell_Holy_WordFortitude" }, { "Holy", "Spell_Holy_GuardianSpirit" }, { "Shadow", "Spell_Shadow_ShadowWordPain" } },
	[6] = { { "Blood", "Spell_Deathknight_BloodPresence" }, { "Frost", "Spell_Deathknight_FrostPresence" }, { "Unholy", "Spell_Deathknight_UnholyPresence" } },
	[7] = { { "Elemental", "Spell_Nature_Lightning" }, { "Enhancement", "Spell_Nature_LightningShield" }, { "Restoration", "Spell_Nature_MagicImmunity" } },
	[8] = { { "Arcane", "Spell_Holy_MagicalSentry" }, { "Fire", "Spell_Fire_FireBolt02" }, { "Frost", "Spell_Frost_FrostBolt02" } },
	[9] = { { "Affliction", "Spell_Shadow_DeathCoil" }, { "Demonology", "Spell_Shadow_Metamorphosis" }, { "Destruction", "Spell_Shadow_RainOfFire" } },
	[11] = { { "Balance", "Spell_Nature_StarFall" }, { "Feral", "Ability_Racial_BearForm" }, { "Restoration", "Spell_Nature_HealingTouch" } },
}

------------------------------------------------------------------
-- state
------------------------------------------------------------------
local zones = {}            -- [zoneId] = { name, count }
local zoneOrder = {}        -- the list as drawn: the board's own zone first
local incomingZones = {}

local notices = {}          -- [zoneId] = { notice, ... }, once complete
local incomingNotices = {}  -- [zoneId] = notices still arriving

local posters = {}          -- [guid] = { state, items, points, owners, can }

-- Notices: what this reader in particular may see of a bot (BBRX), their Ledger
-- (BBLG) and the notices they carry (BBNA).
local extras = {}           -- [guid] = { zone, flags, temper, coin, area }
local incomingExtras = {}   -- [zoneId] = { [guid] = extra } until that zone's BBRE
local ledger                -- nil until the server has said
local mine = {}             -- { notice, ... }
local incomingMine = {}
local shownLedger = false

-- Nemeses (scripts/Custom/custom_nemesis.cpp): which bots on the board are
-- nemeses (BBNX), the hierarchy (BBHR) and the rumours (BBRU).
local nemesisOn = false
local nemesisOf = {}        -- [guid] = { zone, rank, warchief, scars, epithet }
local hierarchy = {}
local rumours = {}
local shownNemeses = false
-- Still arriving: [zoneId] = { [guid] = ... } until that zone's BBRE, and the
-- hierarchy and the rumours until their end markers. One table, not three
-- locals: the main chunk sits close to Lua 5.1's 200-local limit.
local pending = { nemesis = {}, hierarchy = {}, rumours = {}, mw = {}, writz = {}, shop = {}, killers = {}, writs = {} }

-- The board's newer pages and what they show, in one table for the same reason:
-- the Quartermaster (seals buy things), vengeance writs (a price on a killer),
-- and each zone's Most Wanted.
local BBX = {
	view = { shop = false, writs = false },
	shop = {}, seals = 0, shopLoaded = false, shopPending = false,
	writsOn = false, writsLoaded = false, writPending = false,
	killers = {}, writs = {}, amounts = {}, feePct = 10, hours = 24, earned = 0, earnedCount = 0,
	mw = {},          -- [zoneId] = { guid, by }: today's Most Wanted
	writOn = {},      -- [guid] = copper on a posted bot's head
	writZone = {},    -- [guid] = the zone that said so
}

local boardZone, shownZone, shownPoster

-- The zone list's first row: every contested zone at once.
local ALL_ZONES = 0
local allZones = { name = "Every contested zone", count = 0 }

-- The filter, saved per character. nil class means every class; a level bound
-- of nil means no bound on that side.
CENTURION_BountyBoardFilter = CENTURION_BountyBoardFilter or {}
local function Filter() return CENTURION_BountyBoardFilter end

-- When each zone's notices last arrived, so the every-zone view only asks again
-- for what has gone stale.
local fetchedAt = {}
local fetchQueue = {}
local page = 1
local zoneScroll = 0

-- The board's gossip menu, due any moment after BBOP. Kept short so a gossip
-- window opened later on somebody else is never swallowed.
local expectGossipUntil = 0

local function Request(payload)
	local me = UnitName("player")
	if SendAddonMessage and me then
		SendAddonMessage(REQUEST_PREFIX, "BOUNTY:" .. payload, "WHISPER", me)
	end
end

local function TreeOf(points)
	local best = 1
	for i = 2, 3 do
		if (points[i] or 0) > (points[best] or 0) then
			best = i
		end
	end
	return best
end

local function SpecName(class, points)
	local trees = TREES[class]
	return trees and trees[TreeOf(points)][1] or ""
end

local function ClassName(class)
	local token = CLASS_TOKEN[class]
	return token and LOCALIZED_CLASS_NAMES_MALE and LOCALIZED_CLASS_NAMES_MALE[token] or ""
end

local function SetInk(fs, colour)
	fs:SetTextColor(colour[1], colour[2], colour[3])
end

-- How ready a bot is for a fight, in words. The server sends the number only
-- to a Bloodhound or better.
local function TemperWord(temper)
	if not temper or temper < 0 then
		return nil
	elseif temper >= 80 then
		return "Spoiling for a fight"
	elseif temper >= 60 then
		return "Aggressive"
	elseif temper >= 40 then
		return "Steady"
	elseif temper >= 20 then
		return "Wary"
	end
	return "Timid"
end

local function MoneyWord(copper)
	if not copper or copper < 0 then
		return nil
	end
	local g = math.floor(copper / 10000)
	local s = math.floor((copper % 10000) / 100)
	local c = copper % 100
	if g > 0 then
		return string.format("%dg %ds %dc", g, s, c)
	elseif s > 0 then
		return string.format("%ds %dc", s, c)
	end
	return string.format("%dc", c)
end

local function DurationWord(seconds)
	seconds = math.max(0, seconds or 0)
	if seconds >= 3600 then
		return string.format("%dh %dm", math.floor(seconds / 3600), math.floor((seconds % 3600) / 60))
	end
	return string.format("%dm", math.ceil(seconds / 60))
end

local KIND_WORD = { H = "Hunt", M = "Mok'gora", R = "Recovery", P = "Posse" }

-- The nemesis helpers, in one table for the same reason as `pending`.
local NEM = {}

-- A nemesis's traits, bit N = entry N+1, in the server's order (custom_nemesis.cpp).
NEM.STRENGTHS = {
	"Iron Hide", "Spellward", "Fearless", "Unstoppable", "Unbound", "Unbowed", "Executioner", "Berserker", "Bodyguard",
}
NEM.WEAKNESSES = {
	"Thin-skinned", "Spell-sick", "Fire-scarred", "Frostbitten", "Shadow-shy", "Light-blind", "Venom-weak",
	"Arcane-addled", "Falters", "Clumsy",
}
NEM.ROMAN = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X" }

-- "Iron Hide, ?" - the known ones by name, a ? for each still hidden.
function NEM.TraitList(names, known, count)
	local out, shown = {}, 0
	for i = 1, #names do
		if math.floor((known or 0) / (2 ^ (i - 1))) % 2 == 1 then
			table.insert(out, names[i])
			shown = shown + 1
		end
	end
	for _ = shown + 1, (count or 0) do
		table.insert(out, "?")
	end
	return #out > 0 and table.concat(out, ", ") or "none"
end

function NEM.AgoWord(seconds)
	seconds = seconds or 0
	if seconds < 3600 then
		return math.max(1, math.floor(seconds / 60)) .. "m ago"
	elseif seconds < 86400 then
		return math.floor(seconds / 3600) .. "h ago"
	end
	return math.floor(seconds / 86400) .. "d ago"
end

-- Which parts of the Ledger the realm has switched on (BBLG's last field):
-- 1 ledger, 2 pardons, 4/8/16/32 the four rank perks, 64 titles.
local FEATURE = { ledger = 1, pardons = 2, perks = { 4, 8, 16, 32 }, titles = 64, shop = 256, mostWanted = 1024,
	posse = 2048 }

local function Has(l, bit)
	return math.floor((l.features or 255) / bit) % 2 == 1
end

local RANK_NAMES = { [0] = "Unranked", "Tracker", "Bloodhound", "Manhunter", "Headsman" }

-- What each Ledger rank reads off the board.
local RANK_PERKS = {
	"where in a zone their quarry was last seen",
	"how ready their quarry is for a fight",
	"how much coin their quarry carries",
	"two notices at once, a title and a tabard",
}

-- Why a notice cannot be taken, as the server codes it (custom_bounty_notices.cpp).
local WHY_NOT = {
	off   = "The board is not taking notices just now.",
	min   = "Come back at level 10.",
	tourn = "Tournament fighters have no business with the board.",
	gone  = "This notice has been torn down.",
	held  = "You already carry a notice on them.",
	wm    = "Hunting is War Mode business. Mok'gora is open to anyone.",
	level = "Not a fair fight - pick someone nearer your own level.",
	full  = "You carry as many notices as the board will trust you with.",
	taken = "Somebody else's challenge is already on its way to them.",
	none  = "They carry nothing of yours.",
	quest = "Your quest log is full.",
	grave = "That one has crawled out of a grave for somebody. The board will not post it until that is settled.",
	chief = "Only a zone's Warchief draws a posse.",
	group = "A posse needs a party - group up first.",
}

------------------------------------------------------------------
-- items
------------------------------------------------------------------
-- An off-screen tooltip that warms the item cache. GetItemInfo only answers
-- from the cache, and 3.3.5 has no event for when an answer lands, so every
-- item on a board is asked for the moment it arrives; by the time anybody
-- hovers it the tooltip has something to show.
local scanTip = CreateFrame("GameTooltip", "CENTURION_BountyBoardScanTooltip", UIParent, "GameTooltipTemplate")
scanTip:SetOwner(UIParent, "ANCHOR_NONE")

local function Warm(itemString)
	if itemString and not GetItemInfo(itemString) then
		scanTip:SetOwner(UIParent, "ANCHOR_NONE")
		scanTip:SetHyperlink(itemString)
	end
end

local function FullLink(itemString, quality)
	local _, link = GetItemInfo(itemString)
	if link then
		return link
	end
	-- The client names an uncached item when it draws the line, so a
	-- hand-built link still reads properly in chat.
	local colour = ITEM_QUALITY_COLORS[quality or 1]
	return (colour and colour.hex or "|cffffffff") .. "|H" .. itemString .. "|h[item]|h|r"
end

local function ItemClick(itemString, quality)
	if not itemString then
		return
	end
	if IsModifiedClick("CHATLINK") then
		if ChatEdit_InsertLink then
			ChatEdit_InsertLink(FullLink(itemString, quality))
		end
	elseif IsModifiedClick("DRESSUP") then
		if DressUpItemLink then
			DressUpItemLink(FullLink(itemString, quality))
		end
	end
end

-- Four hairlines in the item's quality colour. UI-ActionButton-Border is a
-- soft glow drawn far wider than the icon, and at icon size it collapses into
-- a coloured blob.
local function AddEdges(button, icon)
	button.edge = {}
	for e = 1, 4 do
		local t = button:CreateTexture(nil, "OVERLAY")
		t:SetTexture("Interface\\Buttons\\WHITE8X8")
		button.edge[e] = t
	end
	button.edge[1]:SetPoint("TOPLEFT", icon, "TOPLEFT")
	button.edge[1]:SetPoint("TOPRIGHT", icon, "TOPRIGHT")
	button.edge[1]:SetHeight(1)
	button.edge[2]:SetPoint("BOTTOMLEFT", icon, "BOTTOMLEFT")
	button.edge[2]:SetPoint("BOTTOMRIGHT", icon, "BOTTOMRIGHT")
	button.edge[2]:SetHeight(1)
	button.edge[3]:SetPoint("TOPLEFT", icon, "TOPLEFT")
	button.edge[3]:SetPoint("BOTTOMLEFT", icon, "BOTTOMLEFT")
	button.edge[3]:SetWidth(1)
	button.edge[4]:SetPoint("TOPRIGHT", icon, "TOPRIGHT")
	button.edge[4]:SetPoint("BOTTOMRIGHT", icon, "BOTTOMRIGHT")
	button.edge[4]:SetWidth(1)
end

local function SetEdgeQuality(button, quality)
	local colour = ITEM_QUALITY_COLORS[quality or 1]
	for e = 1, 4 do
		if colour and (quality or 0) >= 2 then
			button.edge[e]:SetVertexColor(colour.r, colour.g, colour.b)
			button.edge[e]:Show()
		else
			button.edge[e]:Hide()
		end
	end
end

local function MakeItemButton(parent, size)
	local b = CreateFrame("Button", nil, parent)
	b:SetWidth(size)
	b:SetHeight(size)
	b.icon = b:CreateTexture(nil, "ARTWORK")
	b.icon:SetAllPoints(b)
	b.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93)
	AddEdges(b, b.icon)
	b:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
	b:RegisterForClicks("LeftButtonUp")

	-- A piece the bot took off somebody's body: a blood-red corner, and whose it
	-- was in the tooltip.
	b.taken = b:CreateTexture(nil, "OVERLAY")
	b.taken:SetTexture("Interface\\Buttons\\WHITE8X8")
	b.taken:SetVertexColor(BLOOD[1] * 1.6, BLOOD[2], BLOOD[3], 0.95)
	b.taken:SetWidth(math.max(4, math.floor(size / 4)))
	b.taken:SetHeight(math.max(4, math.floor(size / 4)))
	b.taken:SetPoint("TOPRIGHT", b, "TOPRIGHT", 0, 0)
	b.taken:Hide()

	b:SetScript("OnEnter", function(self)
		if self.itemString then
			GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
			GameTooltip:SetHyperlink(self.itemString)
			if self.owner then
				GameTooltip:AddLine(" ")
				GameTooltip:AddLine("Taken from " .. self.owner .. "'s body", 1, 0.25, 0.25)
			end
			GameTooltip:Show()
		end
	end)
	b:SetScript("OnLeave", function() GameTooltip:Hide() end)
	b:SetScript("OnClick", function(self)
		ItemClick(self.itemString, self.quality)
	end)
	b:Hide()
	return b
end

local function ShowItem(b, id, quality, itemString, owner)
	b.itemString = itemString or ("item:" .. id)
	b.quality = quality
	b.owner = owner
	b.icon:SetTexture(GetItemIcon(id) or "Interface\\Icons\\INV_Misc_QuestionMark")
	SetEdgeQuality(b, quality)
	if owner then b.taken:Show() else b.taken:Hide() end
	b:Show()
end

------------------------------------------------------------------
-- fonts
------------------------------------------------------------------
local function MakeFont(name, file, size, colour, shadow)
	local f = CreateFont(name)
	f:SetFont(file, size)
	f:SetTextColor(colour[1], colour[2], colour[3])
	if shadow then
		f:SetShadowColor(shadow[1], shadow[2], shadow[3], 1)
		f:SetShadowOffset(1, -1)
	else
		f:SetShadowOffset(0, 0)
	end
	return f
end

local MORPHEUS = "Fonts\\MORPHEUS.ttf"
local FRIZ = "Fonts\\FRIZQT__.TTF"
local PAPER_SHADOW = { 200 / 255, 160 / 255, 90 / 255 }
local QUEST_SHADOW = { 0.49, 0.35, 0.05 }   -- QuestFont_Shadow_Huge

local fontWanted   = MakeFont("CenturionBountyFontWanted", MORPHEUS, 18, BLOOD, PAPER_SHADOW)
local fontWantedXL = MakeFont("CenturionBountyFontWantedXL", MORPHEUS, 34, BLOOD, PAPER_SHADOW)
local fontName     = MakeFont("CenturionBountyFontName", MORPHEUS, 15, { 0, 0, 0 })
local fontNameSmall = MakeFont("CenturionBountyFontNameSmall", MORPHEUS, 13, { 0, 0, 0 })
local fontNameXL   = MakeFont("CenturionBountyFontNameXL", MORPHEUS, 22, { 0, 0, 0 })
local fontHeading  = MakeFont("CenturionBountyFontHeading", MORPHEUS, 15, { 0, 0, 0 }, QUEST_SHADOW)
local fontInk      = MakeFont("CenturionBountyFontInk", FRIZ, 10, INK)
local fontInkSmall = MakeFont("CenturionBountyFontInkSmall", FRIZ, 9, INK)

-- A label that must stay on one line. In 3.3.5 a FontString given a width
-- wraps instead of clipping, and a wrapped label spills out of the bar or the
-- notice it sits on - "Eastern Plaguelands" did, and "Beast Mastery Hunter".
-- So these carry no width at all: the text is set, and the font stepped down
-- through the ones given until it fits. The last one stands either way.
local function FitText(fs, text, width, ...)
	fs:SetText(text)
	for i = 1, select("#", ...) do
		fs:SetFontObject((select(i, ...)))
		if fs:GetStringWidth() <= width then
			return true
		end
	end
	return false
end
local fontInkMed   = MakeFont("CenturionBountyFontInkMed", FRIZ, 11, INK)
local fontInkLarge = MakeFont("CenturionBountyFontInkLarge", FRIZ, 12, INK)
-- The zone list's last resort, for a long name beside a three-figure count.
BBX.fontZoneTiny = MakeFont("CenturionBountyFontZoneTiny", FRIZ, 9, { 1, 0.82, 0 }, { 0, 0, 0 })

------------------------------------------------------------------
-- the frame: the achievement frame's wood, header and category list
------------------------------------------------------------------
local board = CreateFrame("Frame", "CenturionBountyBoard", UIParent)
board:SetWidth(FW)
board:SetHeight(FH)
board:SetPoint("CENTER", UIParent, "CENTER", 0, -20)
board:SetFrameStrata("MEDIUM")
board:SetToplevel(true)
board:EnableMouse(true)
board:SetBackdrop({
	bgFile   = "Interface\\TutorialFrame\\TutorialFrameBackground",
	edgeFile = "Interface\\AchievementFrame\\UI-Achievement-WoodBorder",
	tile = true, tileSize = 32, edgeSize = 64,
	insets = { left = 16, right = 16, top = 16, bottom = 16 },
})
board:Hide()
tinsert(UISpecialFrames, "CenturionBountyBoard")

local function Corner(point, x, y, l, r, t, b)
	local tex = board:CreateTexture(nil, "BORDER")
	tex:SetTexture("Interface\\AchievementFrame\\UI-Achievement-WoodBorder-Corner")
	tex:SetWidth(64)
	tex:SetHeight(64)
	tex:SetPoint(point, board, point, x, y)
	tex:SetTexCoord(l, r, t, b)
end
Corner("TOPLEFT", 4, -2, 0, 1, 0, 1)
Corner("TOPRIGHT", -4, -2, 1, 0, 0, 1)
Corner("BOTTOMLEFT", 4, 3, 0, 1, 1, 0)
Corner("BOTTOMRIGHT", -4, 3, 1, 0, 1, 0)

-- The carved header: AchievementFrameHeader's pieces at its own offsets, with
-- the points plate widened to hold a zone name.
local HEADER = "Interface\\AchievementFrame\\UI-Achievement-Header"
local headerLeft = board:CreateTexture(nil, "ARTWORK")
headerLeft:SetTexture(HEADER)
headerLeft:SetWidth(512)
headerLeft:SetHeight(106)
headerLeft:SetPoint("BOTTOMLEFT", board, "TOPLEFT", 26, -39)
headerLeft:SetTexCoord(0, 1, 0, 0.4140625)

local headerRight = board:CreateTexture(nil, "ARTWORK")
headerRight:SetTexture(HEADER)
headerRight:SetWidth(215)
headerRight:SetHeight(100)
headerRight:SetPoint("BOTTOMLEFT", headerLeft, "BOTTOMRIGHT", 0, -6)
headerRight:SetTexCoord(0, 0.419921875, 0.4140625, 0.8046875)

local plate = board:CreateTexture(nil, "OVERLAY")
plate:SetTexture(HEADER)
plate:SetWidth(193)
plate:SetHeight(39)
plate:SetPoint("BOTTOM", board, "TOPLEFT", 26 + 363 + 20, -39 + 16)
plate:SetTexCoord(0.419921875, 0.6796875, 0.4140625, 0.56640625)

-- The plate's art fills rows 4-35 of its 39, with a dark band between the
-- rims at 14-24: one line fits inside it, the zone. The title sits on the
-- carved header just above the rim, clear of it.
local title = board:CreateFontString(nil, "OVERLAY", "GameFontNormal")
title:SetPoint("BOTTOM", plate, "TOP", 0, -2)
title:SetText("Bounty Board")

local plateZone = board:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
plateZone:SetPoint("CENTER", plate, "TOP", 0, -19)

local closeButton = CreateFrame("Button", nil, board, "UIPanelCloseButton")
closeButton:SetPoint("TOPRIGHT", board, "TOPRIGHT", -8, -8)
closeButton:SetFrameLevel(board:GetFrameLevel() + 5)

-- Forward declarations: the draw functions call each other and the buttons
-- built below close over them.
local DrawZones, DrawBoard, DrawPoster, ShowZone, ShowPoster

------------------------------------------------------------------
-- the zone list
------------------------------------------------------------------
local ZONE_ROWS = 18
local zoneButtons = {}

for i = 1, ZONE_ROWS do
	local b = CreateFrame("Button", nil, board)
	b:SetWidth(158)
	b:SetHeight(24)
	b:SetPoint("TOPLEFT", board, "TOPLEFT", 21, -24 - (i - 1) * 25)

	b.bg = b:CreateTexture(nil, "BACKGROUND")
	b.bg:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Category-Background")
	b.bg:SetPoint("TOPLEFT", b, "TOPLEFT")
	b.bg:SetPoint("TOPRIGHT", b, "TOPRIGHT")
	b.bg:SetHeight(32)
	b.bg:SetTexCoord(0, 0.6640625, 0, 1)

	b.sel = b:CreateTexture(nil, "BORDER")
	b.sel:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Category-Background")
	b.sel:SetAllPoints(b.bg)
	b.sel:SetTexCoord(0, 0.6640625, 0, 1)
	b.sel:SetBlendMode("ADD")
	b.sel:SetAlpha(0.6)
	b.sel:Hide()

	b.label = b:CreateFontString(nil, "OVERLAY", "GameFontNormal")
	b.label:SetPoint("LEFT", b, "TOPLEFT", 14, -13)
	b.label:SetJustifyH("LEFT")

	b.count = b:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
	b.count:SetPoint("RIGHT", b, "TOPRIGHT", -14, -13)

	local hl = b:CreateTexture(nil, "HIGHLIGHT")
	hl:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Category-Highlight")
	hl:SetBlendMode("ADD")
	hl:SetPoint("TOPLEFT", b, "TOPLEFT", 0, 0)
	hl:SetPoint("BOTTOMRIGHT", b, "BOTTOMRIGHT", -1, -7)
	hl:SetTexCoord(0, 0.6640625, 0, 1)

	b:SetScript("OnClick", function(self)
		if self.zoneId then
			PlaySound("igMainMenuOptionCheckBoxOn")
			ShowZone(self.zoneId)
		end
	end)
	b:Hide()
	zoneButtons[i] = b
end

local function ScrollZones(delta)
	if #zoneOrder <= ZONE_ROWS then
		return
	end
	zoneScroll = math.max(0, math.min(#zoneOrder - ZONE_ROWS, zoneScroll - delta))
	DrawZones()
end

board:EnableMouseWheel(true)
board:SetScript("OnMouseWheel", function(self, delta)
	ScrollZones(delta)
end)

-- There are more contested zones than rows, so the list scrolls - and says so,
-- with the scroll bar's own arrows in the gap beside it, where the achievement
-- frame keeps its category scroll bar.
local function ZoneArrow(direction, y, delta)
	local b = CreateFrame("Button", nil, board)
	b:SetWidth(24)
	b:SetHeight(24)
	b:SetPoint("TOPLEFT", board, "TOPLEFT", 186, y)
	local base = "Interface\\Buttons\\UI-ScrollBar-Scroll" .. direction .. "Button-"
	b:SetNormalTexture(base .. "Up")
	b:SetPushedTexture(base .. "Down")
	b:SetDisabledTexture(base .. "Disabled")
	b:SetHighlightTexture(base .. "Highlight", "ADD")
	b:SetScript("OnClick", function()
		PlaySound("UChatScrollButton")
		ScrollZones(delta)
	end)
	return b
end
local zonesUp = ZoneArrow("Up", -24, 1)
local zonesDown = ZoneArrow("Down", -24 - (ZONE_ROWS - 1) * 25, -1)

-- The bar between the arrows: a dark track and the stock knob, which shows
-- where in the list you are and can be dragged.
local zonesBar = CreateFrame("Slider", nil, board)
zonesBar:SetWidth(18)
zonesBar:SetPoint("TOP", zonesUp, "BOTTOM", 0, 2)
zonesBar:SetPoint("BOTTOM", zonesDown, "TOP", 0, -2)
zonesBar:SetOrientation("VERTICAL")
zonesBar:SetValueStep(1)
zonesBar:SetMinMaxValues(0, 1)
zonesBar:SetValue(0)
zonesBar:SetThumbTexture("Interface\\Buttons\\UI-ScrollBar-Knob")
zonesBar:GetThumbTexture():SetWidth(18)
zonesBar:GetThumbTexture():SetHeight(24)

-- The track is UIPanelScrollFrameTemplate's own: the long top piece of
-- UI-Character-ScrollBar run down to its 106-high bottom cap.
local zonesTrackBottom = board:CreateTexture(nil, "ARTWORK")
zonesTrackBottom:SetTexture("Interface\\PaperDollInfoFrame\\UI-Character-ScrollBar")
zonesTrackBottom:SetTexCoord(0.515625, 1.0, 0, 0.4140625)
zonesTrackBottom:SetWidth(31)
zonesTrackBottom:SetHeight(106)
zonesTrackBottom:SetPoint("BOTTOMLEFT", zonesDown, "BOTTOMLEFT", -4, -2)

local zonesTrackTop = board:CreateTexture(nil, "ARTWORK")
zonesTrackTop:SetTexture("Interface\\PaperDollInfoFrame\\UI-Character-ScrollBar")
zonesTrackTop:SetTexCoord(0, 0.484375, 0, 1.0)
zonesTrackTop:SetWidth(31)
zonesTrackTop:SetPoint("TOPLEFT", zonesUp, "TOPLEFT", -4, 5)
zonesTrackTop:SetPoint("BOTTOM", zonesTrackBottom, "TOP")

-- Set from DrawZones as well as by the mouse, so the drag handler ignores a
-- value that already matches.
zonesBar:SetScript("OnValueChanged", function(self, value)
	local row = math.floor(value + 0.5)
	if row ~= zoneScroll then
		zoneScroll = row
		DrawZones()
	end
end)

------------------------------------------------------------------
-- the board itself
------------------------------------------------------------------
local area = CreateFrame("Frame", nil, board)
area:SetWidth(530)
area:SetHeight(461)
area:SetPoint("TOPLEFT", board, "TOPLEFT", 218, -19)

local cork = area:CreateTexture(nil, "BACKGROUND")
cork:SetTexture("Interface\\AchievementFrame\\UI-Achievement-AchievementBackground")
cork:SetAllPoints(area)
cork:SetVertexColor(0.41, 0.31, 0.19)

-- The frame's lip throwing a shadow onto the board.
local shadeTop = area:CreateTexture(nil, "BORDER")
shadeTop:SetTexture("Interface\\Buttons\\WHITE8X8")
shadeTop:SetPoint("TOPLEFT", area, "TOPLEFT")
shadeTop:SetPoint("TOPRIGHT", area, "TOPRIGHT")
shadeTop:SetHeight(10)
shadeTop:SetGradientAlpha("VERTICAL", 0, 0, 0, 0, 0, 0, 0, 0.5)

local shadeLeft = area:CreateTexture(nil, "BORDER")
shadeLeft:SetTexture("Interface\\Buttons\\WHITE8X8")
shadeLeft:SetPoint("TOPLEFT", area, "TOPLEFT")
shadeLeft:SetPoint("BOTTOMLEFT", area, "BOTTOMLEFT")
shadeLeft:SetWidth(10)
shadeLeft:SetGradientAlpha("HORIZONTAL", 0, 0, 0, 0.5, 0, 0, 0, 0)

local emptyText = area:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
emptyText:SetPoint("CENTER", area, "CENTER", 0, 20)
emptyText:SetWidth(360)

local pageText = area:CreateFontString(nil, "OVERLAY", "GameFontNormal")
pageText:SetPoint("RIGHT", area, "BOTTOMRIGHT", -98, 20)

local function PageButton(texture, xOffset, step)
	local b = CreateFrame("Button", nil, area)
	b:SetWidth(32)
	b:SetHeight(32)
	b:SetPoint("BOTTOMRIGHT", area, "BOTTOMRIGHT", xOffset, 4)
	b:SetNormalTexture("Interface\\Buttons\\UI-SpellbookIcon-" .. texture .. "-Up")
	b:SetPushedTexture("Interface\\Buttons\\UI-SpellbookIcon-" .. texture .. "-Down")
	b:SetDisabledTexture("Interface\\Buttons\\UI-SpellbookIcon-" .. texture .. "-Disabled")
	b:SetHighlightTexture("Interface\\Buttons\\UI-Common-MouseHilight", "ADD")
	b:SetScript("OnClick", function()
		page = page + step
		PlaySound("igAbiliityPageTurn")
		DrawBoard()
	end)
	return b
end
local prevPage = PageButton("PrevPage", -54, -1)
local nextPage = PageButton("NextPage", -16, 1)

------------------------------------------------------------------
-- the filter bar
------------------------------------------------------------------
-- Along the foot of the board: who to show, by class and by level, so the
-- board answers "who out there is carrying what I want".
local FILTER_CLASSES = { 1, 2, 3, 4, 5, 7, 8, 9, 11 }

local filterLabel = area:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
filterLabel:SetPoint("LEFT", area, "BOTTOMLEFT", 12, 21)
filterLabel:SetText("Class")

local classDrop = CreateFrame("Frame", "CenturionBountyBoardClassDrop", area, "UIDropDownMenuTemplate")
classDrop:SetPoint("LEFT", filterLabel, "RIGHT", -12, -2)
UIDropDownMenu_SetWidth(classDrop, 92)

local levelLabel = area:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
levelLabel:SetPoint("LEFT", area, "BOTTOMLEFT", 186, 21)
levelLabel:SetText("Level")

local function LevelBox(name, anchor, x)
	local e = CreateFrame("EditBox", name, area, "InputBoxTemplate")
	e:SetWidth(24)
	e:SetHeight(20)
	e:SetPoint("LEFT", anchor, "RIGHT", x, 0)
	e:SetAutoFocus(false)
	e:SetNumeric(true)
	e:SetMaxLetters(2)
	e:SetJustifyH("CENTER")
	return e
end
local levelMin = LevelBox("CenturionBountyBoardLevelMin", levelLabel, 10)
local levelTo = area:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
levelTo:SetPoint("LEFT", levelMin, "RIGHT", 4, 0)
levelTo:SetText("to")
local levelMax = LevelBox("CenturionBountyBoardLevelMax", levelTo, 9)

local function ClassLabel(class)
	return class and ClassName(class) or "All classes"
end

local function Matches(n)
	local f = Filter()
	if f.class and n.class ~= f.class then
		return false
	end
	if f.minLevel and n.level < f.minLevel then
		return false
	end
	if f.maxLevel and n.level > f.maxLevel then
		return false
	end
	return true
end

local function IsFiltering()
	local f = Filter()
	return f.class ~= nil or f.minLevel ~= nil or f.maxLevel ~= nil
end

UIDropDownMenu_Initialize(classDrop, function()
	local function add(class)
		local info = UIDropDownMenu_CreateInfo()
		info.text = ClassLabel(class)
		info.checked = Filter().class == class
		info.func = function()
			Filter().class = class
			UIDropDownMenu_SetText(classDrop, ClassLabel(class))
			page = 1
			DrawBoard()
		end
		UIDropDownMenu_AddButton(info)
	end
	add(nil)
	for _, class in ipairs(FILTER_CLASSES) do
		add(class)
	end
end)

-- A level box applies as it is typed; an empty box is no bound.
local function ReadLevels()
	local lo, hi = tonumber(levelMin:GetText()), tonumber(levelMax:GetText())
	Filter().minLevel = (lo and lo > 0) and lo or nil
	Filter().maxLevel = (hi and hi > 0) and hi or nil
	page = 1
	DrawBoard()
end
for _, e in ipairs({ levelMin, levelMax }) do
	e:SetScript("OnTextChanged", function(self, userInput)
		if userInput ~= false then ReadLevels() end
	end)
	e:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
	e:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
end

local function ShowFilter()
	local f = Filter()
	UIDropDownMenu_SetText(classDrop, ClassLabel(f.class))
	levelMin:SetText(f.minLevel and tostring(f.minLevel) or "")
	levelMax:SetText(f.maxLevel and tostring(f.maxLevel) or "")
end

------------------------------------------------------------------
-- a notice
------------------------------------------------------------------
local cards = {}

for i = 1, NOTICES_PER_PAGE do
	local c = CreateFrame("Button", nil, area)
	c:SetWidth(160)
	c:SetHeight(132)
	c:SetPoint("TOPLEFT", area, "TOPLEFT", 13 + ((i - 1) % 3) * 172, -8 - math.floor((i - 1) / 3) * 138)

	c.shadow = c:CreateTexture(nil, "BACKGROUND")
	c.shadow:SetTexture("Interface\\Buttons\\WHITE8X8")
	c.shadow:SetVertexColor(0, 0, 0, 0.43)
	c.shadow:SetPoint("TOPLEFT", c, "TOPLEFT", 4, -5)
	c.shadow:SetPoint("BOTTOMRIGHT", c, "BOTTOMRIGHT", 4, -5)

	c.paper = c:CreateTexture(nil, "BORDER")
	c.paper:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Parchment-Horizontal")
	c.paper:SetAllPoints(c)
	c.paper:SetTexCoord(0.02, 0.98, 0.04, 0.96)

	c.wanted = c:CreateFontString(nil, "OVERLAY")
	c.wanted:SetFontObject(fontWanted)
	c.wanted:SetPoint("TOP", c, "TOP", 0, -10)
	c.wanted:SetText("Wanted")

	-- A killer's notice gets the skulls.
	c.skullLeft = c:CreateTexture(nil, "OVERLAY")
	c.skullLeft:SetTexture("Interface\\TargetingFrame\\UI-TargetingFrame-Skull")
	c.skullLeft:SetWidth(18)
	c.skullLeft:SetHeight(18)
	c.skullLeft:SetPoint("TOPLEFT", c, "TOPLEFT", 10, -11)
	c.skullRight = c:CreateTexture(nil, "OVERLAY")
	c.skullRight:SetTexture("Interface\\TargetingFrame\\UI-TargetingFrame-Skull")
	c.skullRight:SetWidth(18)
	c.skullRight:SetHeight(18)
	c.skullRight:SetPoint("TOPRIGHT", c, "TOPRIGHT", -10, -11)

	c.portrait = c:CreateTexture(nil, "ARTWORK")
	c.portrait:SetTexture("Interface\\TargetingFrame\\UI-Classes-Circles")
	c.portrait:SetWidth(36)
	c.portrait:SetHeight(36)
	c.portrait:SetPoint("TOPLEFT", c, "TOPLEFT", 12, -38)

	c.ring = c:CreateTexture(nil, "OVERLAY")
	c.ring:SetTexture("Interface\\AchievementFrame\\UI-Achievement-IconFrame")
	c.ring:SetWidth(48)
	c.ring:SetHeight(48)
	c.ring:SetPoint("TOPLEFT", c, "TOPLEFT", 6, -32)
	c.ring:SetTexCoord(0, 0.5625, 0, 0.5625)

	c.name = c:CreateFontString(nil, "OVERLAY")
	c.name:SetFontObject(fontName)
	c.name:SetPoint("LEFT", c, "TOPLEFT", 58, -47)
	c.name:SetJustifyH("LEFT")

	c.line1 = c:CreateFontString(nil, "OVERLAY")
	c.line1:SetFontObject(fontInk)
	c.line1:SetPoint("LEFT", c, "TOPLEFT", 58, -62)
	c.line1:SetJustifyH("LEFT")

	c.line2 = c:CreateFontString(nil, "OVERLAY")
	c.line2:SetFontObject(fontInk)
	c.line2:SetPoint("LEFT", c, "TOPLEFT", 58, -75)
	c.line2:SetJustifyH("LEFT")

	-- Where the bot was sighted, shown only when the board reads every zone.
	c.zone = c:CreateFontString(nil, "OVERLAY")
	c.zone:SetFontObject(fontInkSmall)
	c.zone:SetPoint("CENTER", c, "TOP", 0, -88)

	-- The icons are part of the notice and take no mouse of their own: a notice
	-- only knows each piece's id, not its suffix or enchant, so a tooltip here
	-- would describe the wrong item. Clicking reads the notice, whose poster
	-- carries the real thing.
	c.items = {}
	for k = 1, 5 do
		local b = MakeItemButton(c, 20)
		b:SetPoint("TOPLEFT", c, "TOPLEFT", 10 + (k - 1) * 23, -97)
		b:EnableMouse(false)
		c.items[k] = b
	end

	c.empty = c:CreateFontString(nil, "OVERLAY")
	c.empty:SetFontObject(fontInkMed)
	c.empty:SetPoint("CENTER", c, "TOP", 0, -107)
	c.empty:SetText("Nothing worth taking.")

	c.more = c:CreateFontString(nil, "OVERLAY")
	c.more:SetFontObject(fontInkLarge)
	c.more:SetPoint("LEFT", c, "TOPLEFT", 10 + 5 * 23 + 3, -107)

	c.footer = c:CreateFontString(nil, "OVERLAY")
	c.footer:SetFontObject(fontInkMed)
	c.footer:SetPoint("CENTER", c, "BOTTOM", 0, 9)

	c:SetHighlightTexture("Interface\\AchievementFrame\\UI-Achievement-Parchment-Highlight", "ADD")
	c:GetHighlightTexture():SetAlpha(0.9)

	c:SetScript("OnClick", function(self)
		if self.guid then
			ShowPoster(self.guid)
		end
	end)
	c:Hide()
	cards[i] = c
end

local function FillCard(c, n)
	c.guid = n.guid
	local tc = CLASS_ICON_TCOORDS and CLASS_ICON_TCOORDS[CLASS_TOKEN[n.class] or ""]
	if tc then
		c.portrait:SetTexCoord(tc[1], tc[2], tc[3], tc[4])
		c.portrait:Show()
	else
		c.portrait:Hide()
	end

	-- 96 is what is left of the notice beside the portrait.
	FitText(c.name, n.first, 96, fontName, fontNameSmall)
	FitText(c.line1, string.format("Level %d %s", n.level, RACE_NAME[n.race] or ""), 96, fontInk, fontInkSmall)
	local spec = SpecName(n.class, n.points)
	if not FitText(c.line2, spec .. " " .. ClassName(n.class), 96, fontInk, fontInkSmall) then
		-- The class is on the portrait already; the spec is what only words say.
		FitText(c.line2, spec, 96, fontInk, fontInkSmall)
	end

	for k = 1, 5 do
		local it = n.items[k]
		if it then
			ShowItem(c.items[k], it.id, it.quality)
		else
			c.items[k]:Hide()
		end
	end

	-- The zone when the board reads every zone; where in it, for a Tracker.
	local x = extras[n.guid]
	local area = x and x.area ~= "" and x.area or nil
	if shownZone == ALL_ZONES then
		local where = zones[n.zone] and zones[n.zone].name or ""
		FitText(c.zone, area and (area .. ", " .. where) or where, 150, fontInkSmall)
		c.zone:Show()
	elseif area then
		FitText(c.zone, "near " .. area, 150, fontInkSmall)
		c.zone:Show()
	else
		c.zone:Hide()
	end

	-- The heading says what the notice is to this reader: a thief with their
	-- gear, one they have already taken, or one somebody's Mok'gora has
	-- spoken for. Otherwise it is just wanted.
	-- A nemesis is known by its epithet, which takes the spec's line.
	local nem = nemesisOf[n.guid]
	if nem and nem.epithet ~= "" then
		FitText(c.line2, nem.epithet, 96, fontInk, fontInkSmall)
	end

	local flags = x and x.flags or 0
	local mw = BBX.mw[n.zone]
	local mostWanted = mw and mw.guid == n.guid
	if flags % 4 >= 2 then
		c.wanted:SetText("Thief")
	elseif flags % 2 == 1 then
		c.wanted:SetText("Taken")
	elseif mostWanted then
		c.wanted:SetText("Most Wanted")
	elseif nem then
		c.wanted:SetText(nem.warchief and "Warchief" or ("Nemesis " .. (NEM.ROMAN[nem.rank] or nem.rank)))
	elseif flags >= 4 then
		c.wanted:SetText("Spoken For")
	else
		c.wanted:SetText("Wanted")
	end

	c.more:SetText((n.spoils > #n.items) and ("+" .. (n.spoils - #n.items)) or "")
	if n.spoils == 0 then c.empty:Show() else c.empty:Hide() end

	-- The kills, or the name of whoever collected on today's Most Wanted, and
	-- the price on its head if somebody has posted a writ.
	local footer = (mostWanted and mw.by ~= "") and ("Collected by " .. mw.by) or ("Player kills: " .. n.kills)
	if BBX.writOn[n.guid] then
		footer = footer .. "  -  writ " .. BBX.ShortMoney(BBX.writOn[n.guid])
	end
	FitText(c.footer, footer, 150, fontInkMed, fontInk, fontInkSmall)
	SetInk(c.footer, (n.kills > 0 or BBX.writOn[n.guid]) and BLOOD or INK)
	if n.kills > 0 then
		c.skullLeft:Show()
		c.skullRight:Show()
	else
		c.skullLeft:Hide()
		c.skullRight:Hide()
	end
	c:Show()
end

------------------------------------------------------------------
-- the poster
------------------------------------------------------------------
local poster = CreateFrame("Frame", nil, area)
poster:SetWidth(390)
poster:SetHeight(411)
poster:SetPoint("TOPLEFT", area, "TOPLEFT", 70, -10)
poster:Hide()

local posterShadow = poster:CreateTexture(nil, "BACKGROUND")
posterShadow:SetTexture("Interface\\Buttons\\WHITE8X8")
posterShadow:SetVertexColor(0, 0, 0, 0.47)
posterShadow:SetPoint("TOPLEFT", poster, "TOPLEFT", 6, -7)
posterShadow:SetPoint("BOTTOMRIGHT", poster, "BOTTOMRIGHT", 6, -7)

local posterPaper = poster:CreateTexture(nil, "BORDER")
posterPaper:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Parchment")
posterPaper:SetAllPoints(poster)
posterPaper:SetTexCoord(0.03, 0.97, 0.02, 0.98)

local pWanted = poster:CreateFontString(nil, "OVERLAY")
pWanted:SetFontObject(fontWantedXL)
pWanted:SetPoint("CENTER", poster, "TOP", 0, -28)
pWanted:SetText("Wanted")

local pSkullLeft = poster:CreateTexture(nil, "OVERLAY")
pSkullLeft:SetTexture("Interface\\TargetingFrame\\UI-TargetingFrame-Skull")
pSkullLeft:SetWidth(24)
pSkullLeft:SetHeight(24)
pSkullLeft:SetPoint("CENTER", poster, "TOP", -98, -28)
local pSkullRight = poster:CreateTexture(nil, "OVERLAY")
pSkullRight:SetTexture("Interface\\TargetingFrame\\UI-TargetingFrame-Skull")
pSkullRight:SetWidth(24)
pSkullRight:SetHeight(24)
pSkullRight:SetPoint("CENTER", poster, "TOP", 98, -28)

local pPortrait = poster:CreateTexture(nil, "ARTWORK")
pPortrait:SetTexture("Interface\\TargetingFrame\\UI-Classes-Circles")
pPortrait:SetWidth(46)
pPortrait:SetHeight(46)
pPortrait:SetPoint("TOP", poster, "TOP", 0, -51)

local pRing = poster:CreateTexture(nil, "OVERLAY")
pRing:SetTexture("Interface\\AchievementFrame\\UI-Achievement-IconFrame")
pRing:SetWidth(60)
pRing:SetHeight(60)
pRing:SetPoint("TOP", poster, "TOP", 0, -44)
pRing:SetTexCoord(0, 0.5625, 0, 0.5625)

local pName = poster:CreateFontString(nil, "OVERLAY")
pName:SetFontObject(fontNameXL)
pName:SetPoint("CENTER", poster, "TOP", 0, -118)

local pDesc = poster:CreateFontString(nil, "OVERLAY")
pDesc:SetFontObject(fontInkMed)
pDesc:SetPoint("CENTER", poster, "TOP", 0, -136)

local pKills = poster:CreateFontString(nil, "OVERLAY")
pKills:SetFontObject(fontInkMed)
pKills:SetPoint("CENTER", poster, "TOP", 0, -150)

local pRule = poster:CreateTexture(nil, "ARTWORK")
pRule:SetTexture("Interface\\QuestFrame\\UI-HorizontalBreak")
pRule:SetPoint("TOPLEFT", poster, "TOPLEFT", 20, -156)
pRule:SetWidth(350)
pRule:SetHeight(16)

local function Heading(text, y)
	local fs = poster:CreateFontString(nil, "OVERLAY")
	fs:SetFontObject(fontHeading)
	fs:SetPoint("LEFT", poster, "TOPLEFT", 22, -y)
	fs:SetText(text)
	return fs
end

local pDisciplineHead = Heading("Discipline", 182)

local pTrees = {}
for i = 1, 3 do
	local t = {}
	t.icon = poster:CreateTexture(nil, "ARTWORK")
	t.icon:SetWidth(26)
	t.icon:SetHeight(26)
	t.icon:SetPoint("TOPLEFT", poster, "TOPLEFT", 22 + (i - 1) * 120, -192)
	t.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93)
	t.name = poster:CreateFontString(nil, "OVERLAY")
	t.name:SetFontObject(fontInkMed)
	t.name:SetPoint("LEFT", t.icon, "RIGHT", 4, 6)
	t.points = poster:CreateFontString(nil, "OVERLAY")
	t.points:SetFontObject(fontInk)
	t.points:SetPoint("LEFT", t.icon, "RIGHT", 4, -7)
	pTrees[i] = t
end

-- The talent split is all a notice says about the build: which trees, how
-- deep. The individual talents were too much.
local pBodyHead = Heading("On their body", 234)
local pBody = {}
for k = 1, 20 do
	local b = MakeItemButton(poster, 30)
	b:SetPoint("TOPLEFT", poster, "TOPLEFT", 22 + ((k - 1) % 10) * 34, -244 - math.floor((k - 1) / 10) * 33)
	pBody[k] = b
end

-- Two rows for the packs now that the talents are gone: a bot hoards.
local pPacksHead = Heading("In their packs", 320)
local pPacks = {}
for k = 1, 20 do
	local b = MakeItemButton(poster, 30)
	b:SetPoint("TOPLEFT", poster, "TOPLEFT", 22 + ((k - 1) % 10) * 34, -330 - math.floor((k - 1) / 10) * 33)
	pPacks[k] = b
end

local pPacksMore = poster:CreateFontString(nil, "OVERLAY")
pPacksMore:SetFontObject(fontInkLarge)
pPacksMore:SetPoint("LEFT", poster, "TOPLEFT", 22 + 9 * 34 + 4, -378)

local pBodyNone = poster:CreateFontString(nil, "OVERLAY")
pBodyNone:SetFontObject(fontInkMed)
pBodyNone:SetPoint("LEFT", poster, "TOPLEFT", 22, -258)
pBodyNone:SetText("Nothing worth the taking.")

local pPacksNone = poster:CreateFontString(nil, "OVERLAY")
pPacksNone:SetFontObject(fontInkMed)
pPacksNone:SetPoint("LEFT", poster, "TOPLEFT", 22, -344)
pPacksNone:SetText("Nothing worth the taking.")

local pHint = poster:CreateFontString(nil, "OVERLAY")
pHint:SetFontObject(fontInk)
pHint:SetPoint("CENTER", poster, "BOTTOM", 0, 12)
pHint:SetText("Hover for the item, shift-click to link, ctrl-click to try on.")

-- What shows while the notice is being fetched, or once it has gone.
local pStatus = poster:CreateFontString(nil, "OVERLAY")
pStatus:SetFontObject(fontInkLarge)
pStatus:SetPoint("CENTER", poster, "TOP", 0, -260)
pStatus:SetWidth(330)

-- Everything below the rule, hidden together while there is nothing to show.
local posterBody = { pDisciplineHead, pBodyHead, pPacksHead, pHint }

local backButton = CreateFrame("Button", nil, area, "UIPanelButtonTemplate")
backButton:SetWidth(140)
backButton:SetHeight(22)
backButton:SetPoint("BOTTOMRIGHT", area, "BOTTOMRIGHT", -12, 8)
backButton:SetText("Back to the board")
backButton:SetScript("OnClick", function()
	PlaySound("igQuestLogClose")
	shownPoster = nil
	shownLedger = false
	shownNemeses = false
	BBX.view.shop = false
	BBX.view.writs = false
	DrawBoard()
end)
backButton:Hide()

------------------------------------------------------------------
-- taking a notice off the poster
------------------------------------------------------------------
-- Three ways to take one, along the foot of the board under the poster. The
-- server says which this reader may take (BBPX) and why not, which is what the
-- tooltip on a greyed button reads. "Take it back" only shows on a bot that
-- carries something of the reader's.
local TAKE_KINDS = {
	{ code = "H", label = "Hunt them",
	  tip = "Take the notice. Find them and kill them, then touch any bounty board. War Mode only." },
	{ code = "M", label = "Mok'gora",
	  tip = "Take the notice. They come to you and challenge you to a duel to the death - answer it. "
	     .. "Refuse, and they will come for you anyway, War Mode or not." },
	{ code = "R", label = "Take it back",
	  tip = "They carry gear taken from your body. Until one of you is dead or it is gone from their packs, "
	     .. "they are your enemy and you are theirs - War Mode or not." },
	{ code = "P", label = "Raise a posse",
	  tip = "Take the notice for your whole party: everybody in it here in the zone gets a copy and their own pay. "
	     .. "The Warchief is fair game to all of you, War Mode or not. Bring it down together." },
}

local takeButtons = {}
local takePending = false

for i, kind in ipairs(TAKE_KINDS) do
	local b = CreateFrame("Button", nil, area, "UIPanelButtonTemplate")
	b:SetWidth(104)
	b:SetHeight(22)
	b:SetPoint("BOTTOMLEFT", area, "BOTTOMLEFT", 12 + (i - 1) * 108, 8)
	b:SetText(kind.label)
	b.kind = kind
	b:SetScript("OnClick", function(self)
		if shownPoster and not takePending then
			takePending = true
			PlaySound("igQuestListOpen")
			Request("TAKE:" .. shownPoster .. ":" .. self.kind.code)
			DrawPoster()
		end
	end)
	b:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_TOP")
		GameTooltip:AddLine(self.kind.label, 1, 0.82, 0)
		GameTooltip:AddLine(self.kind.tip, 1, 1, 1, true)
		if self.why then
			GameTooltip:AddLine(" ")
			GameTooltip:AddLine(self.why, 1, 0.25, 0.25, true)
		end
		GameTooltip:Show()
	end)
	b:SetScript("OnLeave", function() GameTooltip:Hide() end)
	b:Hide()
	takeButtons[i] = b
end

local function DrawTakeButtons(p)
	local can = p and p.state == "ok" and p.can
	local x = 12
	for _, b in ipairs(takeButtons) do
		local code = can and can[b.kind.code]
		if not code or code == "off" or (b.kind.code == "R" and code == "none") or (b.kind.code == "P" and code == "chief") then
			b:Hide()
		else
			b.why = (code ~= "ok") and (WHY_NOT[code] or "The board will not give you that notice.") or nil
			if code == "ok" and not takePending then b:Enable() else b:Disable() end
			-- Side by side, whichever are showing.
			b:ClearAllPoints()
			b:SetPoint("BOTTOMLEFT", area, "BOTTOMLEFT", x, 8)
			x = x + 108
			b:Show()
		end
	end
end

------------------------------------------------------------------
-- the Hunter's Ledger, the Quartermaster and the writs
------------------------------------------------------------------
-- Sheets pinned where the poster goes. The Ledger reads top to bottom in the
-- order a hunter asks: what am I carrying and what do I do with it, what are my
-- seals for, and what does the next rank give me.

-- Shadow and parchment under a sheet, like the poster's.
function BBX.Paper(sheet)
	sheet:SetWidth(390)
	sheet:SetHeight(411)
	sheet:SetPoint("TOPLEFT", area, "TOPLEFT", 70, -10)
	sheet:Hide()
	local shadow = sheet:CreateTexture(nil, "BACKGROUND")
	shadow:SetTexture("Interface\\Buttons\\WHITE8X8")
	shadow:SetVertexColor(0, 0, 0, 0.47)
	shadow:SetPoint("TOPLEFT", sheet, "TOPLEFT", 6, -7)
	shadow:SetPoint("BOTTOMRIGHT", sheet, "BOTTOMRIGHT", 6, -7)
	local paper = sheet:CreateTexture(nil, "BORDER")
	paper:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Parchment")
	paper:SetAllPoints(sheet)
	paper:SetTexCoord(0.03, 0.97, 0.02, 0.98)
end

-- A line on a sheet: centred under its top, or from the left at x.
function BBX.Text(sheet, font, y, x)
	local fs = sheet:CreateFontString(nil, "OVERLAY")
	fs:SetFontObject(font)
	if x then
		fs:SetPoint("LEFT", sheet, "TOPLEFT", x, -y)
	else
		fs:SetPoint("CENTER", sheet, "TOP", 0, -y)
	end
	return fs
end

function BBX.Button(parent, width, height, label)
	local b = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
	b:SetWidth(width)
	b:SetHeight(height)
	b:SetText(label)
	return b
end

function BBX.Rule(sheet, y)
	local rule = sheet:CreateTexture(nil, "ARTWORK")
	rule:SetTexture("Interface\\QuestFrame\\UI-HorizontalBreak")
	rule:SetPoint("TOPLEFT", sheet, "TOPLEFT", 20, -y)
	rule:SetWidth(350)
	rule:SetHeight(16)
	return rule
end

-- "25g", "50s", "1g 50s": short enough for a button.
function BBX.ShortMoney(copper)
	copper = copper or 0
	local g = math.floor(copper / 10000)
	local sv = math.floor((copper % 10000) / 100)
	if g > 0 and sv > 0 then
		return g .. "g " .. sv .. "s"
	elseif g > 0 then
		return g .. "g"
	elseif sv > 0 then
		return sv .. "s"
	end
	return (copper % 100) .. "c"
end

local ledgerSheet = CreateFrame("Frame", nil, area)
BBX.Paper(ledgerSheet)

local DrawLedger
do
	local function T(font, y, x)
		return BBX.Text(ledgerSheet, font, y, x)
	end

	local title = T(fontWantedXL, 28)
	title:SetText("Hunter's Ledger")
	local rankName = T(fontNameXL, 60)
	local progress = T(fontInkMed, 82)

	-- The way to the next rank: a dark groove and a blood-red fill.
	local barBack = ledgerSheet:CreateTexture(nil, "ARTWORK")
	barBack:SetTexture("Interface\\Buttons\\WHITE8X8")
	barBack:SetVertexColor(INK[1], INK[2], INK[3], 0.35)
	barBack:SetWidth(300)
	barBack:SetHeight(8)
	barBack:SetPoint("TOP", ledgerSheet, "TOP", 0, -94)
	local barFill = ledgerSheet:CreateTexture(nil, "OVERLAY")
	barFill:SetTexture("Interface\\Buttons\\WHITE8X8")
	barFill:SetVertexColor(BLOOD[1], BLOOD[2], BLOOD[3], 0.9)
	barFill:SetHeight(8)
	barFill:SetPoint("TOPLEFT", barBack, "TOPLEFT", 0, 0)

	BBX.Rule(ledgerSheet, 104)

	-- 1. What you carry, and what to do with it.
	local noticesHead = T(fontHeading, 128, 22)
	noticesHead:SetText("Your notices")
	local rows = {}
	for i = 1, 4 do
		local y = 128 + i * 17
		local row = { text = T(fontInk, y, 22) }
		row.drop = BBX.Button(ledgerSheet, 64, 16, "Tear up")
		row.drop:SetPoint("RIGHT", ledgerSheet, "TOPRIGHT", -20, -y)
		row.drop:SetScript("OnClick", function(self)
			if self.kind and self.slot then
				PlaySound("igQuestLogAbandonQuest")
				Request("DROP:" .. self.kind .. ":" .. self.slot)
			end
		end)
		row.drop:SetScript("OnEnter", function(self)
			GameTooltip:SetOwner(self, "ANCHOR_TOP")
			GameTooltip:AddLine("Tear up the notice", 1, 0.82, 0)
			if self.kind == "M" then
				GameTooltip:AddLine("A Mok'gora torn up is a Mok'gora refused: they will come for you anyway.", 1, 0.25, 0.25, true)
			else
				GameTooltip:AddLine("It goes back on the board. Nothing is paid.", 1, 1, 1, true)
			end
			GameTooltip:Show()
		end)
		row.drop:SetScript("OnLeave", function() GameTooltip:Hide() end)
		row.drop:Hide()
		rows[i] = row
	end

	-- 2. Seals: how many, what they are, and where they go.
	local sealsHead = T(fontHeading, 222, 22)
	sealsHead:SetText("Seals")
	local sealsCount = T(fontNameXL, 222, 84)
	local sealsLine = T(fontInkSmall, 242, 22)
	local spend = BBX.Button(ledgerSheet, 112, 20, "Spend seals")
	spend:SetPoint("RIGHT", ledgerSheet, "TOPRIGHT", -20, -222)
	spend:SetScript("OnClick", function()
		PlaySound("igQuestLogOpen")
		shownLedger = false
		BBX.view.shop = true
		BBX.view.writs = false
		BBX.shopLoaded = false
		Request("SHOP:0")
		DrawBoard()
	end)

	-- 3. Ranks: each one reads more off a poster.
	local ranksHead = T(fontHeading, 268, 22)
	ranksHead:SetText("Ranks")
	local ranksNote = T(fontInkSmall, 268, 84)
	ranksNote:SetText("each one lets you read more off a poster")
	local rankRows = {}
	for i = 1, 4 do
		local y = 268 + i * 18
		local icon = ledgerSheet:CreateTexture(nil, "OVERLAY")
		icon:SetWidth(14)
		icon:SetHeight(14)
		icon:SetPoint("LEFT", ledgerSheet, "TOPLEFT", 22, -y)
		rankRows[i] = { icon = icon, text = T(fontInk, y, 40) }
	end

	-- 4. Titles, and the tally.
	local titles = T(fontInkSmall, 366, 22)
	local tally = T(fontInkSmall, 384, 22)

	DrawLedger = function()
		local l = ledger
		if not l then
			rankName:SetText("")
			progress:SetText("Reading the ledger...")
			barFill:Hide()
			for i = 1, #rows do
				rows[i].text:SetText("")
				rows[i].drop:Hide()
			end
			sealsCount:SetText("")
			sealsLine:SetText("")
			spend:Hide()
			for i = 1, #rankRows do
				rankRows[i].icon:Hide()
				rankRows[i].text:SetText("")
			end
			titles:SetText("")
			tally:SetText("")
			return
		end

		rankName:SetText(RANK_NAMES[l.rank] or "")
		if not Has(l, FEATURE.ledger) then
			progress:SetText("The Ledger is closed on this realm: ranks stand still.")
			barFill:SetWidth(math.max(1, math.floor(300 * math.min(1, l.next > 0 and l.collected / l.next or 1))))
		elseif l.next > 0 then
			FitText(progress, string.format("Rank %d of 4  -  %d of %d notices to %s", l.rank, l.collected, l.next,
				RANK_NAMES[l.rank + 1] or "the next rank"), 350, fontInkMed, fontInk)
			barFill:SetWidth(math.max(1, math.floor(300 * math.max(0, math.min(1, l.collected / l.next)))))
		else
			progress:SetText(string.format("Every rank is yours - %d notices collected", l.collected))
			barFill:SetWidth(300)
		end
		barFill:Show()

		for i, row in ipairs(rows) do
			local n = mine[i]
			if n then
				local status = n.complete and "done - touch any board to collect" or (DurationWord(n.expiresIn) .. " left")
				FitText(row.text, string.format("%s: %s (%d %s)  -  %s", KIND_WORD[n.kind] or n.kind, n.first, n.level,
					ClassName(n.class), status), n.complete and 340 or 270, fontInk, fontInkSmall)
				SetInk(row.text, n.complete and BLOOD or INK)
				row.drop.kind = n.kind
				row.drop.slot = n.slot
				if n.complete then row.drop:Hide() else row.drop:Show() end
			else
				row.text:SetText(i == 1 and #mine == 0 and "None. Click a poster on the board to take one down." or "")
				SetInk(row.text, INK)
				row.drop:Hide()
			end
		end

		sealsCount:SetText(tostring(l.seals))
		if Has(l, FEATURE.shop) then
			FitText(sealsLine, "Every notice pays some - more for a posse, a Most Wanted or a nemesis.", 350, fontInkSmall)
			spend:Show()
		else
			FitText(sealsLine, "Every notice pays some. Nobody on this realm is taking them just now.", 350, fontInkSmall)
			spend:Hide()
		end

		for i, r in ipairs(rankRows) do
			local perkOn = Has(l, FEATURE.ledger) and Has(l, FEATURE.perks[i])
			local at = l.rankAt and l.rankAt[i]
			FitText(r.text, string.format("%s%s: %s%s", RANK_NAMES[i], (at and at > 0) and (" (" .. at .. ")") or "",
				RANK_PERKS[i], perkOn and "" or " - not on this realm"), 330, fontInk, fontInkSmall)
			if perkOn and l.rank >= i then
				r.icon:SetTexture("Interface\\RaidFrame\\ReadyCheck-Ready")
				r.icon:SetAlpha(1)
				SetInk(r.text, BLOOD)
			else
				r.icon:SetTexture("Interface\\LFGFrame\\UI-LFG-ICON-LOCK")
				r.icon:SetAlpha(0.55)
				r.text:SetTextColor(INK[1], INK[2], INK[3], 0.55)
			end
			r.icon:Show()
		end

		if Has(l, FEATURE.titles) then
			FitText(titles, string.format("\"the Relentless\": a notice from every contested zone - %d of %d.",
				l.zonesDone, l.zonesTotal), 350, fontInkSmall)
		else
			titles:SetText("")
		end
		FitText(tally, string.format("Collected: %d hunt%s, %d Mok'gora, %d recover%s, %d posse%s.", l.hunts,
			l.hunts == 1 and "" or "s", l.mokgora, l.recovered, l.recovered == 1 and "y" or "ies", l.posses or 0,
			(l.posses or 0) == 1 and "" or "s"), 350, fontInkSmall)
	end
end

-- The Quartermaster: what seals buy.
BBX.shopSheet = CreateFrame("Frame", nil, area)
BBX.Paper(BBX.shopSheet)
do
	local sheet = BBX.shopSheet
	local function T(font, y, x)
		return BBX.Text(sheet, font, y, x)
	end

	local title = T(fontWantedXL, 28)
	title:SetText("Quartermaster")
	local balance = T(fontInkMed, 54)
	BBX.Rule(sheet, 64)

	local ROWS = 11
	local rows = {}
	for i = 1, ROWS do
		local y = 92 + (i - 1) * 25
		local row = CreateFrame("Button", nil, sheet)
		row:SetWidth(240)
		row:SetHeight(22)
		row:SetPoint("LEFT", sheet, "TOPLEFT", 20, -y)
		row.icon = row:CreateTexture(nil, "ARTWORK")
		row.icon:SetWidth(20)
		row.icon:SetHeight(20)
		row.icon:SetPoint("LEFT", row, "LEFT", 0, 0)
		row.name = row:CreateFontString(nil, "OVERLAY")
		row.name:SetFontObject(fontInk)
		row.name:SetPoint("LEFT", row, "LEFT", 26, 0)
		row.price = sheet:CreateFontString(nil, "OVERLAY")
		row.price:SetFontObject(fontInk)
		row.price:SetPoint("RIGHT", sheet, "TOPRIGHT", -82, -y)
		row.buy = BBX.Button(sheet, 56, 18, "Buy")
		row.buy:SetPoint("RIGHT", sheet, "TOPRIGHT", -20, -y)
		row.buy:SetScript("OnClick", function(self)
			if self.itemId and not BBX.shopPending then
				BBX.shopPending = true
				PlaySound("igQuestListComplete")
				Request("BUY:" .. self.itemId)
				BBX.DrawShop()
			end
		end)
		row:SetScript("OnEnter", function(self)
			if self.itemId then
				GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
				GameTooltip:SetHyperlink("item:" .. self.itemId)
				GameTooltip:Show()
			end
		end)
		row:SetScript("OnLeave", function() GameTooltip:Hide() end)
		rows[i] = row
	end

	local pageNote = T(fontInkSmall, 372)
	local prev = BBX.Button(sheet, 24, 20, "<")
	prev:SetPoint("BOTTOMLEFT", sheet, "BOTTOMLEFT", 18, 10)
	local nextPageButton = BBX.Button(sheet, 24, 20, ">")
	nextPageButton:SetPoint("BOTTOMRIGHT", sheet, "BOTTOMRIGHT", -18, 10)
	local footer = T(fontInkSmall, 394)
	local page = 1
	prev:SetScript("OnClick", function()
		page = page - 1
		BBX.DrawShop()
	end)
	nextPageButton:SetScript("OnClick", function()
		page = page + 1
		BBX.DrawShop()
	end)

	-- 3.3.5 says nothing when an item's name lands in the cache, so the page
	-- looks again a few times while any are still missing.
	local retries, since = 0, 0
	sheet:SetScript("OnUpdate", function(self, elapsed)
		if retries <= 0 then
			return
		end
		since = since + elapsed
		if since < 0.5 then
			return
		end
		since = 0
		retries = retries - 1
		BBX.DrawShop(true)
	end)

	BBX.DrawShop = function(again)
		local items = BBX.shop
		if not BBX.shopLoaded then
			balance:SetText("Reading the Quartermaster's list...")
		elseif #items == 0 then
			balance:SetText("The Quartermaster has nothing for sale just now.")
		else
			balance:SetText(string.format("You have %d seal%s.", BBX.seals, BBX.seals == 1 and "" or "s"))
		end

		local pages = math.max(1, math.ceil(#items / ROWS))
		page = math.max(1, math.min(page, pages))
		local missing = false
		for i = 1, ROWS do
			local row, it = rows[i], BBX.shopLoaded and items[(page - 1) * ROWS + i]
			if it then
				local name, _, _, _, _, _, _, _, _, texture = GetItemInfo(it.id)
				if not name then
					missing = true
					Warm("item:" .. it.id)
				end
				row.itemId = it.id
				row.icon:SetTexture(texture or "Interface\\Icons\\INV_Misc_QuestionMark")
				FitText(row.name, (it.count > 1 and (it.count .. " x ") or "") .. (name or ("item " .. it.id)), 210,
					fontInk, fontInkSmall)
				SetInk(row.name, INK)
				row.price:SetText(string.format("%d seal%s", it.price, it.price == 1 and "" or "s"))
				if BBX.seals >= it.price then SetInk(row.price, INK) else SetInk(row.price, BLOOD) end
				row.buy.itemId = it.id
				if BBX.seals >= it.price and not BBX.shopPending then row.buy:Enable() else row.buy:Disable() end
				row:Show()
				row.price:Show()
				row.buy:Show()
			else
				row.itemId = nil
				row.buy.itemId = nil
				row:Hide()
				row.price:Hide()
				row.buy:Hide()
			end
		end

		pageNote:SetText(pages > 1 and string.format("Page %d of %d", page, pages) or "")
		if pages > 1 then
			prev:Show()
			nextPageButton:Show()
		else
			prev:Hide()
			nextPageButton:Hide()
		end
		if page > 1 then prev:Enable() else prev:Disable() end
		if page < pages then nextPageButton:Enable() else nextPageButton:Disable() end
		footer:SetText("Seals come from notices, posses, the Most Wanted and nemeses.")

		if not again then
			retries = missing and 10 or 0
		elseif not missing then
			retries = 0
		end
	end
end

-- Vengeance writs: a price on a killer's head.
BBX.writsSheet = CreateFrame("Frame", nil, area)
BBX.Paper(BBX.writsSheet)
do
	local sheet = BBX.writsSheet
	local function T(font, y, x)
		return BBX.Text(sheet, font, y, x)
	end

	local title = T(fontWantedXL, 28)
	title:SetText("Writs")
	local intro = T(fontInkSmall, 54)
	BBX.Rule(sheet, 64)

	local killersHead = T(fontHeading, 88, 22)
	killersHead:SetText("Who killed you lately")
	local KROWS = 3
	local krows = {}
	for i = 1, KROWS do
		local y = 88 + i * 24
		local row = { text = T(fontInk, y, 22), buttons = {} }
		for a = 1, 4 do
			local button = BBX.Button(sheet, 44, 18, "")
			button:SetPoint("RIGHT", sheet, "TOPRIGHT", -20 - (4 - a) * 46, -y)
			button:SetScript("OnClick", function(self)
				if self.guid and self.copper and not BBX.writPending then
					BBX.writPending = true
					PlaySound("LOOTWINDOWCOINSOUND")
					Request("WRIT:" .. self.guid .. ":" .. self.copper)
					BBX.DrawWrits()
				end
			end)
			button:SetScript("OnEnter", function(self)
				if not self.copper then
					return
				end
				GameTooltip:SetOwner(self, "ANCHOR_TOP")
				GameTooltip:AddLine(string.format("Put %s on %s's head", MoneyWord(self.copper), self.name or "them"), 1, 0.82, 0)
				GameTooltip:AddLine(string.format("The board holds it. Whoever kills them next collects it at any board. "
					.. "If nobody has within %d hours, it comes back to you by mail, less %d%%. Nobody is told it was you.",
					BBX.hours, BBX.feePct), 1, 1, 1, true)
				GameTooltip:Show()
			end)
			button:SetScript("OnLeave", function() GameTooltip:Hide() end)
			button:Hide()
			row.buttons[a] = button
		end
		krows[i] = row
	end

	local openHead = T(fontHeading, 198, 22)
	openHead:SetText("Prices on heads")
	local OROWS = 7
	local orows = {}
	for i = 1, OROWS do
		orows[i] = T(fontInk, 198 + i * 18, 22)
	end
	local earnedLine = T(fontInkMed, 352)
	local footer = T(fontInkSmall, 390)

	BBX.DrawWrits = function()
		FitText(intro, "Put gold on the head of whoever killed you. Whoever kills them next collects it.", 350, fontInkSmall)
		if not BBX.writsLoaded then
			krows[1].text:SetText("Reading the writs...")
			for i = 1, KROWS do
				if i > 1 then krows[i].text:SetText("") end
				for _, button in ipairs(krows[i].buttons) do button:Hide() end
			end
			for i = 1, OROWS do orows[i]:SetText("") end
			earnedLine:SetText("")
			footer:SetText("")
			return
		end

		local money = GetMoney and GetMoney() or 0
		for i, row in ipairs(krows) do
			local k = BBX.killers[i]
			if k then
				FitText(row.text, string.format("%s%s, %s", k.name, k.bot and " (bot)" or "", NEM.AgoWord(k.ago)), 160,
					fontInk, fontInkSmall)
				for a, button in ipairs(row.buttons) do
					local copper = BBX.amounts[a]
					if copper then
						button:SetText(BBX.ShortMoney(copper))
						button.guid = k.guid
						button.copper = copper
						button.name = k.name
						if BBX.writPending or money < copper then button:Disable() else button:Enable() end
						button:Show()
					else
						button.copper = nil
						button:Hide()
					end
				end
			else
				row.text:SetText(i == 1 and "Nobody has killed you out in the world in the last hour." or "")
				for _, button in ipairs(row.buttons) do button:Hide() end
			end
		end

		for i, fs in ipairs(orows) do
			local w = BBX.writs[i]
			if w then
				FitText(fs, string.format("%s%s: %s%s  -  %s left", w.name, w.bot and " (bot)" or "", BBX.ShortMoney(w.copper),
					w.count > 1 and string.format(" (%d writs)", w.count) or "", DurationWord(w.left)), 345, fontInk, fontInkSmall)
			else
				fs:SetText(i == 1 and "Nobody has a price on their head just now." or "")
			end
		end

		earnedLine:SetText(BBX.earned > 0 and string.format("You have earned %s in writs - touch any board to collect it.",
			BBX.ShortMoney(BBX.earned)) or "")
		SetInk(earnedLine, BLOOD)
		FitText(footer, string.format("Unearned writs go back after %dh, less %d%%. Posters are never named.",
			BBX.hours, BBX.feePct), 350, fontInkSmall)
	end
end

local ledgerButton = CreateFrame("Button", nil, board, "UIPanelButtonTemplate")
ledgerButton:SetWidth(96)
ledgerButton:SetHeight(20)
ledgerButton:SetPoint("BOTTOMRIGHT", board, "TOPRIGHT", -40, -16)
ledgerButton:SetText("Ledger")
ledgerButton:SetFrameLevel(board:GetFrameLevel() + 5)
-- Hidden until the server sends a Ledger (BBLG on opening a board). A realm
-- without notices, or with them switched off, never does, and the board looks
-- exactly as it did before them.
ledgerButton:Hide()
ledgerButton:SetScript("OnClick", function()
	PlaySound("igQuestLogOpen")
	shownLedger = not shownLedger
	shownPoster = nil
	shownNemeses = false
	BBX.view.shop = false
	BBX.view.writs = false
	if shownLedger then
		Request("LEDGER:0")
	end
	DrawBoard()
end)

-- Writs, beside the others once the realm says it has them (BBWO).
BBX.writsButton = BBX.Button(board, 96, 20, "Writs")
BBX.writsButton:SetFrameLevel(board:GetFrameLevel() + 5)
BBX.writsButton:Hide()
BBX.writsButton:SetScript("OnClick", function()
	PlaySound("igQuestLogOpen")
	BBX.view.writs = not BBX.view.writs
	BBX.view.shop = false
	shownLedger = false
	shownNemeses = false
	shownPoster = nil
	if BBX.view.writs then
		BBX.writsLoaded = false
		Request("WRITS:0")
	end
	DrawBoard()
end)

------------------------------------------------------------------
-- the nemeses
------------------------------------------------------------------
-- The hierarchy: every nemesis on record in the zone being read (or every
-- zone), Warchiefs first, what the reader has learned of each, and the
-- rumours - who rose, who fell, who is about to fight whom.
local nemSheet = CreateFrame("Frame", nil, area)
nemSheet:SetWidth(390)
nemSheet:SetHeight(411)
nemSheet:SetPoint("TOPLEFT", area, "TOPLEFT", 70, -10)
nemSheet:Hide()

local DrawNemeses
do
	local nemShadow = nemSheet:CreateTexture(nil, "BACKGROUND")
	nemShadow:SetTexture("Interface\\Buttons\\WHITE8X8")
	nemShadow:SetVertexColor(0, 0, 0, 0.47)
	nemShadow:SetPoint("TOPLEFT", nemSheet, "TOPLEFT", 6, -7)
	nemShadow:SetPoint("BOTTOMRIGHT", nemSheet, "BOTTOMRIGHT", 6, -7)

	local nemPaper = nemSheet:CreateTexture(nil, "BORDER")
	nemPaper:SetTexture("Interface\\AchievementFrame\\UI-Achievement-Parchment")
	nemPaper:SetAllPoints(nemSheet)
	nemPaper:SetTexCoord(0.03, 0.97, 0.02, 0.98)

	local function NemText(font, y, x)
		local fs = nemSheet:CreateFontString(nil, "OVERLAY")
		fs:SetFontObject(font)
		if x then
			fs:SetPoint("LEFT", nemSheet, "TOPLEFT", x, -y)
		else
			fs:SetPoint("CENTER", nemSheet, "TOP", 0, -y)
		end
		return fs
	end

	local nTitle = NemText(fontWantedXL, 28)
	nTitle:SetText("Nemeses")
	local nWhere = NemText(fontInkMed, 54)

	local NEM_ROWS = 7
	local nRows = {}
	for i = 1, NEM_ROWS do
		local y = 72 + (i - 1) * 33
		nRows[i] = { head = NemText(fontInkLarge, y, 20), traits = NemText(fontInkSmall, y + 14, 30) }
	end
	local nMore = NemText(fontInkSmall, 72 + NEM_ROWS * 33)

	local nRumourHead = NemText(fontHeading, 318, 22)
	nRumourHead:SetText("Rumours")
	local NEM_RUMOURS = 5
	local nRumours = {}
	for i = 1, NEM_RUMOURS do
		nRumours[i] = NemText(fontInkSmall, 322 + i * 15, 22)
	end

	-- A rumour cut short to fit its line carries the whole of it on a tooltip.
	local nRumourHits = {}
	for i = 1, NEM_RUMOURS do
		local hit = CreateFrame("Frame", nil, nemSheet)
		hit:SetPoint("TOPLEFT", nRumours[i], "TOPLEFT")
		hit:SetPoint("BOTTOMRIGHT", nRumours[i], "BOTTOMRIGHT")
		hit:EnableMouse(true)
		hit:SetScript("OnEnter", function(self)
			if self.full then
				GameTooltip:SetOwner(self, "ANCHOR_TOPLEFT")
				GameTooltip:SetText(self.full, 1, 1, 1, 1, true)
				GameTooltip:Show()
			end
		end)
		hit:SetScript("OnLeave", function()
			GameTooltip:Hide()
		end)
		nRumourHits[i] = hit
	end

	-- FitText, and when even the smallest font is too wide, whole words off
	-- the end until it fits, with "..." to say so. True when it cut.
	local function FitOrCut(fs, text, width, ...)
		if FitText(fs, text, width, ...) then
			return false
		end
		local words = {}
		for word in string.gmatch(text, "%S+") do
			table.insert(words, word)
		end
		while #words > 1 do
			table.remove(words)
			fs:SetText(table.concat(words, " ") .. "...")
			if fs:GetStringWidth() <= width then
				break
			end
		end
		return true
	end

	DrawNemeses = function()
		local zoneName = (shownZone == ALL_ZONES or not shownZone) and "Every contested zone"
			or (zones[shownZone] and zones[shownZone].name or GetRealZoneText())
		nWhere:SetText(zoneName)

		for i = 1, NEM_ROWS do
			local row, h = nRows[i], hierarchy[i]
			if h then
				local tag = h.fallen and "Slain" or (h.warchief and "Warchief" or ("Rank " .. (NEM.ROMAN[h.rank] or h.rank)))
				local spaced = h.epithet:sub(1, 4) == "the " or h.epithet:sub(1, 3) == "of "
				FitOrCut(row.head, string.format("%s: %s%s%s  (%d %s, %d kill%s%s)", tag, h.name, spaced and " " or ", ",
					h.epithet, h.level, ClassName(h.class), h.kills, h.kills == 1 and "" or "s",
					h.scars > 0 and (", " .. h.scars .. " scar" .. (h.scars == 1 and "" or "s")) or ""),
					350, fontInkLarge, fontInkMed, fontInk, fontInkSmall)
				SetInk(row.head, h.fallen and INK or BLOOD)
				if h.fallen then
					row.traits:SetText("")
				else
					FitOrCut(row.traits, string.format("Strong: %s   -   Weak: %s%s",
						NEM.TraitList(NEM.STRENGTHS, h.knownS, h.countS), NEM.TraitList(NEM.WEAKNESSES, h.knownW, h.countW),
						(shownZone == ALL_ZONES and zones[h.zone]) and ("   -   " .. zones[h.zone].name) or ""),
						340, fontInkSmall)
				end
			else
				row.head:SetText(i == 1 and (hierarchy.loaded and "No nemesis walks here. Yet." or "Reading the hierarchy...") or "")
				row.traits:SetText("")
			end
		end
		nMore:SetText(#hierarchy > NEM_ROWS and ("and " .. (#hierarchy - NEM_ROWS) .. " more") or "")

		for i = 1, NEM_RUMOURS do
			local r = rumours[i]
			if r then
				local full = NEM.AgoWord(r.ago) .. ": " .. r.text
				nRumourHits[i].full = FitOrCut(nRumours[i], full, 346, fontInkSmall) and full or nil
			else
				nRumours[i]:SetText(i == 1 and "Nothing worth repeating." or "")
				nRumourHits[i].full = nil
			end
		end
	end
end

local nemesisButton = CreateFrame("Button", nil, board, "UIPanelButtonTemplate")
nemesisButton:SetWidth(96)
nemesisButton:SetHeight(20)
nemesisButton:SetPoint("RIGHT", ledgerButton, "LEFT", -6, 0)
nemesisButton:SetText("Nemeses")
nemesisButton:SetFrameLevel(board:GetFrameLevel() + 5)
-- Like the Ledger button: only once the realm says it has nemeses (BBNO).
nemesisButton:Hide()

local function AskHierarchy()
	Request("NEMESES:" .. ((shownZone == ALL_ZONES or not shownZone) and 0 or shownZone))
end

nemesisButton:SetScript("OnClick", function()
	PlaySound("igQuestLogOpen")
	shownNemeses = not shownNemeses
	shownLedger = false
	shownPoster = nil
	BBX.view.shop = false
	BBX.view.writs = false
	if shownNemeses then
		AskHierarchy()
	end
	DrawBoard()
end)

local function FindNotice(guid)
	for _, list in pairs(notices) do
		for i = 1, #list do
			if list[i].guid == guid then
				return list[i]
			end
		end
	end
end

DrawPoster = function()
	local guid = shownPoster
	local n = guid and FindNotice(guid)
	local p = guid and posters[guid]
	if not n or not p then
		return
	end

	local tc = CLASS_ICON_TCOORDS and CLASS_ICON_TCOORDS[CLASS_TOKEN[n.class] or ""]
	if tc then
		pPortrait:SetTexCoord(tc[1], tc[2], tc[3], tc[4])
	end
	-- A nemesis's poster names it by its epithet and says what the reader has
	-- learned of it, in place of the item hint along the foot.
	local nem = p.nemesis
	if nem then
		FitText(pName, n.first .. ((nem.epithet:sub(1, 4) == "the " or nem.epithet:sub(1, 3) == "of ") and " " or ", ")
			.. nem.epithet, 350, fontNameXL, fontName, fontNameSmall)
		pWanted:SetText(nem.warchief and "Warchief" or "Nemesis")
		pHint:SetText(string.format("Strong: %s   -   Weak: %s", NEM.TraitList(NEM.STRENGTHS, nem.knownS, nem.countS),
			NEM.TraitList(NEM.WEAKNESSES, nem.knownW, nem.countW)))
	else
		FitText(pName, n.name, 350, fontNameXL, fontName, fontNameSmall)
		pWanted:SetText("Wanted")
		pHint:SetText("Hover for the item, shift-click to link, ctrl-click to try on.")
	end
	if p.mostWanted then
		pWanted:SetText("Most Wanted")
	end

	-- Where, how ready and how rich: as much as the reader's Ledger rank lets
	-- the server say.
	local x = extras[n.guid]
	local zoneName = zones[n.zone] and zones[n.zone].name or GetRealZoneText()
	local where = (x and x.area ~= "") and (x.area .. ", " .. zoneName) or zoneName
	FitText(pDesc, string.format("Level %d %s %s, sighted %s %s", n.level, RACE_NAME[n.race] or "",
		ClassName(n.class), (x and x.area ~= "") and "near" or "in", where), 350, fontInkMed, fontInk, fontInkSmall)

	local killLine = "Player kills: " .. n.kills
	local temper = TemperWord(x and x.temper)
	local coin = MoneyWord(x and x.coin)
	if temper then killLine = killLine .. "  -  " .. temper end
	if coin then killLine = killLine .. "  -  carries " .. coin end
	if nem then
		killLine = string.format("Rank %s nemesis%s  -  %s", NEM.ROMAN[nem.rank] or nem.rank,
			nem.scars > 0 and string.format(", %d scar%s", nem.scars, nem.scars == 1 and "" or "s") or "", killLine)
		if nem.victims ~= "" then
			killLine = killLine .. "  -  killed " .. nem.victims:gsub("/", ", ")
		end
	end
	if p.writ then
		killLine = string.format("A writ of %s on its head  -  %s", BBX.ShortMoney(p.writ.copper), killLine)
	end
	if p.mostWanted then
		killLine = (p.mostWanted.by ~= "" and ("Most Wanted - collected today by " .. p.mostWanted.by)
			or string.format("Most Wanted - the board pays %gx today", p.mostWanted.mult)) .. "  -  " .. killLine
	end
	FitText(pKills, killLine, 350, fontInkMed, fontInk, fontInkSmall)
	SetInk(pKills, n.kills > 0 and BLOOD or INK)
	if n.kills > 0 then
		pSkullLeft:Show()
		pSkullRight:Show()
	else
		pSkullLeft:Hide()
		pSkullRight:Hide()
	end

	local ready = p.state == "ok"
	for _, region in ipairs(posterBody) do
		if ready then region:Show() else region:Hide() end
	end

	for i = 1, 3 do
		local t = pTrees[i]
		local tree = TREES[n.class] and TREES[n.class][i]
		if ready and tree then
			t.icon:SetTexture("Interface\\Icons\\" .. tree[2])
			t.icon:SetDesaturated((p.points[i] or 0) == 0)
			t.name:SetText(tree[1])
			t.points:SetText((p.points[i] or 0) .. " points")
			local main = i == TreeOf(p.points)
			SetInk(t.name, main and { 0, 0, 0 } or INK)
			t.icon:Show()
			t.name:Show()
			t.points:Show()
		else
			t.icon:Hide()
			t.name:Hide()
			t.points:Hide()
		end
	end

	-- Worn and carried, each in the order the server ranked them: best first.
	-- A piece taken off somebody's body carries their name (BBPO), matched by
	-- slot and item - each owner row is used once.
	local body, packs = {}, {}
	local owners = {}
	for i = 1, #(p.owners or {}) do owners[i] = p.owners[i] end
	if ready then
		for i = 1, #p.items do
			local it = p.items[i]
			it.owner = nil
			for k = 1, #owners do
				local o = owners[k]
				if o and o.slot == it.slot and o.id == it.id then
					it.owner = o.name
					owners[k] = false
					break
				end
			end
			if it.slot >= 0 then
				table.insert(body, it)
			else
				table.insert(packs, it)
			end
		end
	end

	for k = 1, #pBody do
		local it = body[k]
		if it then ShowItem(pBody[k], it.id, it.quality, it.link, it.owner) else pBody[k]:Hide() end
	end

	-- Two rows for the packs: nineteen and a count when they would overflow it.
	local packSlots = (#packs > #pPacks) and (#pPacks - 1) or #pPacks
	for k = 1, #pPacks do
		local it = (k <= packSlots) and packs[k]
		if it then ShowItem(pPacks[k], it.id, it.quality, it.link, it.owner) else pPacks[k]:Hide() end
	end
	pPacksMore:SetText((#packs > packSlots) and ("+" .. (#packs - packSlots)) or "")

	if ready and #body == 0 then pBodyNone:Show() else pBodyNone:Hide() end
	if ready and #packs == 0 then pPacksNone:Show() else pPacksNone:Hide() end

	if p.state == "loading" then
		pStatus:SetText("Reading the notice...")
		pStatus:Show()
	elseif p.state == "gone" then
		pStatus:SetText("This notice has been torn down. Whoever it named is dead, or has moved on.")
		pStatus:Show()
	else
		pStatus:Hide()
	end

	DrawTakeButtons(p)
end

------------------------------------------------------------------
-- drawing the board
------------------------------------------------------------------
DrawZones = function()
	if #zoneOrder > ZONE_ROWS then
		zonesUp:Show()
		zonesDown:Show()
		if zoneScroll > 0 then zonesUp:Enable() else zonesUp:Disable() end
		if zoneScroll < #zoneOrder - ZONE_ROWS then zonesDown:Enable() else zonesDown:Disable() end
		zonesBar:SetMinMaxValues(0, #zoneOrder - ZONE_ROWS)
		zonesBar:SetValue(zoneScroll)
		zonesBar:Show()
		zonesTrackTop:Show()
		zonesTrackBottom:Show()
	else
		zonesUp:Hide()
		zonesDown:Hide()
		zonesBar:Hide()
		zonesTrackTop:Hide()
		zonesTrackBottom:Hide()
	end

	for i = 1, ZONE_ROWS do
		local b = zoneButtons[i]
		local zoneId = zoneOrder[i + zoneScroll]
		local z = zoneId and (zoneId == ALL_ZONES and allZones or zones[zoneId])
		if z then
			b.zoneId = zoneId
			-- The count first: the name gets what it leaves of the row (158
			-- wide, 14 in from each end, 6 between), so "167" never runs into it.
			b.count:SetText(z.count)
			FitText(b.label, z.name, 124 - b.count:GetStringWidth(), GameFontNormal, GameFontNormalSmall, BBX.fontZoneTiny)
			if zoneId == shownZone then
				b.sel:Show()
				b.label:SetTextColor(1, 1, 1)
			else
				b.sel:Hide()
				b.label:SetTextColor(1, 0.82, 0)
			end
			b:Show()
		else
			b.zoneId = nil
			b:Hide()
		end
	end
end

DrawBoard = function()
	DrawZones()
	if shownZone == ALL_ZONES then
		plateZone:SetText("Every contested zone")
	else
		plateZone:SetText(shownZone and zones[shownZone] and zones[shownZone].name or GetRealZoneText())
	end

	-- The header's buttons, each only once the realm has said it has that:
	-- Ledger then Nemeses, right to left from the close button, and Writs on
	-- its own at the left. All three in one row ran into the zone plate.
	ledgerButton:SetText(shownLedger and "The board" or "Ledger")
	nemesisButton:SetText(shownNemeses and "The board" or "Nemeses")
	BBX.writsButton:SetText(BBX.view.writs and "The board" or "Writs")
	local anchor
	for _, entry in ipairs({ { ledgerButton, ledger ~= nil }, { nemesisButton, nemesisOn } }) do
		local button = entry[1]
		button:ClearAllPoints()
		if entry[2] then
			if anchor then
				button:SetPoint("RIGHT", anchor, "LEFT", -6, 0)
			else
				button:SetPoint("BOTTOMRIGHT", board, "TOPRIGHT", -40, -16)
			end
			button:Show()
			anchor = button
		else
			button:Hide()
		end
	end
	BBX.writsButton:ClearAllPoints()
	BBX.writsButton:SetPoint("BOTTOMLEFT", board, "TOPLEFT", 40, -16)
	if BBX.writsOn then
		BBX.writsButton:Show()
	else
		BBX.writsButton:Hide()
	end

	local view = BBX.view
	if shownPoster or shownLedger or shownNemeses or view.shop or view.writs then
		for i = 1, #cards do cards[i]:Hide() end
		emptyText:Hide()
		pageText:Hide()
		prevPage:Hide()
		nextPage:Hide()
		for _, r in ipairs({ filterLabel, classDrop, levelLabel, levelMin, levelTo, levelMax }) do r:Hide() end
		backButton:Show()
		poster:Hide()
		ledgerSheet:Hide()
		nemSheet:Hide()
		BBX.shopSheet:Hide()
		BBX.writsSheet:Hide()
		for _, b in ipairs(takeButtons) do b:Hide() end
		if view.shop then
			BBX.shopSheet:Show()
			BBX.DrawShop()
		elseif view.writs then
			BBX.writsSheet:Show()
			BBX.DrawWrits()
		elseif shownNemeses then
			nemSheet:Show()
			DrawNemeses()
		elseif shownLedger then
			ledgerSheet:Show()
			DrawLedger()
		else
			poster:Show()
			DrawPoster()
		end
		return
	end

	poster:Hide()
	ledgerSheet:Hide()
	nemSheet:Hide()
	BBX.shopSheet:Hide()
	BBX.writsSheet:Hide()
	for _, b in ipairs(takeButtons) do b:Hide() end
	backButton:Hide()
	for _, r in ipairs({ filterLabel, classDrop, levelLabel, levelMin, levelTo, levelMax }) do r:Show() end

	-- What is on the board: one zone's notices, or every zone's merged, and
	-- then whatever the filter lets through.
	local source, waiting
	if shownZone == ALL_ZONES then
		source = {}
		for _, zoneId in ipairs(zoneOrder) do
			if zoneId ~= ALL_ZONES then
				if notices[zoneId] then
					for _, n in ipairs(notices[zoneId]) do table.insert(source, n) end
				else
					waiting = true
				end
			end
		end
		table.sort(source, function(a, b)
			if a.level ~= b.level then return a.level > b.level end
			return a.guid < b.guid
		end)
		if waiting and #source == 0 then source = nil end
	else
		source = shownZone and notices[shownZone]
	end

	local list
	if source then
		list = {}
		for _, n in ipairs(source) do
			if Matches(n) then table.insert(list, n) end
		end
	end
	local pages = list and math.max(1, math.ceil(#list / NOTICES_PER_PAGE)) or 1
	page = math.max(1, math.min(page, pages))

	for i = 1, NOTICES_PER_PAGE do
		local n = list and list[(page - 1) * NOTICES_PER_PAGE + i]
		if n then
			FillCard(cards[i], n)
		else
			cards[i].guid = nil
			cards[i]:Hide()
		end
	end

	if not list then
		emptyText:SetText("Reading the board...")
		emptyText:Show()
	elseif #list == 0 then
		local name = (shownZone == ALL_ZONES) and "any contested zone"
			or (zones[shownZone] and zones[shownZone].name or GetRealZoneText())
		if #source > 0 and IsFiltering() then
			emptyText:SetText("No notice in " .. name .. " matches your filter.")
		elseif waiting then
			emptyText:SetText("Reading the board...")
		else
			emptyText:SetText("No notices are posted for " .. name .. ".")
		end
		emptyText:Show()
	else
		emptyText:Hide()
	end

	if waiting and list and #list > 0 then
		pageText:SetText("Reading...")
	else
		pageText:SetText(pages > 1 and string.format("Page %d of %d", page, pages) or "")
	end
	pageText:Show()
	prevPage:Show()
	nextPage:Show()
	if page > 1 then prevPage:Enable() else prevPage:Disable() end
	if page < pages then nextPage:Enable() else nextPage:Disable() end
end

ShowZone = function(zoneId)
	shownZone = zoneId
	shownPoster = nil
	shownLedger = false
	page = 1
	BBX.view.shop = false
	BBX.view.writs = false
	if shownNemeses then
		hierarchy = {}
		rumours = {}
		AskHierarchy()
	end
	if zoneId == ALL_ZONES then
		-- Every zone, asked for one at a time a few a second: the server answers
		-- a reader at a board only so fast. A zone read in the last minute is
		-- current enough to reuse.
		fetchQueue = {}
		for _, z in ipairs(zoneOrder) do
			if z ~= ALL_ZONES and not (notices[z] and fetchedAt[z] and GetTime() - fetchedAt[z] < 60) then
				notices[z] = nil
				table.insert(fetchQueue, z)
			end
		end
	else
		fetchQueue = {}
		-- Asked for every time it is chosen: the fleet moves, and a board is only
		-- worth reading if it is current.
		Request("ZONE:" .. zoneId)
	end
	DrawBoard()
end

local fetchTimer = 0
local fetcher = CreateFrame("Frame")
fetcher:SetScript("OnUpdate", function(self, elapsed)
	if #fetchQueue == 0 or not board:IsShown() then
		return
	end
	fetchTimer = fetchTimer + elapsed
	if fetchTimer < 0.35 then
		return
	end
	fetchTimer = 0
	Request("ZONE:" .. table.remove(fetchQueue, 1))
end)

ShowPoster = function(guid)
	shownPoster = guid
	shownLedger = false
	shownNemeses = false
	BBX.view.shop = false
	BBX.view.writs = false
	takePending = false
	posters[guid] = { state = "loading", items = {}, points = { 0, 0, 0 }, owners = {}, can = nil }
	PlaySound("igQuestLogOpen")
	Request("BOT:" .. guid)
	DrawBoard()
end

------------------------------------------------------------------
-- open, close, walk away
------------------------------------------------------------------
local openX, openY

-- Where the player stands on their own zone's map. The map is pointed at the
-- current zone only when the board opens - doing it every half second would
-- fight anybody browsing the world map - so a reading taken while the map
-- shows somewhere else comes back 0,0 and is ignored.
local function MapPosition(pointMap)
	if WorldMapFrame and WorldMapFrame:IsShown() then
		return nil
	end
	if pointMap then
		SetMapToCurrentZone()
	end
	local x, y = GetPlayerMapPosition("player")
	if not x or (x == 0 and y == 0) then
		return nil
	end
	return x, y
end

local function OpenBoard(zoneId)
	boardZone = zoneId
	shownZone = zoneId
	shownPoster = nil
	shownLedger = false
	shownNemeses = false
	nemesisOn = false
	hierarchy = {}
	rumours = {}
	BBX.view.shop = false
	BBX.view.writs = false
	BBX.writsOn = false
	BBX.shopLoaded = false
	BBX.writsLoaded = false
	takePending = false
	ledger = nil
	page = 1
	zoneScroll = 0
	notices[zoneId] = nil

	-- The board's own zone is listed even before the zone list lands, and even
	-- if it has nobody in it to post.
	zones[zoneId] = zones[zoneId] or { name = GetRealZoneText(), count = 0 }

	fetchQueue = {}
	ShowFilter()
	openX, openY = MapPosition(true)
	if not board:IsShown() then
		PlaySound("igCharacterInfoOpen")
	end
	board:Show()
	Request("OPEN:" .. zoneId)
	DrawBoard()
end

board:SetScript("OnHide", function()
	PlaySound("igCharacterInfoClose")
	shownPoster = nil
	shownLedger = false
	shownNemeses = false
	BBX.view.shop = false
	BBX.view.writs = false
end)

-- A board stays where it was nailed up: walk away from it and it closes, the
-- way a vendor's window does. The server refuses anything asked from afar
-- anyway (BBCL); this just does not wait to be told.
local walkTimer = 0
board:SetScript("OnUpdate", function(self, elapsed)
	walkTimer = walkTimer + elapsed
	if walkTimer < 0.5 then
		return
	end
	walkTimer = 0
	if not openX then
		openX, openY = MapPosition(true)
		return
	end
	local x, y = MapPosition()
	if x and (math.abs(x - openX) > 0.006 or math.abs(y - openY) > 0.006) then
		board:Hide()
	end
end)

------------------------------------------------------------------
-- the wire
------------------------------------------------------------------
local function ParseNotice(zoneId, row)
	local guid, level, race, class, t1, t2, t3, kills, spoils, items, name = string.match(row,
		"^(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),([%d:/]*),(.+)$")
	if not guid then
		return nil
	end

	local n = {
		guid = tonumber(guid), zone = zoneId, level = tonumber(level), race = tonumber(race),
		class = tonumber(class), points = { tonumber(t1), tonumber(t2), tonumber(t3) },
		kills = tonumber(kills) or 0, spoils = tonumber(spoils) or 0, items = {}, name = name,
		first = string.match(name, "^(%S+)") or name,
	}
	for id, quality in string.gmatch(items, "(%d+):(%d+)") do
		table.insert(n.items, { id = tonumber(id), quality = tonumber(quality) })
		Warm("item:" .. id)
	end
	return n
end

local function ParseSpoil(row)
	local slot, id, quality, ilvl, ench, g1, g2, g3, prop, seed = string.match(row,
		"^(%-?%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%-?%d+),(%d+)$")
	if not slot then
		return nil
	end
	-- item:id:enchant:gem1:gem2:gem3:gem4:suffix:uniqueId:linkLevel - the piece
	-- itself, suffix and enchant included, which is what the cache hands over.
	local link = string.format("item:%s:%s:%s:%s:%s:0:%s:%s:0", id, ench, g1, g2, g3, prop, seed)
	Warm(link)
	return { slot = tonumber(slot), id = tonumber(id), quality = tonumber(quality), ilvl = tonumber(ilvl), link = link }
end

local function CommitZones()
	zones = incomingZones
	incomingZones = {}
	if boardZone and not zones[boardZone] then
		zones[boardZone] = { name = GetRealZoneText(), count = 0 }
	end

	zoneOrder = {}
	for zoneId in pairs(zones) do
		if zoneId ~= boardZone then
			table.insert(zoneOrder, zoneId)
		end
	end
	table.sort(zoneOrder, function(a, b) return zones[a].name < zones[b].name end)
	if boardZone then
		table.insert(zoneOrder, 1, boardZone)
	end
	table.insert(zoneOrder, 1, ALL_ZONES)

	allZones.count = 0
	for zoneId, z in pairs(zones) do
		allZones.count = allZones.count + (z.count or 0)
	end
end

local handlers = {}

handlers.BBOP = function(payload)
	local zoneId = tonumber(payload)
	if zoneId then
		expectGossipUntil = GetTime() + 2
		OpenBoard(zoneId)
	end
end

handlers.BBZL = function(payload)
	for row in string.gmatch(payload, "([^;]+)") do
		local zoneId, count, name = string.match(row, "^(%d+),(%d+),(.+)$")
		if zoneId then
			incomingZones[tonumber(zoneId)] = { name = name, count = tonumber(count) }
		end
	end
end

handlers.BBZE = function()
	CommitZones()
	if board:IsShown() then DrawZones() end
end

handlers.BBRS = function(payload)
	local zoneId, rows = string.match(payload, "^(%d+)|(.*)$")
	zoneId = tonumber(zoneId)
	if not zoneId then
		return
	end
	incomingNotices[zoneId] = incomingNotices[zoneId] or {}
	for row in string.gmatch(rows, "([^;]+)") do
		local n = ParseNotice(zoneId, row)
		if n then
			table.insert(incomingNotices[zoneId], n)
		end
	end
end

handlers.BBRE = function(payload)
	local zoneId = tonumber(string.match(payload, "^(%d+)|"))
	if not zoneId then
		return
	end
	notices[zoneId] = incomingNotices[zoneId] or {}
	incomingNotices[zoneId] = nil
	fetchedAt[zoneId] = GetTime()

	-- The reader's extras for this zone are replaced wholesale, so a stamp the
	-- server no longer sends (a notice handed in) does not linger.
	for guid, x in pairs(extras) do
		if x.zone == zoneId then
			extras[guid] = nil
		end
	end
	for guid, x in pairs(incomingExtras[zoneId] or {}) do
		extras[guid] = x
	end
	incomingExtras[zoneId] = nil
	-- Which of them are nemeses, replaced the same way.
	for guid, nem in pairs(nemesisOf) do
		if nem.zone == zoneId then
			nemesisOf[guid] = nil
		end
	end
	for guid, nem in pairs(pending.nemesis[zoneId] or {}) do
		nemesisOf[guid] = nem
	end
	pending.nemesis[zoneId] = nil
	-- The zone's Most Wanted (first on its board) and the writs on its bots.
	BBX.mw[zoneId] = pending.mw[zoneId]
	pending.mw[zoneId] = nil
	for guid, z in pairs(BBX.writZone) do
		if z == zoneId then
			BBX.writOn[guid] = nil
			BBX.writZone[guid] = nil
		end
	end
	for guid, copper in pairs(pending.writz[zoneId] or {}) do
		BBX.writOn[guid] = copper
		BBX.writZone[guid] = zoneId
	end
	pending.writz[zoneId] = nil
	if BBX.mw[zoneId] then
		local list = notices[zoneId]
		for i = 2, #list do
			if list[i].guid == BBX.mw[zoneId].guid then
				table.insert(list, 1, table.remove(list, i))
				break
			end
		end
	end
	-- The count beside the zone follows what was actually posted.
	if zones[zoneId] then
		zones[zoneId].count = #notices[zoneId]
	end
	allZones.count = 0
	for _, z in pairs(zones) do allZones.count = allZones.count + (z.count or 0) end
	if board:IsShown() and (zoneId == shownZone or shownZone == ALL_ZONES) and not shownPoster then
		DrawBoard()
	elseif board:IsShown() then
		DrawZones()
	end
end

handlers.BBPI = function(payload)
	local guid, rows = string.match(payload, "^(%d+)|(.*)$")
	local p = guid and posters[tonumber(guid)]
	if not p or p.state ~= "loading" then
		return
	end
	for row in string.gmatch(rows, "([^;]+)") do
		local it = ParseSpoil(row)
		if it then
			table.insert(p.items, it)
		end
	end
end

-- The talent split. Anything after it - a server from before the individual
-- talents came off the poster still sends their spell ids - is ignored.
handlers.BBPT = function(payload)
	local guid, t1, t2, t3 = string.match(payload, "^(%d+)|(%d+),(%d+),(%d+)")
	local p = guid and posters[tonumber(guid)]
	if not p then
		return
	end
	p.points = { tonumber(t1), tonumber(t2), tonumber(t3) }
end

handlers.BBPE = function(payload)
	local guid, ok = string.match(payload, "^(%d+)|(%d)$")
	guid = tonumber(guid)
	local p = guid and posters[guid]
	if not p then
		return
	end
	p.state = (ok == "1") and "ok" or "gone"
	if board:IsShown() and shownPoster == guid then
		DrawPoster()
	end
end

handlers.BBCL = function()
	if board:IsShown() then
		board:Hide()
		if UIErrorsFrame and ERR_USE_TOO_FAR then
			UIErrorsFrame:AddMessage(ERR_USE_TOO_FAR, 1.0, 0.1, 0.1, 1.0)
		end
	end
end

-- What this reader may see of each bot. Sent between a zone's notices and its
-- end marker, so it is in hand when BBRE draws them.
handlers.BBRX = function(payload)
	local zoneId, rows = string.match(payload, "^(%d+)|(.*)$")
	zoneId = tonumber(zoneId)
	if not zoneId then
		return
	end
	incomingExtras[zoneId] = incomingExtras[zoneId] or {}
	for row in string.gmatch(rows, "([^;]+)") do
		local guid, flags, temper, coin, area = string.match(row, "^(%d+),(%d+),(%-?%d+),(%-?%d+),(.*)$")
		if guid then
			incomingExtras[zoneId][tonumber(guid)] = { zone = zoneId, flags = tonumber(flags),
				temper = tonumber(temper), coin = tonumber(coin), area = area or "" }
		end
	end
end

handlers.BBPO = function(payload)
	local guid, rows = string.match(payload, "^(%d+)|(.*)$")
	local p = guid and posters[tonumber(guid)]
	if not p then
		return
	end
	p.owners = p.owners or {}
	for row in string.gmatch(rows, "([^;]+)") do
		local slot, id, name = string.match(row, "^(%-?%d+),(%d+),(.+)$")
		if slot then
			table.insert(p.owners, { slot = tonumber(slot), id = tonumber(id), name = name })
		end
	end
end

handlers.BBPX = function(payload)
	local guid, hunt, mok, rec = string.match(payload, "^(%d+)|(%a+),(%a+),(%a+)$")
	local p = guid and posters[tonumber(guid)]
	if p then
		p.can = { H = hunt, M = mok, R = rec }
	end
end

handlers.BBLG = function(payload)
	local v = {}
	for number in string.gmatch(payload, "(%d+)") do
		table.insert(v, tonumber(number))
	end
	if #v < 14 then
		return
	end
	ledger = {
		rank = v[1], collected = v[2], next = v[3], seals = v[4], hunts = v[5], mokgora = v[6],
		recovered = v[7], zonesDone = v[8], zonesTotal = v[9], pardonIn = v[10], maxNotices = v[11],
		pardonStacks = v[12], pardonSeals = v[13], notoriety = v[14], features = v[15] or 255,
		posses = v[16] or 0, rankAt = { v[17], v[18], v[19], v[20] },
	}
	if board:IsShown() then
		ledgerButton:Show()
		if shownLedger then
			DrawLedger()
		end
	end
end

handlers.BBNA = function(payload)
	for row in string.gmatch(payload, "([^;]+)") do
		local kind, slot, guid, level, class, zone, complete, expiresIn, name = string.match(row,
			"^(%a),(%d+),(%d+),(%d+),(%d+),(%d+),(%d),(%d+),(.+)$")
		if kind then
			table.insert(incomingMine, {
				kind = kind, slot = tonumber(slot), guid = tonumber(guid), level = tonumber(level),
				class = tonumber(class), zone = tonumber(zone), complete = complete == "1",
				expiresIn = tonumber(expiresIn), name = name, first = string.match(name, "^(%S+)") or name,
			})
		end
	end
end

handlers.BBNE = function()
	mine = incomingMine
	incomingMine = {}
	if board:IsShown() and shownLedger then
		DrawLedger()
	end
end

-- What taking (or tearing up, or a pardon) did. The chat frame has the full
-- line from the server; this puts it where the reader is looking, and asks
-- again for whatever it changed.
handlers.BBMS = function(payload)
	local ok, text = string.match(payload, "^(%d)|(.*)$")
	takePending = false
	if text and UIErrorsFrame then
		if ok == "1" then
			UIErrorsFrame:AddMessage(text, 1.0, 0.82, 0.0, 1.0)
		else
			UIErrorsFrame:AddMessage(text, 1.0, 0.1, 0.1, 1.0)
		end
	end
	if not board:IsShown() then
		return
	end
	if ok == "1" then
		if shownPoster then
			posters[shownPoster] = { state = "loading", items = {}, points = { 0, 0, 0 }, owners = {}, can = nil }
			Request("BOT:" .. shownPoster)
		end
		if shownZone and shownZone ~= ALL_ZONES then
			Request("ZONE:" .. shownZone)
		end
	end
	BBX.shopPending = false
	BBX.writPending = false
	if shownPoster then
		DrawPoster()
	elseif shownLedger then
		DrawLedger()
	elseif BBX.view.shop then
		BBX.DrawShop()
	elseif BBX.view.writs then
		BBX.DrawWrits()
	end
end

-- Nemeses (custom_nemesis.cpp). Whether the realm has them at all, sent when
-- a board opens: the Nemeses button stays hidden until it says so.
handlers.BBNO = function(payload)
	nemesisOn = payload == "1"
	if not nemesisOn then
		shownNemeses = false
	end
	if board:IsShown() then
		DrawBoard()
	end
end

-- Which bots on a zone's board are nemeses. Sent between the zone's notices
-- and its end marker, and committed with them at BBRE.
handlers.BBNX = function(payload)
	local zoneId, rows = string.match(payload, "^(%d+)|(.*)$")
	zoneId = tonumber(zoneId)
	if not zoneId then
		return
	end
	pending.nemesis[zoneId] = pending.nemesis[zoneId] or {}
	for row in string.gmatch(rows, "([^;]+)") do
		local guid, rank, warchief, scars, epithet = string.match(row, "^(%d+),(%d+),(%d),(%d+),(.*)$")
		if guid then
			pending.nemesis[zoneId][tonumber(guid)] = { zone = zoneId, rank = tonumber(rank),
				warchief = warchief == "1", scars = tonumber(scars), epithet = epithet or "" }
		end
	end
end

-- One poster's nemesis line - what the reader knows of it - before BBPE.
handlers.BBNP = function(payload)
	local guid, rank, warchief, scars, kills, knownS, knownW, countS, countW, epithet, victims = string.match(payload,
		"^(%d+)|(%d+),(%d),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+)|([^|]*)|(.*)$")
	local p = guid and posters[tonumber(guid)]
	if not p then
		return
	end
	p.nemesis = { rank = tonumber(rank), warchief = warchief == "1", scars = tonumber(scars), kills = tonumber(kills),
		knownS = tonumber(knownS), knownW = tonumber(knownW), countS = tonumber(countS), countW = tonumber(countW),
		epithet = epithet or "", victims = victims or "" }
end

-- The hierarchy, in as many messages as it takes, then its end marker.
handlers.BBHR = function(payload)
	local rows = string.match(payload, "^%d+|(.*)$")
	if not rows then
		return
	end
	for row in string.gmatch(rows, "([^;]+)") do
		local guid, rank, warchief, scars, kills, zone, fallen, knownS, knownW, countS, countW, level, class, online,
			epithet, name = string.match(row,
			"^(%d+),(%d+),(%d),(%d+),(%d+),(%d+),(%d),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d),([^,]*),(.+)$")
		if guid then
			table.insert(pending.hierarchy, { guid = tonumber(guid), rank = tonumber(rank), warchief = warchief == "1",
				scars = tonumber(scars), kills = tonumber(kills), zone = tonumber(zone), fallen = fallen == "1",
				knownS = tonumber(knownS), knownW = tonumber(knownW), countS = tonumber(countS),
				countW = tonumber(countW), level = tonumber(level), class = tonumber(class), online = online == "1",
				epithet = epithet, name = name })
		end
	end
end

handlers.BBHE = function()
	hierarchy = pending.hierarchy
	hierarchy.loaded = true
	pending.hierarchy = {}
	if board:IsShown() and shownNemeses then
		DrawNemeses()
	end
end

-- Rumours, newest first, then their end marker.
handlers.BBRU = function(payload)
	for row in string.gmatch(payload, "([^;]+)") do
		local ago, zone, text = string.match(row, "^(%d+),(%d+),(.+)$")
		if ago then
			table.insert(pending.rumours, { ago = tonumber(ago), zone = tonumber(zone), text = text })
		end
	end
end

handlers.BBRZ = function()
	rumours = pending.rumours
	pending.rumours = {}
	if board:IsShown() and shownNemeses then
		DrawNemeses()
	end
end

-- Today's Most Wanted in a zone, with its notices (committed at BBRE).
handlers.BBMW = function(payload)
	local zoneId, guid, by = string.match(payload, "^(%d+)|(%d+),(.*)$")
	zoneId = tonumber(zoneId)
	if zoneId then
		pending.mw[zoneId] = { guid = tonumber(guid), by = by or "" }
	end
end

-- One poster: Most Wanted, a posse, a writ.
handlers.BBMP = function(payload)
	local guid, mult, by = string.match(payload, "^(%d+)|(%d+),(.*)$")
	local p = guid and posters[tonumber(guid)]
	if p then
		p.mostWanted = { mult = tonumber(mult) / 10, by = by or "" }
	end
end

handlers.BBPP = function(payload)
	local guid, code = string.match(payload, "^(%d+)|(%a+)$")
	local p = guid and posters[tonumber(guid)]
	if p then
		p.can = p.can or {}
		p.can.P = code
	end
end

handlers.BBPW = function(payload)
	local guid, copper, count = string.match(payload, "^(%d+)|(%d+),(%d+)$")
	local p = guid and posters[tonumber(guid)]
	if p then
		p.writ = { copper = tonumber(copper), count = tonumber(count) }
	end
end

-- The price on a zone's bots, with its notices.
handlers.BBWZ = function(payload)
	local zoneId, rows = string.match(payload, "^(%d+)|(.*)$")
	zoneId = tonumber(zoneId)
	if not zoneId then
		return
	end
	pending.writz[zoneId] = pending.writz[zoneId] or {}
	for row in string.gmatch(rows, "([^;]+)") do
		local guid, copper = string.match(row, "^(%d+),(%d+)$")
		if guid then
			pending.writz[zoneId][tonumber(guid)] = tonumber(copper)
		end
	end
end

-- The Quartermaster's list, then the reader's seals.
handlers.BBSH = function(payload)
	for row in string.gmatch(payload, "([^;]+)") do
		local id, price, count = string.match(row, "^(%d+),(%d+),(%d+)$")
		if id then
			table.insert(pending.shop, { id = tonumber(id), price = tonumber(price), count = tonumber(count) })
			Warm("item:" .. id)
		end
	end
end

handlers.BBSE = function(payload)
	BBX.shop = pending.shop
	pending.shop = {}
	BBX.seals = tonumber(payload) or 0
	BBX.shopLoaded = true
	BBX.shopPending = false
	if board:IsShown() and BBX.view.shop then
		BBX.DrawShop()
	end
end

-- Writs: whether the realm has them, then the page.
handlers.BBWO = function(payload)
	BBX.writsOn = payload == "1"
	if not BBX.writsOn then
		BBX.view.writs = false
	end
	if board:IsShown() then
		DrawBoard()
	end
end

handlers.BBWA = function(payload)
	local v = {}
	for number in string.gmatch(payload, "(%d+)") do
		table.insert(v, tonumber(number))
	end
	BBX.feePct = v[1] or 0
	BBX.hours = v[2] or 24
	BBX.amounts = {}
	for i = 3, math.min(#v, 6) do
		table.insert(BBX.amounts, v[i])
	end
	pending.killers = {}
	pending.writs = {}
end

handlers.BBWK = function(payload)
	for row in string.gmatch(payload, "([^;]+)") do
		local guid, bot, ago, name = string.match(row, "^(%d+),(%d),(%d+),(.+)$")
		if guid then
			table.insert(pending.killers, { guid = tonumber(guid), bot = bot == "1", ago = tonumber(ago), name = name })
		end
	end
end

handlers.BBWL = function(payload)
	for row in string.gmatch(payload, "([^;]+)") do
		local guid, bot, copper, count, left, name = string.match(row, "^(%d+),(%d),(%d+),(%d+),(%d+),(.+)$")
		if guid then
			table.insert(pending.writs, { guid = tonumber(guid), bot = bot == "1", copper = tonumber(copper),
				count = tonumber(count), left = tonumber(left), name = name })
		end
	end
end

handlers.BBWC = function(payload)
	local copper, count = string.match(payload, "^(%d+),(%d+)$")
	BBX.earned = tonumber(copper) or 0
	BBX.earnedCount = tonumber(count) or 0
end

handlers.BBWE = function()
	BBX.killers = pending.killers
	BBX.writs = pending.writs
	pending.killers = {}
	pending.writs = {}
	BBX.writsLoaded = true
	BBX.writPending = false
	if board:IsShown() and BBX.view.writs then
		BBX.DrawWrits()
	end
end

local driver = CreateFrame("Frame")
driver:RegisterEvent("CHAT_MSG_ADDON")
driver:RegisterEvent("GOSSIP_SHOW")
driver:RegisterEvent("ZONE_CHANGED_NEW_AREA")
driver:SetScript("OnEvent", function(self, event, prefix, message)
	if event == "CHAT_MSG_ADDON" then
		if prefix ~= "CCGAME" or type(message) ~= "string" then
			return
		end
		local tag, payload = string.match(message, "^(BB%u%u):(.*)$")
		local handler = tag and handlers[tag]
		if handler then
			handler(payload)
		end
	elseif event == "GOSSIP_SHOW" then
		-- The board's own gossip menu, the fallback for a client without this
		-- addon. GossipFrame has already shown it by the time this runs, and
		-- closing it here happens before anything is drawn.
		if GetTime() <= expectGossipUntil then
			expectGossipUntil = 0
			CloseGossip()
		end
	elseif event == "ZONE_CHANGED_NEW_AREA" then
		if board:IsShown() then
			board:Hide()
		end
	end
end)
