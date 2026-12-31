-- CENTURION_PetGardenGames: the Pet Garden's four small games that are played in a window. Poppy, the garden's keeper, starts them
-- (scripts/Custom/pet_garden.cpp); she also has two that are played in the garden itself.
--
--   receives  CCGAME     PETG:GAME:<number>^<best so far>^<creature>^<name>    play this one, with this pet
--                        PETG:SCORED:<number>^<score>^<best>^<what it brings, or nothing>
--   sends     CCGAMEREQ  PETG:SCORE:<number>^<score> | PETG:PLAY:<number>
--
-- The realm knows what a score is worth and what is possible; it gives a little fruit once a day.

local garden = CenturionPetGarden
if not garden then
	return
end

local WIDTH, HEIGHT = 420, 300		-- of the field the games are played on
local ICONS, ART = "Interface\\Icons\\", "Interface\\PetGarden\\"	-- ART: tools/petgarden/game_art.py

local window = garden.Window("CenturionPetGames", WIDTH + 28, HEIGHT + 78, "")
local field = CreateFrame("Frame", nil, window)
field:SetWidth(WIDTH)
field:SetHeight(HEIGHT)
field:SetPoint("TOP", window, "TOP", 0, -62)
field:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background" })
field:SetBackdropColor(0.10, 0.16, 0.12, 0.9)
local points = window:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
points:SetPoint("BOTTOMLEFT", field, "TOPLEFT", 2, 6)
local clock = window:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
clock:SetPoint("BOTTOMRIGHT", field, "TOPRIGHT", -2, 6)

-- The card before and after a game: what to do, what came of it.
local cover = CreateFrame("Frame", nil, field)
cover:SetAllPoints()
cover:SetFrameLevel(field:GetFrameLevel() + 30)
cover:EnableMouse(true)
local shade = cover:CreateTexture(nil, "BACKGROUND")
shade:SetAllPoints()
shade:SetTexture(0.03, 0.06, 0.04, 0.88)
local head = cover:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
head:SetPoint("TOP", cover, "TOP", 0, -28)
local words = cover:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
words:SetPoint("TOP", head, "BOTTOM", 0, -12)
words:SetWidth(330)
local pet = garden.Picture(cover, 120, 110)
pet:SetPoint("BOTTOM", cover, "BOTTOM", 0, 52)
local start = CreateFrame("Button", "CenturionPetGamesStart", cover, "UIPanelButtonTemplate")
start:SetWidth(120)
start:SetHeight(24)
start:SetPoint("BOTTOM", cover, "BOTTOM", 0, 20)

local GAMES = {}	-- [number] = { name, rules, Setup(game), Begin(game), Update(game, elapsed), Clear(game) }
local now = { score = 0, best = 0 }	-- number, score, best, creature, name; on: it is being played; left: seconds, nil for none

local function Score(score)
	now.score = score
	points:SetText(("%s %d"):format(now.game.counts or "Points:", score))
end

local function Finish()
	if not now.on then
		return
	end
	now.on = false
	now.game.Clear(now.game)
	head:SetText("Over!")
	words:SetText(("%s %d"):format(now.game.counts or "Points:", now.score))
	start:SetText("Again")
	pet:ShowPet(now.creature)
	cover:Show()
	garden.Send(("SCORE:%d^%d"):format(now.number, now.score))
end

local function Begin()
	cover:Hide()
	now.on, now.left = true, now.game.seconds
	clock:SetText("")
	Score(0)
	now.game.Begin(now.game)
end

local function Open(number, best, creature, name)
	local game = GAMES[number]
	if not game then
		return
	end
	if now.on then
		now.on = false
		now.game.Clear(now.game)
	end
	now.number, now.best, now.creature, now.name, now.game = number, best, creature, name, game
	if not game.ready then
		game.ready = true
		game.frame = CreateFrame("Frame", nil, field)
		game.frame:SetAllPoints()
		game.Setup(game, game.frame)
	end
	for _, other in pairs(GAMES) do
		if other.frame then
			if other == game then other.frame:Show() else other.frame:Hide() end
		end
	end
	window:SetCaption(game.name)
	window:Show()
	if now.again then
		now.again = nil
		Begin()
		return
	end
	points:SetText(best > 0 and "Your best: " .. best or "")
	clock:SetText("")
	head:SetText(game.name)
	words:SetText(game.rules:format(name))
	pet:ShowPet(creature)
	start:SetText("Play")
	cover:Show()
