-- The Play of the Game (client: Object/ObjectClient/PlayOfTheGame.cpp, CenturionPlayOfTheGame.lua; server:
-- Battlegrounds/BattlegroundPlay*.cpp) at the end of real matches on CenturionDev, in one login. Run it through
-- play_of_the_game_run.sh, which starts and ends each match over the realm's console and switches the realm's settings.
--   watch    Arathi Basin, the player at the own base and the play far away: seen to its end, filmed for the GIF
--   escape   a 3v3 arena skirmish: Escape two seconds into the picture
--   camera   Arathi Basin: the camera is turned a quarter to the right and moved 5 yd away in the middle of it, filmed too
--   combat   Arathi Basin: the match ends in the middle of a fight, after an addon has touched what our code reads; the podium follows.
--            Before 2027-01-02 the client refused to put the interface away then, and there was no play
--   leave    Arathi Basin: Leave Battleground pressed two seconds into the picture
--   late     Arathi Basin: the card comes and the clip does not: the final scores as soon as the card is over
--   off      Arathi Basin with the option off: the stock end of a match
--   keyoff   Arathi Basin with the option on and the realm's key off: the same
--   cancel   a 3v3 arena skirmish, left while it is under way: the realm breaks it off (EndNow)
--   empty    Arathi Basin, left while it is under way: nobody but bots is in it any more, so the realm ends it
-- The victory podium is on in watch, where it follows the play without the scores between them, and in escape, where it must not
-- come by itself; off in the others, which are about the scores. In both the play is seen a second time by Replay Play of the
-- Game on the scoreboard, with the podium beside it and without. The winners on the podium have to stand, not to hover.
-- It starts beside the arena battlemaster in Orgrimmar, where every match puts it back. The realm needs
-- Centurion.PlayOfTheGame.Enable = 1 and, as its matches here are all bots, MinScore = 1.
-- "CHECK ok/FAIL" lines are the verdict.
local MATCHES = MATCHES or { "keyoff", "watch", "escape", "off", "cancel", "empty" }
local MODE = "-"
local shotCount = 0
local function L(text) table.insert(MadosSelfTestLog, ("%.2f PLAY %s: %s"):format(GetTime(), MODE, text)) end
local function Check(good, text) L(("CHECK %s %s: %s"):format(good and "ok" or "FAIL", MODE, text)) end
seterrorhandler(function(message) L("LUA ERROR " .. tostring(message)) end)
local function Sleep(seconds) coroutine.yield(seconds) end
local function Shot(label)
    shotCount = shotCount + 1
    L(("shot %d %s"):format(shotCount, label))
    Screenshot()
    Sleep(1)
end
ActionStatus:UnregisterAllEvents()      -- no "Screen Captured" across the picture
local function Quit(why)
    L("quit: " .. why)
    Sleep(1)
    ForceQuit()
    Sleep(60)
end

local function QA()
    local q = {}
    q.why, q.clock, q.from, q.to, q.size, q.packets, q.handled, q.actors, q.here, q.loaded, q.missing,
        q.cx, q.cy, q.cz, q.sx, q.sy, q.sz, q.tx, q.ty, q.tz, q.said, q.arrived, q.own, q.forced = MadosQAPlayOfTheGame()
    return q
end
local function Describe(q)
    return ("'%s' at %d ms of %d to %d; %d bytes, %d of %d packets; %d of %d stand-ins here, %d missing at first, whole after %d ms, land after %d ms; camera %.1f %.1f %.1f, star %.1f %.1f %.1f, target %.1f %.1f %.1f; realm told %d")
        :format(q.why, q.clock, q.from, q.to, q.size, q.handled, q.packets, q.here, q.actors, q.missing, q.arrived, q.loaded, q.cx, q.cy, q.cz, q.sx, q.sy, q.sz, q.tx, q.ty, q.tz, q.said)
end
local function Showing() return CenturionPlayOfTheGameFrame ~= nil and CenturionPlayOfTheGameFrame:IsVisible() and true or false end
local function Inside() return select(2, IsInInstance()) ~= "none" end
-- The podium in the world (CenturionVictoryPodium.lua): a client from before it has it beside the scoreboard and no such function.
local function PodiumUp() return CenturionVictoryPodium ~= nil and CenturionVictoryPodium:IsVisible() and true or false end
local function PodiumFollows() return CenturionAfterPlayOfTheGame ~= nil and GetCVar("victoryPodium") == "1" and CenturionPodium_GetNumPlaces() > 0 end

