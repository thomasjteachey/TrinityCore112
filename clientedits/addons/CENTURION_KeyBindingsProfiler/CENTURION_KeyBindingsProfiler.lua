-- author: zimeng

SLASH_KBP1 = '/kbp';

function SlashCmdList.KBP(msg, editbox)
	cmd, args = string.split(" ", msg, 2);
	cmd = string.lower(cmd or "")
	args = string.lower(args or "")
	
	if cmd == "save" and args ~= "" then
		print("Save profile: "..args);
		save_keybindings(args);
	elseif cmd == "restore" and args~="" then
		print("Restore profile: "..args..". binding count: "..restore_keybindings(args));
	elseif cmd == "delete" and args~="" then
		if delete_profile(args) == true then
			print("Profile: "..args.." deleted.")
		else
			print("Failed to delete profile: "..args..".")
		end
	elseif cmd == "list" then
		list_profiles();
	elseif cmd == "show" then
		what_is_my_binds(args);
	elseif cmd == "clear" then
		clear_profiles();
		print("Saved key bindings on this account are cleared.");
	else
		usage();
	end	
end

function what_is_my_binds(profile_name)
	bindingCount = GetNumBindings();
	bindings = {};
	i = 0;
	
	while i < bindingCount do
		command, key1, key2 = GetBinding(i);
		
		binding={};
		
		if command == nil then
			binding["command"] = "_NULL";
		else
			binding["command"] = command;
		end
		
		if key1 == nil then
			binding["key1"] = "_NULL";
		else
			binding["key1"] = key1;
		end
		
		if key2 == nil then
			binding["key2"] = "_NULL";
		else
			binding["key2"] = key2;
		end
		
		if command ~= nil then
			if key1 ~= nil then
				print(i .. " " .. command .. " key1 " ..  key1);
			end
			if key2 ~= nil then
				print(i .. " " .. command .. " key2 " ..  key2);
			end
		end
		
		bindings[i+1] = binding;
		
		i = i+1;
		
	end
end

function save_keybindings(profile_name)
	bindingCount = GetNumBindings();
	bindings = {};
	i = 0;
	
	while i < bindingCount do
		command, key1, key2 = GetBinding(i);
		
		binding={};
		
		if command == nil then
			binding["command"] = "_NULL";
		else
			binding["command"] = command;
		end
		
		if key1 == nil then
			binding["key1"] = "_NULL";
		else
			binding["key1"] = key1;
		end
		
		if key2 == nil then
			binding["key2"] = "_NULL";
		else
			binding["key2"] = key2;
		end
		
		bindings[i+1] = binding;
		
		i = i+1;
	end
	
	saved_keybindings[profile_name] = bindings;
	SaveBindings(1);
end

function restore_keybindings(profile_name)
	bindings = saved_keybindings[profile_name];		
	
	if bindings == nill or bindings == "" then
		bindingCount = 0;
		return bindingCount;
	else
		bindingCount = #bindings;
	end;
	
	i = 1;
	while i <= bindingCount do
		if bindings[i].key1 ~= "_NULL" then
			SetBinding(bindings[i].key1, bindings[i].command);
		end
		
		if bindings[i].key2 ~= "_NULL" then
			SetBinding(bindings[i].key2, bindings[i].command);
		end
		i = i+1;
	end;
	
	SaveBindings(1);
	return bindingCount;
end

function list_profiles()
	print("Key Binding List:");
	for key,value in pairs(saved_keybindings) do 
		print(key);
	end
end

function usage()
	print("Key Binding Profiler 1.0 usage:")
	print("/kbp save <profile name> - Save your current key bindings.")
	print("/kbp restore <profile name> - Restore your key bindings.")
	print("/kbp list - List your key bindings on this account.")
	print("/kbp delete <profile name> - Delete a profile.");
	print("/kbp clear - Clear saved key bindings on this account.")
	print("/kbp - Display this help.")
	
end

function clear_profiles()
	wipe(saved_keybindings)
end

function delete_profile(profile_name)
	if saved_keybindings[profile_name] == nil then
		return false
	else
		saved_keybindings[profile_name] = nil
		return true
	end
end

function init()
	if saved_keybindings == nil then
		saved_keybindings = {}
	end
end

