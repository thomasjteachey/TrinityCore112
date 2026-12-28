-- The War for Tanaris' console: run with tanaris_console_drive.sh. While it is being written the console comes from this
-- addon and the built-in one is kept away (WAR_LUA); see make_tanaris_console.sh.
local function Log(text) table.insert(MadosSelfTestLog, "CON " .. text) end
seterrorhandler(function(message) if #MadosSelfTestLog < 400 then Log("LUA ERROR " .. tostring(message) .. " " .. (debugstack and debugstack(2, 4, 0) or "")) end end)
