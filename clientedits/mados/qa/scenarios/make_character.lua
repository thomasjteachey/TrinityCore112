-- First run of a test character: the client makes it, this logs what it got and quits.
-- Afterwards -Place can move it (the row exists and the character is offline).
MadosSelfTestScenario = {
    {"wait", 12},
    {"run", "table.insert(MadosSelfTestLog, ('made: %s level %s %s, Auto Shot %s, ranged %s, ammo %s'):format(UnitName('player'), UnitLevel('player'), select(2, UnitClass('player')), tostring(IsSpellKnown(75)), tostring(GetInventoryItemLink('player', 18)), tostring(GetInventoryItemCount('player', 0))))"},
    {"shot", "new character"},
    {"quit"},
}
