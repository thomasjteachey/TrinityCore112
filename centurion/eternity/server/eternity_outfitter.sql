-- One shared spawn beside Chromie at the Gurubashi arrival point. This entry
-- is inside the tournament interaction allowlist. No hub unlock is required.
START TRANSACTION;
SELECT IF(DATABASE()='eternityworld', 1, (SELECT 1 UNION SELECT 2)) AS eternity_only;
INSERT INTO creature_template
    (entry,modelid1,name,subname,minlevel,maxlevel,faction,npcflag,unit_flags,unit_class,type,ScriptName)
VALUES (920215,9741,'Bram Ironfit','PvP Outfitter',60,60,35,1,512,1,7,'npc_ety_outfitter');
INSERT INTO creature
    (guid,id,map,spawnMask,phaseMask,position_x,position_y,position_z,orientation,spawntimesecs,curhealth)
VALUES (920215,920215,0,1,196608,-13236.2,216.8,31.55,4.55,300,4497);
COMMIT;