-- Which animations the winners play, frame by frame (Types.h in the client: 0 stands, 193 hovers), and for how many frames.
local function LookAtWinners(seen)
    if not (MadosQAPodiumAnimation and PodiumUp()) then return end
    for place = 1, 3 do
        local anim = MadosQAPodiumAnimation(place)
        if anim then
            seen.anims[place] = seen.anims[place] or {}
            seen.anims[place][anim] = (seen.anims[place][anim] or 0) + 1
        end
    end
end
local function TheyStand(seen)
    for place = 1, 3 do
        local words = {}
        for anim, frames in pairs(seen.anims[place] or {}) do table.insert(words, ("%d for %d frames"):format(anim, frames)) end
        L(("winner %d played animation %s"):format(place, table.concat(words, ", ")))
        Check(seen.anims[place] and seen.anims[place][0] and not seen.anims[place][193], ("winner %d stands on the podium"):format(place))
    end
end

local function WaitFor(seconds, condition)
    local until_ = GetTime() + seconds
    while GetTime() < until_ do
        if condition() then return true end
        Sleep(0.1)
    end
    return condition()
end

-- What any addon may do, then a fight to the end of the match. Asked for again once a second: out of combat nothing is refused,
-- and every check would pass on a client that loses the play.
local fighter, since, refused = CreateFrame("Frame"), 0, 0
fighter:SetScript("OnUpdate", function(_, elapsed)
    since = since + elapsed
    if MODE ~= "combat" or not fighter.on or since < 1 then return end
    since = 0
    if not InCombatLockdown() then MadosQASecure("TargetNearestEnemy(); AttackTarget()") end
end)
local function Say(text) SendChatMessage(text, "SAY") Sleep(0.5) end
local function Fight()
    RAID_CLASS_COLORS = RAID_CLASS_COLORS
    Check(not issecurevariable("RAID_CLASS_COLORS"), "an addon has touched what our code reads")
    Say(".cheat god on")
    Say(".gm off")
    Say(".npc add temp noloot 12179")
    fighter.on, refused = true, 0
    Check(WaitFor(15, function() return InCombatLockdown() end), "in combat")
end
local function Peace()
    fighter.on = false
    Say(".cheat god off")
    Say(".combatstop Madosprobe")
end

-- What the play must not cause: the interface hearing of its stand-ins, whose GUIDs begin with F000.
local heard = { log = 0, arena = 0 }
local events = CreateFrame("Frame")
for _, event in ipairs({ "UI_ERROR_MESSAGE", "CHAT_MSG_SYSTEM", "CHAT_MSG_MONSTER_YELL", "COMBAT_LOG_EVENT_UNFILTERED", "ARENA_OPPONENT_UPDATE", "ADDON_ACTION_BLOCKED", "ADDON_ACTION_FORBIDDEN", "CHAT_MSG_ADDON" }) do events:RegisterEvent(event) end
events:SetScript("OnEvent", function(_, event, ...)
    if event == "COMBAT_LOG_EVENT_UNFILTERED" then
        local _, _, source, _, _, dest = ...
        if tostring(source):find("^0x[fF]000") or tostring(dest):find("^0x[fF]000") then heard.log = heard.log + 1 end
    elseif event == "CHAT_MSG_ADDON" then
        local prefix, text = ...
        -- A realm that knows PLAYEND keeps it and writes it down; an older one sends it back.
        if prefix == "CCGAMEREQ" and tostring(text):find("^PLAYEND") then L("told the realm: " .. text) end
    elseif event:find("^ADDON_ACTION") then
        -- The raid window reads the same colours, and is drawn anew for every bot that leaves: Blizzard's, and only for what Fight does.
        if tostring(select(2, ...)):find("^RaidGroupButton") then return end
        refused = refused + 1
        L(("%s %s %s"):format(event, tostringall(...)))
    elseif event == "ARENA_OPPONENT_UPDATE" then
        if Showing() then
            local token, what = ...
            L(("ARENA_OPPONENT_UPDATE %s %s: %s %s"):format(tostring(token), tostring(what), tostring(token and UnitName(token)), tostring(token and UnitGUID(token))))
            heard.arena = heard.arena + 1
        end
    elseif not tostring((...)):find("^GM mode is") then       -- Fight's own .gm off
        L(event .. " " .. tostring((...)))
    end
end)

