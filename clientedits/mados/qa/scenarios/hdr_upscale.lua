-- The 16-bit float world through the upscalers (client: hdHDRWorld with hdFSR and hdDLSS), and HDR next to frame
-- generation.   run_qa.ps1 -Exe <QA exe> -Scenario scenarios\hdr_upscale.lua -Map 1 -Place '1572,-4395,16,0.4'
-- Shots: for FSR, then DLSS: 8-bit world, float world, float world with the HDR picture; then frame generation with HDR
-- asked for (the log's status line says HDR waits). FSR and DLSS only run with hdFSRTest 2. Look for the same picture in each row, and for no flicker or halos.
local function Log(text) table.insert(MadosSelfTestLog, ("%.2f HDR %s"):format(GetTime(), text)) end
seterrorhandler(function(message) Log("LUA ERROR " .. tostring(message)) end)
function HdrSay(text) SendChatMessage(text, "SAY") end
function HdrStatus(what) Log(what .. ": " .. (GetHDRStatus()) .. " / " .. tostring(GetCVar("hdFSRInfo")) .. " / " .. tostring(GetCVar("hdDLSSInfo"))) end
local steps = { {"wait", 1}, {"cvar", "hdHDR", "0"}, {"cvar", "maxFPS", "0"}, {"cvar", "hdFSR", "1"}, {"cvar", "hdFSRTest", "2"}, {"run", "SetView(2) HdrSay('.cast 31884 triggered')"}, {"wait", 5} }
local function Add(...) for i = 1, select("#", ...) do steps[#steps + 1] = (select(i, ...)) end end
for _, way in ipairs({ "FSR", "DLSS" }) do
    Add({"cvar", "hdDLSS", way == "DLSS" and "1" or "0"}, {"run", "HdrSay('.cast 31884 triggered')"}, {"cvar", "hdHDRWorld", "0"}, {"wait", 4}, {"shot", way .. " 8-bit"}, {"cvar", "hdHDRWorld", "1"}, {"wait", 3}, {"shot", way .. " float"},
        {"cvar", "hdHDR", "2"}, {"wait", 4}, {"run", "HdrStatus('" .. way .. "')"}, {"shot", way .. " HDR"}, {"cvar", "hdHDR", "0"}, {"wait", 1})
end
Add({"cvar", "hdDLSS", "0"}, {"cvar", "hdHDR", "2"}, {"cvar", "hdFSRFrameGeneration", "1"}, {"wait", 5}, {"run", "HdrStatus('frame generation')"}, {"shot", "frame generation"},
    {"cvar", "hdFSRFrameGeneration", "0"}, {"wait", 4}, {"run", "HdrStatus('without it')"}, {"shot", "without it"}, {"cvar", "hdFSRTest", "0"}, {"cvar", "hdFSR", "0"}, {"cvar", "hdHDR", "1"}, {"quit"})
MadosSelfTestScenario = steps
