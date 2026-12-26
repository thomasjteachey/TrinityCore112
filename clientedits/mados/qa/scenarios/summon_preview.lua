-- The model shown at the cursor while a ground summon or Wall of Faith is aimed.
-- Run on flat ground, the Shimmering Flats (the character drops a few yards to the salt):
--   -Map 1 -Place '-5650,-3780,-50,0'
-- The exe needs the automation build's PetMoveTo('ahead', yards) (holds the reticle that far in
-- front of the player) and PetMoveTo('aim', spellId) (starts aiming, known spell or not).
-- CenturionDev needs gameobject_template 900030 (Wall of Faith), as live has it.
-- Shots: 01 nothing aimed, 02 Summon Goblin Workshop 25 yd ahead (the workshop, see-through,
-- facing the player, with the green circle), 03 the same from the side after the camera turned,
-- 04 Wall of Faith 12 yd ahead (the wall across the line of sight, no green circle),
-- 05 Wall of Faith 45 yd ahead, out of range (no wall, red mark), 06 aiming stopped (nothing left).
local function Log(text)
    table.insert(MadosSelfTestLog, "PREVIEW " .. text)
end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)

function PreviewState(tag)
    Log(("%s: targeting %s"):format(tag, tostring(SpellIsTargeting())))
end

MadosSelfTestScenario = {
    {"wait", 25}, {"zoom", 30}, {"wait", 4},
    {"shot", "nothing aimed"},
    {"run", "PetMoveTo('ahead', 25) PetMoveTo('aim', 90216)"}, {"wait", 6},
    {"run", "PreviewState('workshop')"}, {"shot", "workshop"},
    {"run", "FlipCameraYaw(70)"}, {"wait", 3}, {"shot", "workshop from the side"},
    {"run", "FlipCameraYaw(-70)"},
    {"run", "PetMoveTo('ahead', 12) PetMoveTo('aim', 81801)"}, {"wait", 6},
    {"run", "PreviewState('wall')"}, {"shot", "wall"},
    {"run", "PetMoveTo('ahead', 45)"}, {"wait", 3},
    {"run", "PreviewState('wall out of range')"}, {"shot", "wall out of range"},
    {"run", "PetMoveTo('aim') PetMoveTo('hover')"}, {"wait", 3},
    {"run", "PreviewState('stopped')"}, {"shot", "stopped"},
    {"quit"},
}