local seen
-- What is summoned in the middle of a play (a totem, a trap, a pet) is not there when it begins: it has come by its end.
local function AllCame()
    return seen.actors >= 1 and (seen.missing == 0 or (seen.most or 0) >= seen.actors), ("all %d stand-ins came, %d of them after it began"):format(seen.actors, seen.missing)
end

-- The end of a match, frame by frame.
local burstNext, burstUntil = 0, 0
local function Forget() seen = { frames = 0, longest = 0, nearest = 1e9, farthest = 0, moved = 0, most = 0, maxDark = 0, anims = {} } end
Forget()
local watch = CreateFrame("Frame")
watch:SetScript("OnUpdate", function(_, elapsed)
    local now = GetTime()
    if now < burstUntil and now >= burstNext then
        burstNext = math.max(burstNext + 1 / 12, now)
        shotCount = shotCount + 1
        Screenshot()
    end
    if (MODE == "cancel" or MODE == "empty") and Inside() and Showing() then seen.flash = (seen.flash or 0) + 1 end
    if not seen.ended then
        if not (Inside() and GetBattlefieldWinner()) then return end
        seen.ended = now
        seen.x, seen.y, seen.z = MadosQAMovement()
        seen.fighting = InCombatLockdown()
        fighter.on = false
        L("the match is over at shot " .. shotCount)
        if MODE == "watch" or MODE == "escape" or MODE == "camera" or MODE == "combat" then
            L(("burst from shot %d"):format(shotCount + 1))
            burstNext, burstUntil = now, now + (MODE == "escape" and 25 or 45)
        end
    end
    if not Inside() then return end
    LookAtWinners(seen)
    local state, dark = CenturionPlayOfTheGame("state")
    if WorldStateScoreFrame:IsVisible() and (seen.over or not seen.began) and not seen.scores then seen.scores = now end
    if state == "playing" then
        if not seen.began and Showing() then
            seen.began, seen.scores = now, nil
            seen.play = { CenturionPlayOfTheGame("play") }
            L(("begins %.2f s after the end: star %s, class %s, bot %s, reason %s, value %s, target %s, carried %s"):format(now - seen.ended, tostringall(unpack(seen.play, 1, 7))))
            Check(CenturionPlayOfTheGameSkip:IsVisible() and CenturionPlayOfTheGameLeave:IsVisible(), "both buttons are there from the first moment")
            Check(not UIParent:IsShown(), "the interface is away")
            if MODE == "combat" then
                Check(QA().forced, ("the client would have refused to put it away (in combat as it ended: %s)"):format(tostring(seen.fighting)))
            end
        end
        seen.frames, seen.longest, seen.maxDark = seen.frames + 1, math.max(seen.longest, elapsed), math.max(seen.maxDark, dark)
        if seen.maxDark == 1 and dark < 1 and not seen.picture then
            seen.picture = now
            local q = QA()
            seen.missing, seen.actors, seen.arrived = q.missing, q.actors, q.arrived
            seen.place = { q.sx, q.sy, q.sz }
            L("the picture begins: " .. Describe(q))
        end
        if seen.picture and not seen.over then
            local q = QA()
            if q.here > 0 and dark < 1 then
                local distance = math.sqrt((q.cx - q.sx) ^ 2 + (q.cy - q.sy) ^ 2 + (q.cz - q.sz) ^ 2)
                seen.nearest, seen.farthest, seen.most = math.min(seen.nearest, distance), math.max(seen.farthest, distance), math.max(seen.most, q.here)
                seen.packets, seen.handled = q.packets, q.handled
                if not seen.lineAt or now > seen.lineAt + 1 then
                    seen.lineAt = now
                    L("playing: " .. Describe(q))
                end
            end
            if seen.shown == nil and dark == 0 then
                seen.shown = now
            end
            -- Nobody there can be made a target, by a key or by the name of whoever it is about.
            if MODE == "watch" and not seen.tabbed and now > seen.picture + 1 then
                seen.tabbed = true
                for _, way in ipairs({ "TargetNearestEnemy()", "TargetNearestFriend()", "TargetNearest()", ("TargetUnit(%q)"):format(seen.play[1]) }) do
                    MadosQASecure(way)
                    if UnitExists("target") then seen.target = way .. ": " .. tostring(UnitName("target")) end
                end
            end
            -- As the mouse does with a button held, 20 frames long, then the wheel.
            if MODE == "camera" and now > seen.picture + 1 and q.here > 0 then
                local look = { yaw = math.atan2(q.sy - q.cy, q.sx - q.cx), distance = math.sqrt((q.cx - q.sx) ^ 2 + (q.cy - q.sy) ^ 2 + (q.cz - q.sz) ^ 2), facing = GetPlayerFacing(), own = q.own }
                seen.before, seen.turned = seen.before or look, seen.turned or 0
                if seen.turned < 20 then
                    MadosQAPlayOfTheGame("turn", 20, 0)
                    seen.turned = seen.turned + 1
                    if seen.turned == 20 then CameraZoomOut(5) seen.zoomed = now end
                elseif not seen.after and now > seen.zoomed + 1.2 then
                    seen.after = look
                end
            end
            if not seen.acted and now > seen.picture + 2 then
                seen.acted = now
                if MODE == "escape" then
                    MadosQASecure("ToggleGameMenu()")
                elseif MODE == "leave" then
                    CenturionPlayOfTheGameLeave:Click()
                end
            end
        end
        if seen.acted and MODE == "escape" and not seen.scoresAfter and WorldStateScoreFrame:IsVisible() then
            seen.scoresAfter = now
        end
    elseif seen.began and not seen.over then
        seen.over = now
        L(("over %.2f s after it began: %s"):format(now - seen.began, Describe(QA())))
    end
    local x, y, z = MadosQAMovement()
    if x and seen.x then seen.moved = math.max(seen.moved, math.sqrt((x - seen.x) ^ 2 + (y - seen.y) ^ 2 + (z - seen.z) ^ 2)) end
    if seen.over and now > seen.over and PodiumFollows() then
        if PodiumUp() then seen.podium = true end
        if now < seen.over + 5 and (UIParent:IsShown() or not PodiumUp()) then seen.gap = true end
    end
    local after = MODE ~= "escape" and seen.over and PodiumFollows() and 13 or 5          -- with the podium behind it
    if seen.over and burstUntil > seen.over + after then burstUntil = seen.over + after end
end)

