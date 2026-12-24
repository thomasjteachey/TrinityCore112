-- Pet Move To order, on the hunter with a pet. Run with
--   -Character Madoshunt -Place '1768.9,343.5,-62.3,0' -Sql scenarios\pet_move_to_setup.sql
-- (Undercity War Quarter, open floor), then run scenarios\pet_move_to_cleanup.sql through
-- ~/wq.sh so Madoshunt has no pet in the other scenarios.
-- The setup gives Madoshunt a spider whose saved bar still has Stay in slot 3, so the run
-- also covers the old-bar conversion. PetMoveTo with an argument is the QA build's secure
-- form: true starts the reticle, 'cancel' drops it, 'hover', x, y, z holds it on a spot (the
-- client reads the real mouse, which a test must not move), x, y, z also clicks that spot.
-- "CHECK ok/FAIL" lines in MadosSelfTestLog are the verdict.
local SPOT = "1781.0, 344.5, -62.2" -- 12 yd from the hunter
local FAR = "1930.0, 343.5, -62.3"  -- past the 100 yd range
local NEAR = "1774.5, 343.5, -62.3" -- where the reticle is held for its screenshot

local function Log(text)
    table.insert(MadosSelfTestLog, "MOVETO " .. text)
end

function MoveToCheck(what, got, want)
    Log(("CHECK %s %s: got %s, want %s"):format(got == want and "ok" or "FAIL", what, tostring(got), tostring(want)))
end

local listener = CreateFrame("Frame")
listener:RegisterEvent("UI_ERROR_MESSAGE")
listener:SetScript("OnEvent", function(_, _, message)
    Log("error text: " .. tostring(message))
end)

function MoveToBar(tag)
    local parts = {}
    for slot = 1, 3 do
        local name, _, texture, isToken, isActive = GetPetActionInfo(slot)
        parts[#parts + 1] = ("%d %s%s, text %s, icon %s"):format(slot, tostring(name), isActive and " (lit)" or "",
            tostring(isToken and _G[name]), tostring(isToken and _G[texture]))
    end
    Log(tag .. ": " .. table.concat(parts, "; "))
end

function MoveToName(slot)
    return (GetPetActionInfo(slot))
end

function MoveToLit(slot)
    local _, _, _, _, isActive = GetPetActionInfo(slot)
    return isActive and 1 or 0
end

-- 1 while the pet is within 9.9 yd of the hunter
function MoveToNear()
    return CheckInteractDistance("pet", 3) and 1 or 0
end

function MoveToTargeting()
    return SpellIsTargeting() and 1 or 0
end

MadosSelfTestScenario = {
    {"wait", 14},
    {"run", "MoveToCheck('has a pet', UnitExists('pet') and 1 or 0, 1)"},
    {"run", "MoveToBar('login')"},
    {"run", "MoveToCheck('slot 1', MoveToName(1), 'PET_ACTION_ATTACK')"},
    {"run", "MoveToCheck('slot 2', MoveToName(2), 'PET_ACTION_FOLLOW')"},
    {"run", "MoveToCheck('slot 3', MoveToName(3), 'PET_ACTION_MOVE_TO')"},
    {"run", "MoveToCheck('button text', PET_ACTION_MOVE_TO, 'Move To')"},
    {"run", "MoveToCheck('button icon', PET_MOVE_TO_TEXTURE, 'Interface\\\\Icons\\\\Ability_Hunter_GoForTheThroat')"},
    {"run", "MoveToCheck('binding names', tostring(BINDING_NAME_CENTURIONPET_MOVETO) .. '/' .. tostring(BINDING_NAME_CENTURIONPET_STAY), 'Pet Move To/Pet Stay')"},
    {"run", "MoveToCheck('slash command', type(SlashCmdList['PET_MOVE_TO']), 'function')"},
    {"run", "MoveToCheck('Follow lit at login', MoveToLit(2), 1)"},
    {"run", "MoveToCheck('Move To not lit at login', MoveToLit(3), 0)"},
    {"run", "MoveToCheck('pet beside the hunter', MoveToNear(), 1)"},
    {"shot", "pet bar: Attack, Follow, Move To"},

    -- the reticle starts and can be dropped
    {"run", "PetMoveTo(true)"}, {"wait", 1},
    {"run", "MoveToCheck('reticle up', MoveToTargeting(), 1)"},
    {"run", "PetMoveTo('hover', " .. NEAR .. ")"}, {"wait", 1},
    {"shot", "Move To reticle on the floor ahead"},
    {"run", "PetMoveTo('hover')"},
    {"run", "PetMoveTo('cancel')"}, {"wait", 1},
    {"run", "MoveToCheck('reticle dropped', MoveToTargeting(), 0)"},
    {"run", "MoveToCheck('still following after a cancel', MoveToLit(2), 1)"},

    -- a click past 100 yd is refused and keeps the reticle
    {"run", "PetMoveTo(" .. FAR .. ")"}, {"wait", 2},
    {"run", "MoveToCheck('reticle kept after a far click', MoveToTargeting(), 1)"},
    {"run", "MoveToCheck('no order after a far click', MoveToLit(3), 0)"},
    {"run", "PetMoveTo('cancel')"}, {"wait", 1},

    -- the real order
    {"run", "PetMoveTo(" .. SPOT .. ")"}, {"wait", 1},
    {"run", "MoveToCheck('reticle gone after the click', MoveToTargeting(), 0)"},
    {"wait", 7},
    {"run", "MoveToBar('after the order')"},
    {"run", "MoveToCheck('Move To lit', MoveToLit(3), 1)"},
    {"run", "MoveToCheck('Follow not lit', MoveToLit(2), 0)"},
    {"run", "MoveToCheck('pet walked off', MoveToNear(), 0)"},
    {"shot", "pet at the spot, Move To lit"},
    {"wait", 6},
    {"run", "MoveToCheck('pet stays at the spot', MoveToNear(), 0)"},
    {"quit"},
}