end

start:SetScript("OnClick", function()
	PlaySound("igMainMenuOptionCheckBoxOn")
	if start:GetText() == "Again" then
		now.again = true
		garden.Send("PLAY:" .. now.number)
	else
		Begin()
	end
end)
window:SetScript("OnHide", function()
	if now.on then
		now.on = false
		now.game.Clear(now.game)
	end
	now.again = nil
end)
-- Whatever was being played, it was in the garden that has just been left.
window:RegisterEvent("PLAYER_ENTERING_WORLD")
window:SetScript("OnEvent", window.Hide)
window:SetScript("OnUpdate", function(self, elapsed)
	if not now.on then
		return
	end
	elapsed = math.min(elapsed, 0.1)
	if now.left then
		now.left = math.max(0, now.left - elapsed)
		clock:SetText(("%d s"):format(math.ceil(now.left)))
		clock:SetTextColor(1, now.left < 10 and 0.4 or 1, now.left < 10 and 0.3 or 1)
	end
	now.game.Update(now.game, elapsed)
	if now.on and now.left == 0 then
		Finish()
	end
end)

function garden.handlers.GAME(payload)
	local number, best, creature, name = payload:match("^(%d+)%^(%d+)%^(%d+)%^(.+)$")
	if number then
		Open(tonumber(number), tonumber(best), tonumber(creature), name)
	end
end

function garden.handlers.SCORED(payload)
	local number, score, best, brings = payload:match("^(%d+)%^(%d+)%^(%d+)%^(.*)$")
	if tonumber(number) ~= now.number or now.on then
		return
	end
	local new = tonumber(score) > now.best
	now.best = tonumber(best)
	words:SetText(("%s %s%s\n\n%s"):format(now.game.counts or "Points:", score, new and "  |cff40ff40Your best so far!|r" or "   (your best: " .. best .. ")",
		brings ~= "" and ("|cffffd100%s brings you %s.|r"):format(now.name, brings) or ""))
	PlaySound(brings ~= "" and "LOOTWINDOWCOINSOUND" or "igQuestListComplete")
end

local function Icon(parent, size, texture)
	local t = parent:CreateTexture(nil, "ARTWORK")
	t:SetWidth(size)
	t:SetHeight(size)
	if texture then t:SetTexture(texture) end
	return t
end

------------------------------------------------------------------
-- 3 Memory
------------------------------------------------------------------
local FOOD = { "INV_Misc_Food_19", "INV_Misc_Food_24", "INV_Misc_Fish_02", "INV_Misc_Food_100_HardCheese", "INV_Misc_Food_106_FjordPeach", "INV_Misc_Food_153_Doughnut", "INV_Misc_Petbiscuit_01" }
local COVERED = ART .. "CardBack"
local CARD, COLUMNS = 52, 7