local function JoinArathi()
    local index
    for n = 1, 40 do
        local name = GetBattlegroundInfo(n)
        if not name then break end
        if name:find("Arathi") then index = n end
    end
    if not index then return Quit("Arathi Basin is not in the list") end
    ShowUIPanel(PVPParentFrame)
    PVPParentFrameTab2:Click()
    Sleep(1)
    RequestBattlegroundInstanceInfo(index)
    Sleep(2)
    MadosQASecure("JoinBattlefield(0)")
    Sleep(1)
    HideUIPanel(PVPParentFrame)
end

-- The arena battlemaster's window: the Arena Master's (CENTURION_ArenaMaster.lua), which puts the stock one away, or that one.
local function ArenaWindow() return ArenaFrame:IsShown() or CenturionArenaMaster ~= nil and CenturionArenaMaster:IsShown() end
local function JoinSkirmish()
    if CenturionArenaMaster and CenturionArenaMaster:IsShown() then
        SendAddonMessage("CCGAMEREQ", "ARENAMASTER:JOIN:S:3:0", "WHISPER", UnitName("player"))      -- as its Join button does: 3v3, alone
        CenturionArenaMaster:Hide()
    else
        MadosQASecure("JoinBattlefield(2)")         -- the second practice row: a 3v3 skirmish
        HideUIPanel(ArenaFrame)
    end
end