-- ===================================================================
-- Centurion default key bindings
--
-- `centurion` (centurionDefaultKeybinds.lua) is the set every new character
-- starts with; `classic` (blizzardDefaultKeybinds.lua) is Blizzard's.
--
--  * At login, a character whose keys are still Blizzard's defaults gets the
--    Centurion set, saved to the binding set it uses.
--  * The Key Bindings window's "Reset to Default" gives the Centurion set too
--    (unsaved, like the stock reset: Okay keeps it, Cancel puts yours back).
--
-- Matched by command name, never by position: the binding list grows whenever
-- the UI adds a binding (Rift's shop and scoreboard keys did), and the old
-- positional check then ran past the end of the table and threw at login, so
-- new characters kept Blizzard's keys.
-- ===================================================================

local function KeysOf(row)
	local keys = {};
	if ( row.key1 and row.key1 ~= "_NULL" ) then tinsert(keys, row.key1); end
	if ( row.key2 and row.key2 ~= "_NULL" ) then tinsert(keys, row.key2); end
	return keys;
end

local function IsCommand(command)
	return command and command ~= "_NULL" and not string.find(command, "^HEADER_");
end

-- The commands the two sets disagree on. A character whose keys for all of
-- them are exactly Blizzard's has never been set up.
local function DifferingCommands()
	local blizzard = {};
	for _, row in ipairs(classic or {}) do
		if ( IsCommand(row.command) ) then
			blizzard[row.command] = row;
		end
	end
	local list = {};
	for _, row in ipairs(centurion or {}) do
		local other = blizzard[row.command];
		if ( IsCommand(row.command) and other
			and (row.key1 ~= other.key1 or row.key2 ~= other.key2) ) then
			tinsert(list, other);
		end
	end
	return list;
end

local function SameKeys(command, wanted)
	local have = { GetBindingKey(command) };
	if ( #have ~= #wanted ) then
		return false;
	end
	local set = {};
	for _, key in ipairs(have) do set[key] = true; end
	for _, key in ipairs(wanted) do
		if ( not set[key] ) then return false; end
	end
	return true;
end

function CenturionKeybinds_IsBlizzardDefault()
	local list = DifferingCommands();
	if ( #list == 0 ) then
		return false;
	end
	for _, row in ipairs(list) do
		if ( not SameKeys(row.command, KeysOf(row)) ) then
			return false;
		end
	end
	return true;
end

-- Puts the Centurion keys on every command the set names (and takes each of
-- those commands' other keys away). Does not save.
function CenturionKeybinds_Apply()
	for _, row in ipairs(centurion or {}) do
		if ( IsCommand(row.command) ) then
			local key = GetBindingKey(row.command);
			local guard = 0;
			while ( key and guard < 8 ) do
				SetBinding(key);
				key = GetBindingKey(row.command);
				guard = guard + 1;
			end
		end
	end
	local count = 0;
	for _, row in ipairs(centurion or {}) do
		if ( IsCommand(row.command) ) then
			for _, key in ipairs(KeysOf(row)) do
				SetBinding(key, row.command);
				count = count + 1;
			end
		elseif ( row.command and row.command ~= "_NULL" ) then
			-- A key the set parks on a header: that key is meant to do nothing.
			for _, key in ipairs(KeysOf(row)) do
				SetBinding(key);
			end
		end
	end
	return count;
end

local function LoginKeys()
	if ( InCombatLockdown() or not CenturionKeybinds_IsBlizzardDefault() ) then
		return;
	end
	CenturionKeybinds_Apply();
	SaveBindings(GetCurrentBindingSet and GetCurrentBindingSet() or 1);
	DEFAULT_CHAT_FRAME:AddMessage("|cffffd200Centurion:|r your key bindings are set to the Centurion defaults "..
		"(Escape > Key Bindings to change them).");
end

local function HookResetButton()
	if ( not KeyBindingFrameDefaultButton or KeyBindingFrameDefaultButton.centurionHooked ) then
		return;
	end
	KeyBindingFrameDefaultButton.centurionHooked = true;
	KeyBindingFrameDefaultButton:HookScript("OnClick", function()
		CenturionKeybinds_Apply();
		if ( KeyBindingFrame_Update ) then
			KeyBindingFrame_Update();
		end
	end);
end

local frame = CreateFrame("Frame");
frame:RegisterEvent("VARIABLES_LOADED");
frame:RegisterEvent("PLAYER_LOGIN");
frame:RegisterEvent("ADDON_LOADED");
frame:SetScript("OnEvent", function(self, event, arg1)
	if ( event == "VARIABLES_LOADED" ) then
		init();
	elseif ( event == "PLAYER_LOGIN" ) then
		init();
		LoginKeys();
	elseif ( event == "ADDON_LOADED" and arg1 == "Blizzard_BindingUI" ) then
		HookResetButton();
	end
end);
HookResetButton();