GAMES[3] = {
	name = "Memory", counts = "Points:",
	rules = "Find the seven pairs, in as few turns as you can.\nWatch %s: it likes to push the cards around!",
	Setup = function(g, frame)
		g.cards = {}
		for i = 1, 14 do
			local card = CreateFrame("Button", "CenturionPetGamesCard" .. i, frame)
			card:SetWidth(CARD)
			card:SetHeight(CARD)
			card.icon = Icon(card, CARD)
			card.icon:SetAllPoints()
			card:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
			card:SetScript("OnClick", function(self) g.Turn(g, self) end)
			g.cards[i] = card
		end
		g.said = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
		g.said:SetPoint("BOTTOM", frame, "BOTTOM", 0, 22)
	end,
	At = function(place) return 12 + ((place - 1) % COLUMNS) * 58, -56 - math.floor((place - 1) / COLUMNS) * 70 end,
	Lay = function(g, card, x, y)
		card:ClearAllPoints()
		card:SetPoint("TOPLEFT", g.frame, "TOPLEFT", x, y)
	end,
	Begin = function(g)
		local deck = {}
		for i = 1, 14 do deck[i] = FOOD[(i - 1) % 7 + 1] end
		for i = 14, 2, -1 do
			local k = math.random(i)
			deck[i], deck[k] = deck[k], deck[i]
		end
		for i, card in ipairs(g.cards) do
			card.what, card.open, card.done, card.place = deck[i], false, false, i
			card.icon:SetTexture(COVERED)
			card:SetAlpha(1)
			g.Lay(g, card, g.At(i))
			card:Show()
		end
		g.turns, g.misses, g.pairs, g.first, g.second, g.push = 0, 0, 0, nil, nil, nil
		g.said:SetText("")
	end,
	Turn = function(g, card)
		if not now.on or g.second or g.push or card.open or card.done then
			return
		end
		card.open = true
		card.icon:SetTexture(ICONS .. card.what)
		PlaySound("igMainMenuOptionCheckBoxOn")
		if not g.first then
			g.first = card
			return
		end
		g.turns = g.turns + 1
		g.second, g.wait = card, g.first.what == card.what and 0.35 or 0.9
		clock:SetText(("Turn %d"):format(g.turns))
	end,
	-- Two covered cards trade places.
	Push = function(g)
		local covered = {}
		for _, card in ipairs(g.cards) do if not card.done then covered[#covered + 1] = card end end
		if #covered < 4 then
			return
		end
		local a = table.remove(covered, math.random(#covered))
		local b = covered[math.random(#covered)]
		g.push = { a = a, b = b, at = 0 }
		a:SetFrameLevel(g.frame:GetFrameLevel() + 6)
		g.said:SetText(now.name .. " pushes two cards around!")
	end,
	Update = function(g, elapsed)
		if g.push then
			local p = g.push
			p.at = math.min(1, p.at + elapsed / 0.9)
			local ax, ay = g.At(p.a.place)
			local bx, by = g.At(p.b.place)
			local s = p.at * p.at * (3 - 2 * p.at)
			g.Lay(g, p.a, ax + (bx - ax) * s, ay + (by - ay) * s + 26 * math.sin(math.pi * s))
			g.Lay(g, p.b, bx + (ax - bx) * s, by + (ay - by) * s - 26 * math.sin(math.pi * s))
			if p.at == 1 then
				p.a.place, p.b.place = p.b.place, p.a.place
				p.a:SetFrameLevel(g.frame:GetFrameLevel() + 2)
				g.push = nil
				g.said:SetText("")
			end
			return
		end
		if not g.second then
			return
		end
		g.wait = g.wait - elapsed
		if g.wait > 0 then
			return
		end
		local a, b = g.first, g.second
		g.first, g.second = nil, nil
		if a.what == b.what then
			a.done, b.done = true, true
			a:SetAlpha(0.35)
			b:SetAlpha(0.35)
			g.pairs = g.pairs + 1
			PlaySound("LOOTWINDOWCOINSOUND")
			if g.pairs == 7 then
				Score(math.max(1, 30 - g.turns))
				Finish()
			end
			return
		end
		for _, card in ipairs({ a, b }) do
			card.open = false
			card.icon:SetTexture(COVERED)
		end
		g.misses = g.misses + 1
		if g.misses % 3 == 0 then
			g.Push(g)
		end
	end,
	Clear = function(g) g.push, g.first, g.second = nil, nil, nil end,
}

------------------------------------------------------------------
-- 4 Rock, Paper, Scissors
------------------------------------------------------------------
-- Each beats the one before it: paper rock, scissors paper, rock scissors.
local HANDS = { "Rock", "Paper", "Scissors" }

local function HandCard(parent, name, size)
	local card = CreateFrame("Button", name, parent)
	card:SetWidth(size)
	card:SetHeight(size)
	card.icon = Icon(card, size)
	card.icon:SetAllPoints()
	card.label = card:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
	card.label:SetPoint("TOP", card, "BOTTOM", 0, -1)
	function card:Is(hand)
		self.hand = hand
		self.icon:SetTexture(ART .. HANDS[hand])
		self.label:SetText(HANDS[hand])
	end
	return card
end

GAMES[4] = {
	name = "Rock, Paper, Scissors", counts = "Beaten:", seconds = 30,
	rules = "Ten cards go around. Beat the one in front with a card from your hand: paper wraps rock, scissors cut paper, rock breaks scissors.\nA wrong card costs you two seconds.",
	Setup = function(g, frame)
		g.ring = {}
		for i = 1, 10 do g.ring[i] = HandCard(frame, nil, 40) end
		g.hand = {}
		for i = 1, 3 do
			local card = HandCard(frame, "CenturionPetGamesHand" .. i, 52)
			card:SetPoint("BOTTOM", frame, "BOTTOM", (i - 2) * 84, 20)
			card:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
			card:SetScript("OnClick", function() g.Play(g, i) end)
			g.hand[i] = card
		end
		g.mark = frame:CreateTexture(nil, "BACKGROUND")
		g.mark:SetTexture("Interface\\Buttons\\CheckButtonHilight")
		g.mark:SetBlendMode("ADD")
		g.mark:SetWidth(84)
		g.mark:SetHeight(84)
		g.said = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
		g.said:SetPoint("CENTER", frame, "TOP", 0, -84)
	end,
	Begin = function(g)
		for _, card in ipairs(g.ring) do card:Is(math.random(3)) card.gone = 0 card:SetAlpha(1) card:Show() end
		-- One of each to begin with, so there is always an answer to the first.
		for i, card in ipairs(g.hand) do card:Is(i) card:SetAlpha(1) end
		g.angle, g.front, g.pause = 0, 1, 0
		g.said:SetText("")
	end,
	Play = function(g, i)
		if not now.on or g.pause > 0 then
			return
		end
		local front, mine = g.ring[g.front], g.hand[i]
		if front.gone > 0 then
			return
		end
		if mine.hand == front.hand % 3 + 1 then
			front.gone = 1
			Score(now.score + 1)
			g.said:SetText("|cff40ff40" .. HANDS[mine.hand] .. "!|r")
			PlaySound("LOOTWINDOWCOINSOUND")
			mine:Is(math.random(3))
		else
			now.left = math.max(0, now.left - 2)
			g.said:SetText("|cffff6040" .. (mine.hand == front.hand and "The same!" or "No!") .. "|r")
			PlaySound("igQuestFailed")
			g.pause = 0.4
			mine:Is(math.random(3))
		end
		g.saidAt = GetTime()
	end,
	Update = function(g, elapsed)
		g.pause = math.max(0, g.pause - elapsed)
		if g.saidAt and GetTime() > g.saidAt + 0.8 then g.saidAt = nil g.said:SetText("") end
		-- A card stands in front for a moment, then the ring turns by one. It turns at once when the front one is beaten.
		g.angle = g.angle + elapsed * (g.ring[g.front].gone > 0 and 3.2 or 0.85)
		if g.angle >= 1 then
			g.angle = g.angle - 1
			local left = g.ring[g.front]
			if left.gone > 0 then left:Is(math.random(3)) left.gone = 0 end
			g.front = g.front % 10 + 1
		end
		local turn = g.angle < 0.65 and 0 or (g.angle - 0.65) / 0.35
		for i, card in ipairs(g.ring) do
			local a = ((i - g.front - turn) % 10) / 10 * 2 * math.pi
			local x, y = 150 * math.sin(a), -92 - 62 * math.cos(a)
			local near = (1 + math.cos(a)) / 2
			local size = 0.7 + 0.5 * near
			card:ClearAllPoints()
			card:SetScale(size)
			card:SetPoint("CENTER", g.frame, "TOP", x / size, y / size)
			card:SetFrameLevel(g.frame:GetFrameLevel() + 1 + math.floor(near * 10))
			card:SetAlpha(card.gone > 0 and 0.15 or 0.45 + 0.55 * near)
		end
		g.mark:ClearAllPoints()
		g.mark:SetPoint("CENTER", g.frame, "TOP", 0, -154)
	end,
	Clear = function(g) g.said:SetText("") end,
}

------------------------------------------------------------------
-- 5 Bounce
------------------------------------------------------------------
local SPRING, BODY = 74, 54

GAMES[5] = {
	name = "Bounce", counts = "Coins:", seconds = 60,
	rules = "Move the spring with the mouse and keep %s in the air. Catch as many coins as you can.\nThree falls, or one minute, and it is over.",
	Setup = function(g, frame)
		g.spring = frame:CreateTexture(nil, "ARTWORK")
		g.spring:SetTexture("Interface\\TargetingFrame\\UI-StatusBar")
		g.spring:SetVertexColor(0.95, 0.65, 0.2)
		g.spring:SetWidth(SPRING)
		g.spring:SetHeight(10)
		g.coil = {}
		for i = 1, 3 do
			local c = frame:CreateTexture(nil, "BORDER")
			c:SetTexture("Interface\\TargetingFrame\\UI-StatusBar")
			c:SetVertexColor(0.6, 0.6, 0.65)
			c:SetHeight(3)
			g.coil[i] = c
		end
		g.pet = garden.Picture(frame, BODY + 16, BODY + 16)
		g.pet:SetFrameLevel(frame:GetFrameLevel() + 5)
		g.coins = {}
		for i = 1, 6 do g.coins[i] = Icon(frame, 26, ART .. "Coin") end
		g.lives = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
		g.lives:SetPoint("TOPLEFT", frame, "TOPLEFT", 8, -8)
	end,
	-- Nowhere it just was, and never so low that it falls into the lap.
	Coin = function(g, coin)
		coin.x, coin.y, coin.wait = 24 + math.random() * (WIDTH - 48), 96 + math.random() * (HEIGHT - 126), 0
		coin:ClearAllPoints()
		coin:SetPoint("CENTER", g.frame, "BOTTOMLEFT", coin.x, coin.y)
		coin:Show()
	end,
	Throw = function(g)
		g.x, g.y, g.vx, g.vy, g.squash = WIDTH / 2, HEIGHT - 40, (math.random() < 0.5 and -1 or 1) * 40, 0, 0
	end,
	Begin = function(g)
		g.falls, g.at = 0, WIDTH / 2
		for _, coin in ipairs(g.coins) do g.Coin(g, coin) end
		g.pet:ShowPet(now.creature)
		g.Throw(g)
		g.lives:SetText("Tries: 3")
	end,
	Update = function(g, elapsed)
		local x = GetCursorPosition() / g.frame:GetEffectiveScale() - g.frame:GetLeft()
		if garden.cursor then x = garden.cursor(g) end	-- the self-test holds the mouse
		g.at = math.max(SPRING / 2, math.min(WIDTH - SPRING / 2, x))
		-- Small steps: the fall is fast.
		local steps = math.max(1, math.ceil(elapsed / 0.012))
		local dt = elapsed / steps
		for _ = 1, steps do
			g.vy = g.vy - 620 * dt
			g.x, g.y = g.x + g.vx * dt, g.y + g.vy * dt
			if g.x < BODY / 2 then g.x, g.vx = BODY / 2, math.abs(g.vx) end
			if g.x > WIDTH - BODY / 2 then g.x, g.vx = WIDTH - BODY / 2, -math.abs(g.vx) end
			if g.y > HEIGHT - BODY / 2 and g.vy > 0 then g.vy = -g.vy * 0.3 end
			if g.vy < 0 and g.y < 26 + BODY / 2 and g.y > 6 + BODY / 2 and math.abs(g.x - g.at) < SPRING / 2 + 14 then
				g.y, g.vy = 26 + BODY / 2, 545
				g.vx = math.max(-260, math.min(260, g.vx * 0.35 + (g.x - g.at) * 6.5))
				g.squash = 1
				PlaySound("igMainMenuOptionCheckBoxOn")
			end
			for _, coin in ipairs(g.coins) do
				if coin.wait == 0 and (coin.x - g.x) ^ 2 + (coin.y - g.y) ^ 2 < (BODY / 2 + 11) ^ 2 then
					coin.wait = 0.7
					coin:Hide()
					Score(now.score + 1)
					PlaySound("LOOTWINDOWCOINSOUND")
				end
			end
		end
		for _, coin in ipairs(g.coins) do
			if coin.wait > 0 then
				coin.wait = math.max(0, coin.wait - elapsed)
				if coin.wait == 0 then g.Coin(g, coin) end
			end
		end
		g.squash = math.max(0, g.squash - 5 * elapsed)
		local top = 26 - 8 * g.squash
		g.spring:ClearAllPoints()
		g.spring:SetPoint("TOP", g.frame, "BOTTOMLEFT", g.at, top)
		for i, c in ipairs(g.coil) do
			c:ClearAllPoints()
			c:SetWidth(SPRING * 0.5)
			c:SetPoint("TOP", g.frame, "BOTTOMLEFT", g.at + (i % 2 == 0 and 5 or -5), (top - 10) * i / 4 + 2)
		end
		g.pet:ClearAllPoints()
		g.pet:SetPoint("CENTER", g.frame, "BOTTOMLEFT", g.x, math.max(BODY / 2, g.y))
		if g.y < BODY / 2 - 6 then
			g.falls = g.falls + 1
			g.lives:SetText("Tries: " .. 3 - g.falls)
			PlaySound("igQuestFailed")
			if g.falls == 3 then
				Finish()
			else
				g.Throw(g)
			end
		end
	end,
	Clear = function(g) g.pet:Hide() end,
}

------------------------------------------------------------------
-- 6 Ball
------------------------------------------------------------------
local CELL, ACROSS, UP, ENOUGH = 30, 9, 8, 10
local COLOURS = { ART .. "BallRed", ART .. "BallGreen" }

GAMES[6] = {
	name = "Ball", counts = "Balls:", seconds = 120,
	rules = "Click where the ball should fall. When ten of one colour touch each other, they are gone, and you have their points.\nDo not let a column grow over the top!",
	Setup = function(g, frame)
		g.left = (WIDTH - ACROSS * CELL) / 2
		local pit = frame:CreateTexture(nil, "BORDER")
		pit:SetTexture(0, 0, 0, 0.45)
		pit:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", g.left - 3, 8)
		pit:SetWidth(ACROSS * CELL + 6)
		pit:SetHeight(UP * CELL + 3)
		g.beam = frame:CreateTexture(nil, "BORDER")
		g.beam:SetTexture(1, 1, 1, 0.07)
		g.beam:SetWidth(CELL)
		g.beam:SetHeight(UP * CELL)
		g.unused = {}
		local catcher = CreateFrame("Button", "CenturionPetGamesPit", frame)
		catcher:SetAllPoints()
		catcher:SetScript("OnClick", function() g.Drop(g) end)
		g.next = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
		g.next:SetPoint("TOPLEFT", frame, "TOPLEFT", 8, -8)
		g.next:SetText("Next:")
		g.nextBall = Icon(frame, 30)
		g.nextBall:SetPoint("LEFT", g.next, "RIGHT", 4, 0)
	end,
	Ball = function(g, colour)
		local ball = table.remove(g.unused) or Icon(g.frame, CELL + 2)
		ball.colour = colour
		ball:SetTexture(COLOURS[colour])
		ball:SetAlpha(1)
		ball:Show()
		return ball
	end,
	Put = function(g, ball, x, y)
		ball:ClearAllPoints()
		ball:SetPoint("CENTER", g.frame, "BOTTOMLEFT", x, y)
	end,
	X = function(g, column) return g.left + (column - 0.5) * CELL end,
	Y = function(row) return 10 + (row - 0.5) * CELL end,
	Fresh = function(g)
		g.held = g.Ball(g, g.coming)
		g.coming = math.random(2)
		g.nextBall:SetTexture(COLOURS[g.coming])
		g.patience = 4
	end,
	Begin = function(g)
		g.columns, g.falling, g.popping, g.column = {}, {}, {}, 5
		for column = 1, ACROSS do g.columns[column] = {} end
		g.coming = math.random(2)
		g.Fresh(g)
	end,
	Drop = function(g)
		if not now.on or not g.held or #g.popping > 0 then
			return
		end
		local column = g.columns[g.column]
		if #column >= UP then
			Finish()
			return
		end
		local ball = g.held
		column[#column + 1] = ball
		ball.y, ball.v = HEIGHT - 16, 120
		g.held, g.wait = nil, 0.12
	end,
	-- All of one colour that touch each other, up, down and to the sides.
	Group = function(g, column, row, seen)
		local found, look, colour = {}, { { column, row } }, g.columns[column][row].colour
		while #look > 0 do
			local at = table.remove(look)
			local key = at[1] * 100 + at[2]
			local ball = g.columns[at[1]] and g.columns[at[1]][at[2]]
			if ball and ball.colour == colour and not seen[key] then
				seen[key] = true
				found[#found + 1] = ball
				for _, by in ipairs({ { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } }) do look[#look + 1] = { at[1] + by[1], at[2] + by[2] } end
			end
		end
		return found
	end,
	Update = function(g, elapsed)
		local x = GetCursorPosition() / g.frame:GetEffectiveScale() - g.frame:GetLeft()
		if garden.cursor then x = garden.cursor(g) end
		g.column = math.max(1, math.min(ACROSS, math.floor((x - g.left) / CELL) + 1))
		g.beam:ClearAllPoints()
		g.beam:SetPoint("BOTTOM", g.frame, "BOTTOMLEFT", g.X(g, g.column), 10)

		-- Balls that have been popped fade, then everything above them comes down.
		if #g.popping > 0 then
			g.fade = g.fade - elapsed
			for _, ball in ipairs(g.popping) do ball:SetAlpha(math.max(0, g.fade / 0.35)) end
			if g.fade > 0 then
				return
			end
			local gone = {}
			for _, ball in ipairs(g.popping) do gone[ball] = true ball:Hide() g.unused[#g.unused + 1] = ball end
			for _, column in ipairs(g.columns) do
				for row = #column, 1, -1 do if gone[column[row]] then table.remove(column, row) end end
			end
			g.popping = {}
		end

		local still = true
		for number, column in ipairs(g.columns) do
			for row, ball in ipairs(column) do
				local rest = g.Y(row)
				if ball.y > rest then
					ball.v = ball.v + 1500 * elapsed
					ball.y = math.max(rest, ball.y - ball.v * elapsed)
					still = still and ball.y == rest
				else
					ball.v = 0
				end
				g.Put(g, ball, g.X(g, number), ball.y)
			end
		end
		if still then
			local seen = {}
			for number, column in ipairs(g.columns) do
				for row in ipairs(column) do
					if not seen[number * 100 + row] then
						local group = g.Group(g, number, row, seen)
						if #group >= ENOUGH then for _, ball in ipairs(group) do g.popping[#g.popping + 1] = ball end end
					end
				end
			end
			if #g.popping > 0 then
				g.fade = 0.35
				Score(now.score + #g.popping)
				PlaySound("LOOTWINDOWCOINSOUND")
				return
			end
		end

		if g.held then
			g.Put(g, g.held, g.X(g, g.column), HEIGHT - 16)
			-- It does not wait for ever.
			g.patience = g.patience - elapsed
			if g.patience <= 0 then g.Drop(g) end
		else
			g.wait = g.wait - elapsed
			if g.wait <= 0 then g.Fresh(g) end
		end
	end,
	Clear = function(g)
		for _, column in ipairs(g.columns) do for _, ball in ipairs(column) do ball:Hide() g.unused[#g.unused + 1] = ball end end
		if g.held then g.held:Hide() g.unused[#g.unused + 1] = g.held end
		g.columns, g.popping, g.held = {}, {}, nil
	end,
}