-- As in victory_podium.lua: the battlemaster opens the arena window by gossip or at once, asked in three ways.
local function JoinArena()
    SetCVar("autointeract", "1")
    SetCVar("softTargetInteract", "3")
    SetCVar("SoftTargetInteractArc", "2")
    SetCVar("SoftTargetInteractRange", "10")
    Sleep(1)
    for _, way in ipairs({ "RunBinding('INTERACTTARGET')", 'TargetUnit("Zeggon Botsnap") InteractUnit("target")', "RunBinding('INTERACTTARGET')" }) do
        MadosQASecure(way)
        Sleep(2)
        if GetGossipOptions() and not ArenaWindow() then
            SelectGossipOption(1)
            Sleep(2)
        end
        if ArenaWindow() then break end
    end
    if not ArenaWindow() then return Quit("the arena window never opened") end
    JoinSkirmish()
end

-- Wherever it ended: nothing of it is left, the interface is as it was. The clip itself is kept until the match is left.
local function Clean(where)
    local q = QA()
    Check(not Showing() and UIParent:IsShown() and q.here == 0 and (q.size == 0 or where ~= "outside"), where .. ": nothing of it is left, the interface is there")
end

-- Replay Play of the Game on the final scoreboard: the same once more, then what was there before.
local function Again()
    local first, podium, button = seen, PodiumUp(), CenturionPlayOfTheGameAgain
    local there = button ~= nil and button:IsVisible()
    Check(there, "Replay Play of the Game is on the scoreboard")
    if not there then return end
    L(("the button: %.0f to %.0f, %.0f to %.0f high; the scoreboard ends at %.0f; its words are %.0f of %.0f wide"):format(button:GetLeft(), button:GetRight(), button:GetBottom(), button:GetTop(),
        WorldStateScoreFrame:GetRight() - 117, button:GetFontString():GetStringWidth(), button:GetWidth()))
    Check(button:GetRight() <= WorldStateScoreFrame:GetRight() - 117 and button:GetFontString():GetStringWidth() < button:GetWidth() - 12, "it is inside the scoreboard, and its words inside it")
    local mode = MODE
    MODE = mode .. " again"
    Forget()
    heard.log, heard.arena = 0, 0
    burstNext, burstUntil = GetTime(), GetTime() + 25
    button:Click()
    Check(Showing() and not UIParent:IsShown() and select(2, CenturionPlayOfTheGame("state")) == 1, "black at once, with the interface away")
    WaitFor(25, function() return seen.over end)
    Check(seen.over and seen.picture, "the play is seen again, to its end")
    if seen.over and seen.picture then
        Check(seen.handled == seen.packets and seen.packets == (first.packets or seen.packets), ("%d of %d packets were played again"):format(seen.handled, seen.packets))
        Check(AllCame())
        Check(seen.missing == first.missing and seen.actors == first.actors, ("the same %d stand-ins as before, %d of them after it began"):format(seen.actors, seen.missing))
        local off = 0
        for axis = 1, 3 do off = math.max(off, math.abs(seen.place[axis] - first.place[axis])) end
        Check(off < 1, ("the star begins where it did (%.2f yd off)"):format(off))
        Check(seen.nearest > 0.5 and seen.farthest < 16, "the camera stayed behind the star")
        Check(heard.log == 0 and heard.arena == 0, ("neither the combat log nor the arena frames heard of it (%d, %d)"):format(heard.log, heard.arena))
    end
    Sleep(5)
    Check(PodiumUp() == podium and UIParent:IsShown() and WorldStateScoreFrame:IsVisible() and button:IsVisible(), "then what was there before: " .. (podium and "the podium beside the scores" or "the scores"))
    Clean("in the match")
    if podium then TheyStand(seen) end
    burstUntil = 0
    Shot("after the second time")
    MODE = mode
end

