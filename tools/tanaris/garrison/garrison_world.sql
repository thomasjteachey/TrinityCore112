-- The Goblin Workshop can be boarded: one seat on top of the tower that gives the workshop's bar and cannot turn or steer it
-- (Vehicle.dbc 1000, VehicleSeat.dbc 90000). Run on a world database, with garrison_rows.py's rows in the realm's and the client's tables.
UPDATE creature_template SET VehicleId = 1000, subname = '' WHERE entry = 900116;
DELETE FROM creature_template_spell WHERE CreatureID = 900116;
INSERT INTO creature_template_spell (CreatureID, `Index`, Spell) VALUES (900116, 0, 95520), (900116, 1, 95521), (900116, 2, 95522);
DELETE FROM spell_script_names WHERE spell_id IN (95520, 95521, 95522);
INSERT INTO spell_script_names (spell_id, ScriptName) VALUES (95520, 'spell_rts_hire'), (95521, 'spell_rts_hire'), (95522, 'spell_rts_hire');
-- Out of it one lands before the gate.
DELETE FROM vehicle_seat_addon WHERE SeatEntry = 90000;
INSERT INTO vehicle_seat_addon (SeatEntry, SeatOrientation, ExitParamX, ExitParamY, ExitParamZ, ExitParamO, ExitParamValue) VALUES (90000, 0.1470, 21.8570, -7.2697, 1, 0.0449, 1);