local function Verdict()
    if MODE == "off" or MODE == "keyoff" then
        local off = MODE == "off"
        Sleep(4)
        Check(not seen.began and not Showing() and CenturionPlayOfTheGame("state") == (off and "off" or "idle"), "nothing plays")
        Check(seen.scores and seen.scores - seen.ended < 1, ("the final scores are there at once (%.2f s)"):format(seen.scores and seen.scores - seen.ended or -1))
        local q = QA()
        Check(q.said == (off and 0 or 1) and q.size == 0, "the realm knows and sent none: " .. Describe(q))
        return
    end
    WaitFor(6, function() return seen.began end)
    if not seen.began then
        L("state " .. Describe(QA()))
        return Check(false, "a play came")
    end
    WaitFor(20, function() return seen.over or not Inside() end)
    if MODE == "late" then
        Check(not seen.picture and seen.over and seen.over - seen.began > 1 and seen.over - seen.began < 2.5, ("only the card (%.2f s)"):format(seen.over and seen.over - seen.began or -1))
        Check(QA().why == "came too late", "because the clip was late: " .. QA().why)
        WaitFor(2, function() return seen.scores end)
        Check(seen.scores and seen.over and seen.scores - seen.over < 0.5, "the final scores follow at once")
        Clean("in the match")
        return Shot("after a card without a play")
    end
    L(("%d frames, longest %.0f ms, %d stand-ins at most, camera %.1f to %.1f yd from the star's feet, the player moved %.1f yd"):format(seen.frames, seen.longest * 1000, seen.most, seen.nearest, seen.farthest, seen.moved))
    Check(seen.picture and seen.picture - seen.began < 5.5, ("the picture was there in time (%.2f s)"):format(seen.picture and seen.picture - seen.began or -1))
    if not seen.picture then return end
    Check(seen.arrived and seen.arrived < 1200, ("the clip was whole %d ms after the card"):format(seen.arrived or -1))
    if MODE == "combat" then Check(refused == 0, ("%d actions were refused, the raid window's aside"):format(refused)) end
    if MODE == "watch" then Check(seen.tabbed and not seen.target, "nobody in it can be targeted " .. tostring(seen.target or "")) end
    if MODE == "camera" then
        local from, to = seen.before, seen.after
        Check(from and to and not from.own and to.own, "the camera led by itself until it was turned")
        if from and to then
            local turned = math.deg((to.yaw - from.yaw + math.pi) % (2 * math.pi) - math.pi)
            Check(turned < -45 and turned > -135, ("the mouse turned it to the right (%.0f degrees)"):format(turned))
            Check(to.distance > from.distance + 2, ("the wheel moved it away (%.1f to %.1f yd; less than 5 where something is in the way)"):format(from.distance, to.distance))
            Check(math.abs(to.facing - from.facing) < 0.01, "the player did not turn along")
        end
    end
    if seen.acted and seen.missing > 0 then L(("%d of %d stand-ins had not come when it was ended early"):format(seen.actors - seen.most, seen.actors)) else Check(AllCame()) end
    Check(seen.nearest > 0.5 and seen.farthest < 16, "the camera stayed behind the star")
    -- The arena frames may: the match is just over, and the real fighters' pets and totems go. The second time nothing does.
    Check(heard.log == 0, ("the combat log did not hear of it (%d; the arena frames %d)"):format(heard.log, heard.arena))
    if MODE == "leave" then
        Check(WaitFor(25, function() return not Inside() end), ("Leave Battleground left the match (%.1f s)"):format(GetTime() - seen.acted))
        Sleep(4)
        Clean("outside")
        return Shot("outside after leaving in the middle")
    end
    Check(seen.over, "it ended")
    if not seen.over then return end
    Check(seen.moved < 0.5, "the player stood still meanwhile")
    if MODE == "escape" then
        Check(seen.scoresAfter and seen.scoresAfter - seen.acted < 0.3, ("Escape: the final scores at once (%.2f s)"):format(seen.scoresAfter and seen.scoresAfter - seen.acted or -1))
        Check(not GameMenuFrame:IsShown(), "Escape: no game menu")
        Check(seen.over - seen.acted < 4, ("Escape: over %.2f s later"):format(seen.over - seen.acted))
        Sleep(4)
        Check(not (PodiumFollows() and seen.podium), "Escape: no podium over the scores")
    else
        local seconds = seen.over - seen.picture
        Check(seconds > 3 and seconds < 14, ("the picture took %.1f s"):format(seconds))
        Check(seen.handled == seen.packets, ("%s of %s packets were played"):format(tostring(seen.handled), tostring(seen.packets)))
        if PodiumFollows() then
            WaitFor(30, function() return seen.scores end)
            Check(seen.podium and not seen.gap, "the podium follows the play, with nothing between them")
            Check(seen.scores, ("then the final scores, %.1f s after the play"):format(seen.scores and seen.scores - seen.over or -1))
        else
            WaitFor(2, function() return seen.scores end)
            Check(seen.scores and seen.scores - seen.over < 0.5, "the final scores follow at once")
        end
    end
    WaitFor(8, function() return burstUntil <= GetTime() end)
    L(("burst ended at shot %d"):format(shotCount))
    Clean("in the match")
    Check(WorldStateScoreFrame:IsVisible() and WorldStateScoreFrameLeaveButton:IsVisible(), "the final scores and their button are up")
    L("the podium is " .. tostring(PodiumUp()))
    if MODE == "watch" and PodiumFollows() then TheyStand(seen) end
    Shot("after it")
    if MODE == "watch" or MODE == "escape" then Again() end
end

local function Match(mode)
    MODE = mode
    Forget()
    heard.log, heard.arena = 0, 0
    SetCVar("playOfTheGame", mode == "off" and "0" or "1")
    pcall(SetCVar, "victoryPodium", (mode == "watch" or mode == "escape" or mode == "camera" or mode == "combat") and "1" or "0")
    MadosQAPlayOfTheGame(mode == "late" and "late" or "in time")
    Sleep(2)
    L("begins: " .. Describe(QA()))
    if mode == "escape" or mode == "cancel" then JoinArena() else JoinArathi() end
    local invited = WaitFor(60, function()
        for queue = 1, MAX_BATTLEFIELD_QUEUES do
            if GetBattlefieldStatus(queue) == "confirm" then
                MadosQASecure(("AcceptBattlefieldPort(%d, 1)"):format(queue))
                return true
            end
        end
    end)
    if not invited then return Quit("never invited") end
    StaticPopup_Hide("CONFIRM_BATTLEFIELD_ENTRY")
    if not WaitFor(30, Inside) then return Quit("never got in") end
    Sleep(4)
    CameraZoomOut(6)
    L(("in %s, %s"):format(tostring((GetInstanceInfo())), tostring(select(2, IsInInstance()))))
    if mode == "combat" then Fight() end
    if mode == "cancel" or mode == "empty" then
        Sleep(18)       -- the realm's console opens the gates within a few seconds
        Check(not seen.ended, "the match was still under way when we left")
        MadosQASecure("LeaveBattlefield()")
        WaitFor(25, function() return not Inside() end)
        L(("the card was up for %d frames on the way out"):format(seen.flash or 0))
    else
        if not WaitFor(200, function() return seen.ended end) then return Quit("the match never ended") end
        Verdict()
        if mode == "combat" then Peace() end
    end
    if Inside() then
        WorldStateScoreFrameLeaveButton:Click()
        WaitFor(25, function() return not Inside() end)
    end
    if Inside() then return Quit("never got out") end
    Sleep(5)
    Clean("outside")
end

local function All()
    L("run starts")         -- the saved log may hold earlier ones too
    for _, mode in ipairs(MATCHES) do Match(mode) end
    MODE = "end"
    SetCVar("playOfTheGame", "1")
    pcall(SetCVar, "victoryPodium", "1")
    local page = CenturionPlayOfTheGameCheck:GetParent()
    while page and not page.name do page = page:GetParent() end     -- an options page has a name, its sections have none
    L("its box is on the page " .. tostring(page and page.name))
    CenturionOptions.Open(page)
    Sleep(1)
    Check(GetCVarDefault("playOfTheGame") == "1" and CenturionPlayOfTheGameCheck:GetChecked(), "its box is on by default")
    Check(CenturionPlayOfTheGameCheck:IsVisible(), "its box is on the page that opened")
    Shot("the options page")
    Quit("done")
end

local due, driver = 0, nil
local pump = CreateFrame("Frame")
function PlayRun()
    driver = coroutine.create(All)
    pump:SetScript("OnUpdate", function()
        if GetTime() < due then return end
        local ok, wait = coroutine.resume(driver)
        if not ok then L("LUA ERROR in the scenario: " .. tostring(wait)) end
        if not ok or coroutine.status(driver) == "dead" then
            pump:SetScript("OnUpdate", nil)
            ForceQuit()
            return
        end
        due = GetTime() + (wait or 0)
    end)
end
MadosSelfTestScenario = {
    { "cvar", "screenshotFormat", "jpeg" }, { "cvar", "screenshotQuality", "9" }, { "cvar", "cameraSmoothStyle", "0" },
    { "wait", 8 }, { "run", "PlayRun()" },
}
