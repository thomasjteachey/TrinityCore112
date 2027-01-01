//
// Arena Replay V15 replacement for the old BGReplay.cpp.
//
// Main changes:
// - Recording captures initial WAIT_JOIN visual packets so players actually exist in playback.
// - Replay playback is driven from PlayerScript::OnUpdate so it follows the actual viewer object after zoning; pre-start visual packets play immediately at replay time 0.
// - Playback never calls SkipStartDelay() before the replay map exists, avoiding the EndNow()/scoreboard/zone-out race.
// - Playback no longer calls EndNow()/LeaveBattleground() at EOF; it leaves you in the replay instance so the final frame stays visible.
// - Playback is driven by PlayerScript::OnUpdate and a monotonic playback clock, not OnBattlegroundUpdate.
// - Playback waits until the viewer is actually inside the replay battleground/map before sending frames, but it no longer blocks playback if countdown skipping fails.
// - Playback sends all due frames each tick, with a safety cap.
// - Compressed update-object replay now rewrites the uncompressed-size header after GUID replacement.
// - Replay startup force-opens arena doors and sets replay BG to IN_PROGRESS instead of waiting through prep.
// - Replay blobs written by this file contain a V2 header with participants.
// - During playback, original arena player GUIDs are rewritten to fake player GUIDs so the viewer can watch their own replays.
// - Playback rewrites update-object packets structurally instead of doing unsafe global byte replacement.
// - Fake player name-query responses are sent before playback starts.
//
// Install:
//   Replace your existing BGReplay.cpp with this file.
//   Keep your existing AddBGReplayScripts() loader entry.
//   Rebuild worldserver.
//
// Notes:
// - Existing V1 replay blobs still load, but they do not have participant metadata, so fake-GUID rewriting is only available
//   for new replays recorded after this file is installed.
// - GUID rewriting is byte-pattern based. It handles raw uint64 GUIDs, packed GUIDs, and compressed update-object payloads.
//   If you find an opcode that still references an original GUID, add a targeted parser later.
//

#include "ArenaTeamMgr.h"
#include "Base32.h"
#include "custom_arena_film.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "GameEventMgr.h"
#include "GameTime.h"
#include "Group.h"
#include "Miscellaneous/AddonRequestRoutes.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "Util.h"
#include "Log.h"
#include "Miscellaneous/AllStar.h"
#include "Miscellaneous/BorrowedActionBars.h"
#include "MoveSplineFlag.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Player.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "ScriptMgr.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Timer.h"
#include "UpdateFields.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldStatePackets.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstring>
#include <deque>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <ctime>
#include <cctype>
#include <zlib.h>
#include <DBCStores.h>

namespace
{
    // Replay V113: rewrite spell interrupt/channel packets and force yellow faction on non-green replay actors.
    // Replay V112: restore v108 baseline, add real periodic channel-clear packets and actor visibility probes.
    // Replay V108: filter owner/private update fields from replay actor VALUES blocks, including low-only VALUES blocks.
    // Replay V105: skip/dump deterministic bad converted update-object packet.
    // Replay V104: convert compressed update-object replay packets to uncompressed update-object packets.
    // Replay V103: timestamped probe with pause/step replay packet isolation.
    // Replay V102: v99 plus timestamped replay probe and in-log command markers.
    // Replay V99: rewrite all raw replay actor GUIDs in SMSG_MONSTER_MOVE.
    // Replay V90: fix leaked original actor target GUIDs and remove repeated original destroy cleanup.
    // Replay V87: Replay restart handled through ServerScript packet receive.
    constexpr uint32 ARENA_REPLAY_V2_MAGIC = 0x32565241; // "ARV2" little-endian
    constexpr uint32 ARENA_REPLAY_V2_VERSION = 2;
    // V3 = V2 + a squad per actor + the roster, action bar and cooldown
    // timelines after the packets. Both still load.
    constexpr uint32 ARENA_REPLAY_V3_VERSION = 3;
    constexpr uint32 ARENA_REPLAY_PARTICIPANT_SCAN_MS = 250;
    // A cooldown end that moved less than this between two scans is the same
    // cooldown seen again, not a new one.
    constexpr uint32 ARENA_REPLAY_COOLDOWN_SLACK_MS = 600;
    constexpr uint32 ARENA_REPLAY_FAKE_GUID_BASE = 0xF0000000u;
    constexpr uint32 ARENA_REPLAY_SEND_CAP_PER_UPDATE = 800;
    constexpr uint32 ARENA_REPLAY_LOAD_GRACE_MS = 15000;
    constexpr uint32 ARENA_REPLAY_START_DELAY_MS = 500;
    constexpr uint32 ARENA_REPLAY_PRELOAD_MS = 500;
    constexpr uint32 ARENA_REPLAY_DEDUPE_WINDOW_MS = 20;

    std::vector<Opcodes> const WatchList =
    {
        SMSG_BATTLEGROUND_PLAYER_JOINED,
        SMSG_BATTLEGROUND_PLAYER_LEFT,
        SMSG_NOTIFICATION,
        SMSG_AURA_UPDATE,
        SMSG_WORLD_STATE_UI_TIMER_UPDATE,
        SMSG_UPDATE_WORLD_STATE,                // the readout's counters (alive, lives, squads)
        // What a participant's observers are told about their movement besides
        // the plain MSG_MOVE_* above - speed changes (snares, sprints), roots,
        // blinks, knockbacks, swimming, slow fall. Without them the replay
        // moved everyone but the recorders at their old speed between
        // heartbeats and snapped them back on the next one.
        MSG_MOVE_SET_RUN_SPEED,
        MSG_MOVE_SET_RUN_BACK_SPEED,
        MSG_MOVE_SET_WALK_SPEED,
        MSG_MOVE_SET_SWIM_SPEED,
        MSG_MOVE_SET_SWIM_BACK_SPEED,
        MSG_MOVE_SET_TURN_RATE,
        MSG_MOVE_TELEPORT,
        MSG_MOVE_KNOCK_BACK,
        MSG_MOVE_ROOT,
        MSG_MOVE_UNROOT,
        MSG_MOVE_START_SWIM,
        MSG_MOVE_STOP_SWIM,
        MSG_MOVE_SET_PITCH,
        MSG_MOVE_START_PITCH_UP,
        MSG_MOVE_START_PITCH_DOWN,
        MSG_MOVE_STOP_PITCH,
        MSG_MOVE_SET_RUN_MODE,
        MSG_MOVE_SET_WALK_MODE,
        MSG_MOVE_FEATHER_FALL,
        MSG_MOVE_WATER_WALK,
        MSG_MOVE_HOVER,
        SMSG_SPLINE_SET_RUN_SPEED,
        SMSG_SPLINE_SET_RUN_BACK_SPEED,
        SMSG_SPLINE_SET_WALK_SPEED,
        SMSG_SPLINE_SET_SWIM_SPEED,
        SMSG_SPLINE_SET_SWIM_BACK_SPEED,
        SMSG_SPLINE_SET_TURN_RATE,
        SMSG_SPLINE_MOVE_ROOT,
        SMSG_SPLINE_MOVE_UNROOT,
        SMSG_SPLINE_MOVE_FEATHER_FALL,
        SMSG_SPLINE_MOVE_NORMAL_FALL,
        SMSG_SPLINE_MOVE_WATER_WALK,
        SMSG_SPLINE_MOVE_LAND_WALK,
        SMSG_SPLINE_MOVE_SET_HOVER,
        SMSG_SPLINE_MOVE_UNSET_HOVER,
        SMSG_SPLINE_MOVE_START_SWIM,
        SMSG_SPLINE_MOVE_STOP_SWIM,
        SMSG_SPLINE_MOVE_SET_RUN_MODE,
        SMSG_SPLINE_MOVE_SET_WALK_MODE,
        SMSG_FORCE_RUN_BACK_SPEED_CHANGE,
        SMSG_COMPRESSED_UPDATE_OBJECT,
        SMSG_AURA_UPDATE_ALL,
        SMSG_NAME_QUERY_RESPONSE,
        SMSG_DESTROY_OBJECT,
        MSG_MOVE_START_FORWARD,
        MSG_MOVE_SET_FACING,
        MSG_MOVE_HEARTBEAT,
        MSG_MOVE_JUMP,
        SMSG_MONSTER_MOVE,
        MSG_MOVE_FALL_LAND,
        SMSG_PERIODICAURALOG,
        SMSG_ARENA_UNIT_DESTROYED,
        MSG_MOVE_START_STRAFE_RIGHT,
        MSG_MOVE_STOP_STRAFE,
        MSG_MOVE_START_STRAFE_LEFT,
        MSG_MOVE_STOP,
        MSG_MOVE_START_BACKWARD,
        MSG_MOVE_START_TURN_LEFT,
        MSG_MOVE_STOP_TURN,
        MSG_MOVE_START_TURN_RIGHT,
        SMSG_SPELL_START,
        SMSG_SPELL_GO,
  SMSG_SPELL_FAILURE,
  SMSG_SPELL_FAILED_OTHER,
  MSG_CHANNEL_START,
  MSG_CHANNEL_UPDATE,
        SMSG_FORCE_RUN_SPEED_CHANGE,
        SMSG_ATTACK_START,
        SMSG_POWER_UPDATE,
        SMSG_ATTACKERSTATEUPDATE,
        SMSG_SPELLDAMAGESHIELD,
        SMSG_SPELLHEALLOG,
        SMSG_SPELLENERGIZELOG,
        SMSG_SPELLNONMELEEDAMAGELOG,
        SMSG_ATTACK_STOP,
        SMSG_SPELLLOGEXECUTE,
        SMSG_EMOTE,
        SMSG_SPELL_DELAYED,
        SMSG_AI_REACTION,
        SMSG_PET_NAME_QUERY_RESPONSE,
        SMSG_CANCEL_AUTO_REPEAT,
        SMSG_UPDATE_OBJECT,
        SMSG_FORCE_FLIGHT_SPEED_CHANGE,
        SMSG_GAMEOBJECT_QUERY_RESPONSE,
        SMSG_FORCE_SWIM_SPEED_CHANGE,
        SMSG_GAMEOBJECT_DESPAWN_ANIM,
        SMSG_CANCEL_COMBAT
    };

    struct PacketRecord
    {
        uint32 TimestampMs = 0;
        WorldPacket Packet;
    };

    struct ReplayActor
    {
        ObjectGuid OriginalGuid;
        ObjectGuid FakeGuid;
        std::string Name;
        uint8 Race = 0;
        uint8 Class = 0;
        uint8 Gender = 0;
        uint32 Team = 0;
        uint8 Squad = BATTLEGROUND_NO_SQUAD;    // V3: Four Corners squad, else none
    };

    // V3: who a participant is, from a timestamp on. Buffle Shuffle moves
    // people between teams every round and All-Star turns them into another
    // character on every death, so the roster the replay starts with goes
    // stale; playback applies these as the clock passes them.
    struct ReplayRosterEvent
    {
        uint32 TimestampMs = 0;
        uint64 Guid = 0;                        // original guid
        uint32 Team = 0;
        uint8 Squad = BATTLEGROUND_NO_SQUAD;
        uint8 Race = 0;
        uint8 Class = 0;
        uint8 Gender = 0;
        std::string Name;
    };

    // V3: a participant's action bars (the spectate view shows them). A macro
    // button carries what the macro shows, since the viewer has none of the
    // player's macros.
    struct ReplayBarButton
    {
        uint8 Slot = 0;
        uint32 Packed = 0;                      // ACTION_BUTTON_ACTION | type << 24
        std::string MacroName;
        std::string MacroIcon;
        uint32 MacroSpell = 0;
    };

    struct ReplayBarSnapshot
    {
        uint32 TimestampMs = 0;
        uint64 Guid = 0;
        std::vector<ReplayBarButton> Buttons;
    };

    // V3: a cooldown on one of a participant's buttons, read from the server's
    // spell history (the cooldown packets only ever reach the caster).
    enum ReplayCooldownKind : uint8
    {
        REPLAY_COOLDOWN_SPELL = 0,
        REPLAY_COOLDOWN_ITEM  = 1,
    };

    struct ReplayCooldownEvent
    {
        uint32 TimestampMs = 0;
        uint64 Guid = 0;
        uint8 Kind = REPLAY_COOLDOWN_SPELL;
        uint32 Id = 0;                          // spell or item entry
        uint32 RemainingMs = 0;                 // 0: the cooldown was cleared early
    };

    struct MatchRecord
    {
        BattlegroundTypeId TypeId = BATTLEGROUND_TYPE_NONE;
        uint8 ArenaTypeId = 0;
        uint32 MapId = 0;
        uint32 RecordStartMs = 0;
        uint32 InProgressStartMs = 0;
        uint32 PreStartPacketCount = 0;
        uint32 FormatVersion = ARENA_REPLAY_V3_VERSION;   // as loaded; 1 = the headerless blobs
        std::vector<ReplayActor> Actors;
        std::vector<PacketRecord> Packets;
        std::vector<ReplayRosterEvent> RosterEvents;
        std::vector<ReplayBarSnapshot> BarSnapshots;
        std::vector<ReplayCooldownEvent> CooldownEvents;

        // From the saved row, not the blob: the scoreboard's team names and
        // which side won (winnerPlayerGuids).
        std::string WinnerTeamName;
        std::string LoserTeamName;
        std::unordered_set<uint64> WinnerGuids;

        // Not serialized. Recording-only state.
        //
        // Sticky because transient arena-fill clones can be removed before the
        // battleground-end callback. Once a bot has occupied the arena, that
        // match must never become a saved replay even if the final roster is all
        // human by the time SaveReplay runs.
        bool ContainsBotParticipant = false;
        // The bots among the actors (ArenaReplay.RecordBotMatches). Their guids
        // are left out of the saved player lists: a bot copy's guid comes from
        // the player generator and may later belong to a real character.
        std::unordered_set<uint64> BotActorGuids;
        // The match recorded (Battleground::GetMatchSerial). Records are kept by
        // instance id, which is handed out again once a map is gone; a match
        // that never reached OnBattlegroundEnd (everyone left, bots kept it
        // going) left its record behind, and the next arena on that id added
        // to it - four arenas in one replay, a 3v3 listing 33 players.
        uint64 MatchSerial = 0;
        // Bots gone before the end (a person took the seat a bot held while
        // the gates were shut): in the replay, not in its list of who played.
        std::unordered_set<uint64> UnlistedActorGuids;

        // Used only while recording to collapse duplicate cross-team broadcasts.
        std::unordered_map<uint64, uint32> RecentPacketHashTimes;

        // Recording-only: the last roster/bar/cooldown state each participant
        // was recorded with (ScanRecordingParticipants).
        uint32 LastScanMs = 0;
        bool WorldStatesSnapshotted = false;   // the arena's world states, recorded as the gates opened
        std::unordered_map<uint64, ReplayRosterEvent> LastRoster;
        std::unordered_map<uint64, uint64> LastBarHash;
        std::unordered_map<uint64, std::vector<ReplayBarButton>> LastBars;
        std::unordered_map<uint64, std::unordered_map<uint64, uint32>> CooldownEnds;   // guid -> kind<<32|id -> end (getMSTime)
    };

    struct PlaybackState
    {
        MatchRecord Match;
        uint32 ViewerLowGuid = 0;
        uint32 BgInstanceId = 0;
        uint32 CreatedMs = 0;
        uint32 PlaybackStartMs = 0;
        size_t Cursor = 0;
        bool PlaybackClockStarted = false;
        bool SentInitialNameResponses = false;
        bool SentReplayASInitial = false;
        bool Finished = false;
        uint32 LastOriginalActorDestroyMs = 0;
        uint32 LastNameColorUpdateMs = 0;
        uint32 NameColorUpdateBursts = 0;
        uint32 LastChannelClearMs = 0;
        uint32 ChannelClearBursts = 0;

        // Participants the recording shows released (a ghost) and not back yet,
        // by original guid. The viewer keeps their body where it fell.
        std::unordered_set<uint64> ReleasedActors;

        // V103 diagnostic controls. These are activated by chat markers like .replaymark / .replaystep.
        bool ProbePaused = false;
        uint32 ProbeStepBudget = 0;

        // V3 timelines. Roster events change Match.Actors as they play, so a
        // restart puts the actors back the way the replay began.
        std::vector<ReplayActor> InitialActors;
        size_t RosterCursor = 0;
        size_t BarCursor = 0;
        size_t CooldownCursor = 0;

        // What the addon was last told per fake actor guid, so the frames are
        // only sent a power type, class or form when it changes.
        std::unordered_map<uint64, uint32> SentPowerType;
        std::unordered_map<uint64, uint32> SentClass;
        std::unordered_map<uint64, uint32> SentForm;

        // Spectating (CenturionReplaySpectate.lua asks, ASSUN SPECTATE): the
        // viewer's own default action bars show the spectated player's buttons.
        // Their latest bar set and button cooldowns as playback stands, per
        // original guid, so a spectate can start at any point of the replay.
        std::unordered_map<uint64, size_t> LatestBars;                                     // -> Match.BarSnapshots index
        std::unordered_map<uint64, std::unordered_map<uint64, uint32>> ActorCooldownEnds; // -> kind<<32|id -> end (getMSTime)
        uint64 SpectatedOriginal = 0;
        std::unordered_set<uint32> SpectateLearned;     // spells the viewer's client was taught for it
        std::unordered_set<uint32> SpectateCooldowns;   // spells the viewer's client was given a cooldown on

        // Where each participant last was, by original guid, from the replayed
        // create blocks and movement: a spectate ended by moving puts the
        // viewer there.
        std::unordered_map<uint64, Position> ActorPositions;

        // The world-state readout. A replay saved with its world states plays
        // them; an older one gets the alive counts rebuilt from the actors'
        // health (by original guid), sent when they change.
        bool HasRecordedWorldStates = false;
        std::unordered_map<uint64, bool> ActorAlive;
        std::unordered_map<uint32, uint32> SentWorldStates;

        // The scoreboard as playback stands, tallied from the replayed combat
        // log the way the arena scores (Unit::DealDamage / DealHeal): damage
        // dealt and healing that landed, a pet's for its owner, and the
        // killing blow to whoever hit the dying player last. By original guid.
        struct ScoreLine
        {
            uint32 KillingBlows = 0;
            uint32 DamageDone = 0;
            uint32 HealingDone = 0;
        };
        std::unordered_map<uint64, ScoreLine> Scores;
        std::unordered_map<uint64, uint64> LastDamager;   // victim -> attacker
        std::unordered_map<uint64, uint64> PetOwners;     // pet guid as replayed -> owner

        // Spectating: the viewer's client is told it is in the watched
        // player's party (SMSG_GROUP_LIST of their teammates' fake guids), so
        // the default party frames show them. What was last sent, to resend
        // only when a round or a life changes it.
        bool PartyShown = false;
        uint32 PartyCounter = 0;
        std::vector<uint64> PartySent;

        // Spectating hides the viewer's own model (the spectator goblin): the
        // display it had, put back when spectating stops. 0: not hidden.
        uint32 HiddenFromDisplay = 0;

        // Buffle Shuffle's rounds won, for the scoreboard (RWN lines), counted
        // the way Arena::EndShuffleRound counts them: a side wiped out, every
        // member of the other side wins the round. A round is over once
        // decided, until the next deal (or everyone standing again). Sent only
        // once teams have been re-dealt mid-replay - a shuffle; the saved
        // replay does not say so otherwise.
        std::unordered_map<uint64, uint32> RoundWins;        // original guid
        std::unordered_map<uint64, uint32> SentRoundWins;
        bool RoundDecided = false;
        bool RoundRedealt = false;
        bool SawRedeal = false;
    };

    // Real arena records by BG instance id. Packets are recorded from every map
    // thread that sends to an arena participant, and the participant scan runs
    // on the world thread, so every access holds RecordsLock. Recursive: saving
    // a replay tells the players, and that chat packet comes back through
    // OnPacketSend on the same thread.
    std::unordered_map<uint32, MatchRecord> Records;
    std::recursive_mutex RecordsLock;

    // Active playback states by viewer low guid.
    std::unordered_map<uint32, PlaybackState> ActiveReplays;

    // Spectate requests from the viewer's addon (ASSUN SPECTATE), which arrive
    // on the network thread; the viewer's map thread acts on them in
    // UpdatePlaybackForViewer. Viewer low guid -> fake actor guid, 0 = stop,
    // SPECTATE_REQUEST_LAND = stop because the viewer moved: they land where
    // the spectated player stands.
    std::mutex SpectateRequestLock;
    std::unordered_map<uint32, uint64> SpectateRequests;
    constexpr uint64 SPECTATE_REQUEST_LAND = 1;   // never a fake guid (those start at 0xF0000000)

    // Viewers whose client asked for the scoreboard (MSG_PVP_LOG_DATA, which the
    // arena itself never answers mid-match), under SpectateRequestLock.
    std::unordered_set<uint32> ScoreRequests;


    uint64 ReplayUnixMilliseconds()
    {
        using namespace std::chrono;
        return uint64(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
    }

    std::string ReplayWallClockString()
    {
        using namespace std::chrono;

        system_clock::time_point now = system_clock::now();
        std::time_t nowTime = system_clock::to_time_t(now);
        std::tm tm{};
        localtime_r(&nowTime, &tm);

        uint64 ms = uint64(duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000u);

        std::ostringstream ss;
        ss << std::put_time(&tm, "%Y-%m-%d_%H:%M:%S")
           << "." << std::setw(3) << std::setfill('0') << ms;
        return ss.str();
    }

    std::string ReplaySanitizeLogText(std::string text)
    {
        for (char& c : text)
        {
            if (c == '\r' || c == '\n' || c == '\t')
                c = ' ';
        }

        if (text.size() > 160)
            text.resize(160);

        return text;
    }

    void LogReplayManualMarker(Player* player, char const* source, std::string const& text)
    {
        if (!player)
            return;

        uint32 viewerLowGuid = player->GetGUID().GetCounter();
        auto activeItr = ActiveReplays.find(viewerLowGuid);
        ObjectGuid selected = player->GetTarget();
        uint32 nowMs = getMSTime();

        if (activeItr == ActiveReplays.end())
        {
            TC_LOG_ERROR("arena.replay",
                "REPLAY_MARK wall={} unixMs={} source={} viewer={} active=0 map={} pos=({:.3f},{:.3f},{:.3f}) selectedRaw={} selectedLow={} text='{}'",
                ReplayWallClockString(), ReplayUnixMilliseconds(), source ? source : "unknown", viewerLowGuid,
                player->GetMapId(), player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
                selected.GetRawValue(), selected.GetCounter(), ReplaySanitizeLogText(text));
            return;
        }

        PlaybackState const& state = activeItr->second;
        uint32 elapsedMs = state.PlaybackClockStarted && nowMs >= state.PlaybackStartMs ? nowMs - state.PlaybackStartMs : 0;

        uint32 nextFrameTs = 0;
        uint32 nextOpcode = 0;
        uint32 nextSize = 0;
        if (state.Cursor < state.Match.Packets.size())
        {
            PacketRecord const& next = state.Match.Packets[state.Cursor];
            nextFrameTs = next.TimestampMs;
            nextOpcode = next.Packet.GetOpcode();
            nextSize = uint32(next.Packet.size());
        }

        TC_LOG_ERROR("arena.replay",
            "REPLAY_MARK wall={} unixMs={} source={} viewer={} active=1 bg={} map={} pos=({:.3f},{:.3f},{:.3f}) selectedRaw={} selectedLow={} cursor={} total={} elapsed={} nextFrameTs={} nextOpcode={} nextSize={} finished={} paused={} stepBudget={} text='{}'",
            ReplayWallClockString(), ReplayUnixMilliseconds(), source ? source : "unknown", viewerLowGuid,
            state.BgInstanceId, player->GetMapId(), player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
            selected.GetRawValue(), selected.GetCounter(), uint32(state.Cursor), uint32(state.Match.Packets.size()), elapsedMs,
            nextFrameTs, nextOpcode, nextSize, state.Finished ? 1u : 0u, state.ProbePaused ? 1u : 0u, state.ProbeStepBudget, ReplaySanitizeLogText(text));
    }

    bool IsWatchedOpcode(uint16 opcode)
    {
        return std::find(WatchList.begin(), WatchList.end(), opcode) != WatchList.end();
    }

    bool IsPreStartVisualOpcode(uint16 opcode)
    {
        switch (opcode)
        {
            case SMSG_UPDATE_OBJECT:
            case SMSG_COMPRESSED_UPDATE_OBJECT:
            case SMSG_DESTROY_OBJECT:
            case SMSG_NAME_QUERY_RESPONSE:
            case SMSG_PET_NAME_QUERY_RESPONSE:
            case SMSG_AURA_UPDATE:
            case SMSG_AURA_UPDATE_ALL:
            case SMSG_POWER_UPDATE:
            case SMSG_FORCE_RUN_SPEED_CHANGE:
            case SMSG_FORCE_FLIGHT_SPEED_CHANGE:
            case SMSG_FORCE_SWIM_SPEED_CHANGE:
                return true;
            default:
                return false;
        }
    }

    bool ShouldRecordPacket(Battleground const* bg, WorldPacket const& packet)
    {
        if (!bg)
            return false;

        BattlegroundStatus const status = bg->GetStatus();

        // The old version only recorded STATUS_IN_PROGRESS. That misses the initial update-object
        // create packets sent during arena prep/loading, so playback has movement/combat for GUIDs
        // the client never created. Record only visual/object packets during WAIT_JOIN, then record
        // the full watch list once the real match starts.
        if (status == STATUS_WAIT_JOIN)
            return IsPreStartVisualOpcode(packet.GetOpcode());

        if (status == STATUS_IN_PROGRESS)
            return IsWatchedOpcode(packet.GetOpcode());

        return false;
    }


    uint64 PacketHash(WorldPacket const& packet)
    {
        // FNV-1a 64-bit over opcode + payload.
        uint64 hash = 1469598103934665603ull;
        auto mixByte = [&hash](uint8 b)
        {
            hash ^= b;
            hash *= 1099511628211ull;
        };

        uint16 opcode = packet.GetOpcode();
        mixByte(uint8(opcode & 0xFF));
        mixByte(uint8((opcode >> 8) & 0xFF));

        uint8 const* data = packet.size() ? packet.contents() : nullptr;
        for (size_t i = 0; i < packet.size(); ++i)
            mixByte(data[i]);

        return hash;
    }

    bool IsDuplicateRecentPacket(MatchRecord& record, WorldPacket const& packet, uint32 nowMs)
    {
        uint64 hash = PacketHash(packet);
        auto itr = record.RecentPacketHashTimes.find(hash);
        if (itr != record.RecentPacketHashTimes.end() && nowMs - itr->second <= ARENA_REPLAY_DEDUPE_WINDOW_MS)
            return true;

        record.RecentPacketHashTimes[hash] = nowMs;

        // Keep the small recent hash map from growing forever in long games.
        if (record.RecentPacketHashTimes.size() > 4096)
        {
            for (auto it = record.RecentPacketHashTimes.begin(); it != record.RecentPacketHashTimes.end();)
            {
                if (nowMs - it->second > 1000)
                    it = record.RecentPacketHashTimes.erase(it);
                else
                    ++it;
            }
        }

        return false;
    }

    bool RecordsBotMatches()
    {
        return sWorld->getBoolConfig(CONFIG_ARENA_REPLAY_RECORD_BOT_MATCHES);
    }

    bool IsPersonSession(WorldSession const* session)
    {
        return session && !session->IsVirtualSession() && !session->IsTransientPlayerSession();
    }

    bool IsTeamRecorder(Battleground* bg, Player const* player)
    {
        if (!bg || !player)
            return false;

        // Keep the old "one player per team" idea to avoid duplicate broadcast packets,
        // but use a real clock for timestamps and a dedupe layer.
        //
        // The team's first PERSON. A bot has no client, so a bot taken as the
        // recorder lost its team's view; only a team with nobody but bots is
        // recorded from a bot (ArenaReplay.RecordBotMatches: WorldSession::
        // SendPacket hands a bot's packets over for it).
        bool const person = IsPersonSession(player->GetSession());
        ObjectGuid firstOfTeam;
        for (auto const& it : bg->GetPlayers())
        {
            if (it.second.Team != player->GetBGTeam())
                continue;

            if (firstOfTeam.IsEmpty())
                firstOfTeam = it.first;

            bool const self = it.first == player->GetGUID();
            if (person && self)
                return true;    // no person before it

            if (self)
                continue;

            Player const* other = ObjectAccessor::FindConnectedPlayer(it.first);
            if (other && IsPersonSession(other->GetSession()))
                return false;   // that person records the team
        }

        // A bot, on a team of bots.
        return !person && RecordsBotMatches() && firstOfTeam == player->GetGUID();
    }

    uint8 PackedGuidMask(uint64 raw)
    {
        uint8 mask = 0;
        for (uint8 i = 0; i < 8; ++i)
        {
            if (uint8((raw >> (i * 8)) & 0xFF))
                mask |= uint8(1 << i);
        }

        return mask;
    }

    uint32 MakeMaskStableFakePlayerCounter(uint32 originalCounter, uint32 salt)
    {
        // This is intentionally NOT a huge fake counter like 0xF0000000.
        //
        // V7 could crash the client because rewriting a packed player GUID could change the packed GUID length
        // inside SMSG_COMPRESSED_UPDATE_OBJECT create blocks. That shifts the update-object byte stream and the
        // 3.3.5 client can explode while parsing it.
        //
        // So the fake player low-guid must preserve the exact nonzero-byte mask of the original low-guid.
        // Example:
        //   original low 0x0000004D -> fake low must be 0x000000XX
        //   original low 0x0000124D -> fake low must be 0x0000XXYY
        //
        // Player high-guid is zero on this branch, so preserving the low-guid byte mask preserves the full packed
        // GUID mask/length for player GUIDs.
        uint32 counter = 0;

        for (uint8 i = 0; i < 4; ++i)
        {
            uint8 originalByte = uint8((originalCounter >> (i * 8)) & 0xFF);
            if (!originalByte)
                continue;

            uint8 candidate = uint8((uint32(originalByte) + 37u + salt * 53u + i * 29u) & 0xFFu);
            if (!candidate)
                candidate = uint8(1u + ((salt + i * 17u) % 255u));

            counter |= uint32(candidate) << (i * 8);
        }

        return counter;
    }

    void AssignFakeGuids(MatchRecord& match, uint32 viewerLowGuid)
    {
        std::unordered_set<uint32> usedCounters;

        for (ReplayActor const& actor : match.Actors)
        {
            if (actor.OriginalGuid.IsPlayer())
                usedCounters.insert(actor.OriginalGuid.GetCounter());
        }

        for (size_t i = 0; i < match.Actors.size(); ++i)
        {
            ReplayActor& actor = match.Actors[i];

            uint32 originalCounter = actor.OriginalGuid.GetCounter();
            uint8 originalMask = PackedGuidMask(actor.OriginalGuid.GetRawValue());

            uint32 chosenCounter = 0;
            for (uint32 attempt = 0; attempt < 2048; ++attempt)
            {
                uint32 salt = uint32(i + 1) * 97u + attempt + (viewerLowGuid & 0xFFu);
                uint32 candidate = MakeMaskStableFakePlayerCounter(originalCounter, salt);

                if (!candidate)
                    continue;

                if (usedCounters.find(candidate) != usedCounters.end())
                    continue;

                ObjectGuid fake = ObjectGuid::Create<HighGuid::Player>(candidate);
                if (fake == actor.OriginalGuid)
                    continue;

                if (PackedGuidMask(fake.GetRawValue()) != originalMask)
                    continue;

                chosenCounter = candidate;
                break;
            }

            if (!chosenCounter)
            {
                // Last resort: keep the original GUID rather than creating a packet with a different packed size.
                // This can make self-replay imperfect, but it is safer than crashing the client.
                actor.FakeGuid = actor.OriginalGuid;
                TC_LOG_ERROR("arena.replay", "Replay fake GUID fallback used for original={} mask={}",
                    actor.OriginalGuid.GetRawValue(), uint32(originalMask));
                continue;
            }

            usedCounters.insert(chosenCounter);
            actor.FakeGuid = ObjectGuid::Create<HighGuid::Player>(chosenCounter);

            TC_LOG_INFO("arena.replay", "Replay fake GUID map original={} fake={} originalMask={} fakeMask={}",
                actor.OriginalGuid.GetRawValue(), actor.FakeGuid.GetRawValue(),
                uint32(originalMask), uint32(PackedGuidMask(actor.FakeGuid.GetRawValue())));
        }
    }

    // Who a participant is right now, as the replay should show them: the
    // character an All-Star life plays (its name, race and class, as the
    // match's own name broadcasts give it), the team they fight for this
    // Buffle Shuffle round, their Four Corners squad.
    ReplayRosterEvent CaptureParticipantIdentity(Battleground const* bg, Player const* player, uint32 team)
    {
        ReplayRosterEvent identity;
        identity.Guid = player->GetGUID().GetRawValue();
        identity.Team = team;
        identity.Squad = bg->IsSquadMatch() ? bg->GetPlayerSquad(player->GetGUID()) : BATTLEGROUND_NO_SQUAD;

        std::string personaName;
        uint8 personaRace = 0;
        uint8 personaGender = 0;
        uint8 personaClass = 0;
        if (AllStar::GetPersonaNameData(player->GetGUID(), personaName, personaRace, personaGender, personaClass))
        {
            identity.Name = personaName;
            identity.Race = personaRace;
            identity.Gender = personaGender;
            identity.Class = personaClass;
        }
        else
        {
            identity.Name = Battleground::GetPlayerDisplayName(player);
            identity.Race = player->GetRace();
            identity.Gender = uint8(player->GetGender());
            identity.Class = player->GetClass();
        }

        return identity;
    }

    void RefreshActorsFromBattleground(Battleground* bg, MatchRecord& match)
    {
        if (!bg)
            return;

        std::unordered_set<uint64> seen;
        for (ReplayActor const& actor : match.Actors)
            seen.insert(actor.OriginalGuid.GetRawValue());

        for (auto const& it : bg->GetPlayers())
        {
            if (seen.find(it.first.GetRawValue()) != seen.end())
                continue;

            Player* player = bg->_GetPlayer(it.first, it.second.OfflineRemoveTime != 0, "arena replay actor capture");
            if (!player)
                continue;

            if (bg->IsBotParticipantSession(player->GetSession()))
            {
                match.ContainsBotParticipant = true;
                match.BotActorGuids.insert(player->GetGUID().GetRawValue());
            }

            ReplayRosterEvent const identity = CaptureParticipantIdentity(bg, player, it.second.Team);

            ReplayActor actor;
            actor.OriginalGuid = player->GetGUID();
            actor.Name = identity.Name;
            actor.Race = identity.Race;
            actor.Class = identity.Class;
            actor.Gender = identity.Gender;
            actor.Team = identity.Team;
            actor.Squad = identity.Squad;

            match.Actors.push_back(actor);
            seen.insert(actor.OriginalGuid.GetRawValue());

            // The actor row is the replay's starting roster: only later
            // changes become roster events.
            match.LastRoster[identity.Guid] = identity;
        }
    }

    // The replay's clock for something recorded now: 0 for the gates-closed
    // preparation (played the moment a replay starts), else time since the
    // gates opened plus the preload (OnPacketSend's timestamps).
    uint32 ReplayRecordClock(Battleground const* bg, MatchRecord& record, uint32 nowMs)
    {
        if (bg->GetStatus() == STATUS_WAIT_JOIN)
            return 0;

        if (!record.InProgressStartMs)
        {
            record.InProgressStartMs = nowMs;
            TC_LOG_INFO("arena.replay", "Arena replay combat clock started instance={} packetsBeforeStart={}",
                bg->GetInstanceID(), record.PreStartPacketCount);
        }

        return ARENA_REPLAY_PRELOAD_MS + getMSTimeDiff(record.InProgressStartMs, nowMs);
    }

    bool SameIdentity(ReplayRosterEvent const& left, ReplayRosterEvent const& right)
    {
        return left.Team == right.Team && left.Squad == right.Squad && left.Race == right.Race
            && left.Class == right.Class && left.Gender == right.Gender && left.Name == right.Name;
    }

    std::string ReplayLowerAscii(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return text;
    }

    std::string ReplayTrim(std::string_view text)
    {
        size_t begin = 0;
        size_t end = text.size();
        while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])))
            ++begin;
        while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
            --end;
        return std::string(text.substr(begin, end - begin));
    }

    struct ReplayMacroInfo
    {
        std::string Name;
        std::string Icon;
        std::string Body;
    };

    // macros-cache text: "MACRO <id> \"<name>\" <icon>", the body, "END" (the
    // format AllStar::ParseMacros reads). A character macro's id is 0x1000000 |
    // the number its action buttons hold; an account macro's is that number.
    void ParseReplayMacros(std::string const& data, bool characterMacros, std::unordered_map<uint32, ReplayMacroInfo>& out)
    {
        uint32 current = 0;
        ReplayMacroInfo macro;
        std::istringstream lines(data);
        std::string raw;
        while (std::getline(lines, raw))
        {
            std::string const line = ReplayTrim(raw);
            if (line.rfind("MACRO ", 0) == 0)
            {
                std::string_view const rest = std::string_view(line).substr(6);
                uint32 const id = uint32(std::strtoul(std::string(rest.substr(0, rest.find(' '))).c_str(), nullptr, 10));
                if (characterMacros)
                    current = (id & 0x1000000) ? (id & 0xFFFFFF) : 0;
                else
                    current = (id & 0x1000000) ? 0 : id;
                macro = ReplayMacroInfo();
                size_t const open = line.find('"');
                size_t const close = open == std::string::npos ? std::string::npos : line.find('"', open + 1);
                if (close != std::string::npos)
                {
                    macro.Name = line.substr(open + 1, close - open - 1);
                    macro.Icon = ReplayTrim(std::string_view(line).substr(close + 1));
                }
            }
            else if (line == "END")
            {
                if (current)
                    out[current] = macro;
                current = 0;
            }
            else if (current)
                macro.Body += line + '\n';
        }
    }

    // The first spell a macro names on a #showtooltip, /cast or /use line,
    // conditions, !, reset= and (Rank N) taken off.
    std::string FirstMacroSpellName(std::string const& body)
    {
        std::istringstream lines(body);
        std::string raw;
        while (std::getline(lines, raw))
        {
            std::string const line = ReplayTrim(raw);
            std::string const lower = ReplayLowerAscii(line);
            std::string rest;
            for (char const* command : { "#showtooltip ", "/castsequence ", "/castrandom ", "/cast ", "/use " })
            {
                if (lower.rfind(command, 0) == 0)
                {
                    rest = line.substr(std::strlen(command));
                    break;
                }
            }
            if (rest.empty())
                continue;

            std::istringstream options(rest);
            std::string option;
            while (std::getline(options, option, ';'))
            {
                std::string name = ReplayTrim(option);
                while (!name.empty() && name[0] == '[')
                {
                    size_t const close = name.find(']');
                    name = close == std::string::npos ? std::string() : ReplayTrim(std::string_view(name).substr(close + 1));
                }
                if (ReplayLowerAscii(name).rfind("reset=", 0) == 0)
                {
                    size_t const space = name.find(' ');
                    name = space == std::string::npos ? std::string() : ReplayTrim(std::string_view(name).substr(space + 1));
                }
                size_t const comma = name.find(',');
                if (comma != std::string::npos)
                    name = ReplayTrim(std::string_view(name).substr(0, comma));
                while (!name.empty() && (name[0] == '!' || name[0] == '?'))
                    name.erase(0, 1);
                size_t const paren = name.find('(');
                if (paren != std::string::npos)
                    name = ReplayTrim(std::string_view(name).substr(0, paren));
                if (!name.empty())
                    return name;
            }
        }
        return std::string();
    }

    // The highest rank of a spell with this name that the player knows.
    uint32 FindKnownSpellByName(Player const* player, std::string const& name)
    {
        if (name.empty())
            return 0;

        std::string const wanted = ReplayLowerAscii(name);
        uint32 best = 0;
        uint32 bestLevel = 0;
        for (auto const& [spellId, known] : player->GetSpellMap())
        {
            if (known.state == PLAYERSPELL_REMOVED || known.disabled || !known.active)
                continue;
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
            if (!info || !info->SpellName[LOCALE_enUS])
                continue;
            if (ReplayLowerAscii(info->SpellName[LOCALE_enUS]) != wanted)
                continue;
            if (!best || info->SpellLevel >= bestLevel)
            {
                best = spellId;
                bestLevel = info->SpellLevel;
            }
        }
        return best;
    }

    // Addon payloads are split on ';' ',' '=' and '^' ('|' is the client's
    // escape character); a macro's name or icon must not carry them.
    std::string ReplayAddonSafe(std::string text, size_t maxLength)
    {
        for (char& c : text)
            if (c == ';' || c == ',' || c == '|' || c == '=' || c == '^' || c == '\t' || c == '\r' || c == '\n')
                c = ' ';
        if (text.size() > maxLength)
            text.resize(maxLength);
        return text;
    }

    // A participant's buttons as the server holds them (slot, action | type <<
    // 24), equipment sets left off: the viewer has none of them.
    std::vector<ReplayBarButton> CaptureActionBars(Player* player)
    {
        std::vector<ReplayBarButton> buttons;
        for (uint8 slot = 0; slot < MAX_ACTION_BUTTONS; ++slot)
        {
            ActionButton const* button = player->GetActionButton(slot);
            if (!button)
                continue;

            uint32 const action = button->GetAction();
            uint8 const type = button->GetType();
            if (!action || type == ACTION_BUTTON_EQSET)
                continue;

            ReplayBarButton entry;
            entry.Slot = slot;
            entry.Packed = action | (uint32(type) << 24);
            buttons.push_back(std::move(entry));
        }
        return buttons;
    }

    // What each macro button shows: the macro's name and icon from the
    // player's macros, and the spell its first /cast names (the spectate bar
    // lights the button and runs its cooldown by that spell).
    void ResolveMacroButtons(Player* player, std::vector<ReplayBarButton>& buttons)
    {
        std::unordered_map<uint32, ReplayMacroInfo> characterMacros;
        std::unordered_map<uint32, ReplayMacroInfo> accountMacros;
        bool parsed = false;

        for (ReplayBarButton& button : buttons)
        {
            uint8 const type = uint8(button.Packed >> 24);
            if (type != ACTION_BUTTON_MACRO && type != ACTION_BUTTON_CMACRO)
                continue;

            if (!parsed)
            {
                parsed = true;
                if (WorldSession* session = player->GetSession())
                {
                    ParseReplayMacros(session->GetAccountData(PER_CHARACTER_MACROS_CACHE)->Data, true, characterMacros);
                    ParseReplayMacros(session->GetAccountData(GLOBAL_MACROS_CACHE)->Data, false, accountMacros);
                }
            }

            uint32 const action = button.Packed & 0x00FFFFFF;
            ReplayMacroInfo const* macro = nullptr;
            if (auto itr = characterMacros.find(action); itr != characterMacros.end())
                macro = &itr->second;
            else if (auto accountItr = accountMacros.find(action); accountItr != accountMacros.end())
                macro = &accountItr->second;

            if (!macro)
                continue;

            button.MacroName = ReplayAddonSafe(macro->Name, 32);
            button.MacroIcon = ReplayAddonSafe(macro->Icon, 64);
            button.MacroSpell = FindKnownSpellByName(player, FirstMacroSpellName(macro->Body));
        }
    }

    uint64 HashActionBars(std::vector<ReplayBarButton> const& buttons)
    {
        uint64 hash = 1469598103934665603ull;
        auto mix = [&hash](uint32 value)
        {
            for (uint8 i = 0; i < 4; ++i)
            {
                hash ^= uint8(value >> (i * 8));
                hash *= 1099511628211ull;
            }
        };

        for (ReplayBarButton const& button : buttons)
        {
            mix(button.Slot);
            mix(button.Packed);
        }
        return hash;
    }

    // The on-use spell of an item on a button (a trinket, a potion): what its
    // cooldown is kept under.
    uint32 ItemUseSpell(uint32 itemId)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto)
            return 0;

        for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
            if (proto->Spells[i].SpellId > 0 && proto->Spells[i].SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
                return uint32(proto->Spells[i].SpellId);

        return 0;
    }

    void RecordParticipantCooldowns(MatchRecord& record, Player* player, std::vector<ReplayBarButton> const& buttons, uint32 timestamp, uint32 nowMs)
    {
        uint64 const guid = player->GetGUID().GetRawValue();
        std::unordered_map<uint64, uint32>& ends = record.CooldownEnds[guid];
        SpellHistory const* history = player->GetSpellHistory();

        std::unordered_set<uint64> checked;
        for (ReplayBarButton const& button : buttons)
        {
            uint8 const type = uint8(button.Packed >> 24);
            uint32 const action = button.Packed & 0x00FFFFFF;

            uint8 kind = REPLAY_COOLDOWN_SPELL;
            uint32 id = 0;
            uint32 spellId = 0;
            if (type == ACTION_BUTTON_SPELL)
                id = spellId = action;
            else if (type == ACTION_BUTTON_ITEM)
            {
                kind = REPLAY_COOLDOWN_ITEM;
                id = action;
                spellId = ItemUseSpell(action);
            }
            else if (button.MacroSpell)
                id = spellId = button.MacroSpell;

            if (!id || !spellId)
                continue;

            uint64 const key = (uint64(kind) << 32) | id;
            if (!checked.insert(key).second)
                continue;

            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
            if (!info)
                continue;

            uint32 const remaining = history->GetRemainingCooldown(info);
            auto itr = ends.find(key);

            if (remaining)
            {
                uint32 const end = nowMs + remaining;
                if (itr != ends.end() && itr->second > nowMs
                    && (end > itr->second ? end - itr->second : itr->second - end) < ARENA_REPLAY_COOLDOWN_SLACK_MS)
                    continue;

                ends[key] = end;
                record.CooldownEvents.push_back({ timestamp, guid, kind, id, remaining });
            }
            else if (itr != ends.end())
            {
                // Ended on time: nothing to tell. Ended early (Preparation,
                // Cold Snap, a round reset): the buttons clear now.
                if (itr->second > nowMs + ARENA_REPLAY_COOLDOWN_SLACK_MS)
                    record.CooldownEvents.push_back({ timestamp, guid, kind, id, 0 });
                ends.erase(itr);
            }
        }
    }

    MatchRecord* FindRecord(Battleground* bg);  // below, with GetOrCreateRecord

    // Every ARENA_REPLAY_PARTICIPANT_SCAN_MS of a recorded arena: who each
    // participant is now, their action bars and their button cooldowns. World
    // thread (BattlegroundMgr::Update -> OnBattlegroundUpdate).
    void ScanRecordingParticipants(Battleground* bg)
    {
        if (!bg || bg->IsReplay() || bg->IsCustomGame() || !bg->isArena())
            return;

        if (bg->GetStatus() != STATUS_WAIT_JOIN && bg->GetStatus() != STATUS_IN_PROGRESS)
            return;

        std::lock_guard<std::recursive_mutex> lock(RecordsLock);

        MatchRecord* found = FindRecord(bg);
        if (!found)
            return;   // nothing recorded yet: the first packet starts the record

        MatchRecord& record = *found;
        uint32 const nowMs = getMSTime();
        if (record.LastScanMs && getMSTimeDiff(record.LastScanMs, nowMs) < ARENA_REPLAY_PARTICIPANT_SCAN_MS)
            return;
        record.LastScanMs = nowMs;

        RefreshActorsFromBattleground(bg, record);
        if (record.ContainsBotParticipant && !RecordsBotMatches())
            return;   // never saved; do not spend the scan on it

        uint32 const timestamp = ReplayRecordClock(bg, record, nowMs);

        // The world states the arena opened with: SMSG_INIT_WORLD_STATES
        // reached everyone as they zoned in, before anything was recorded, so
        // the replay would otherwise start from the replay arena's own (no one
        // alive, no squads). Later changes record as SMSG_UPDATE_WORLD_STATE.
        if (!record.WorldStatesSnapshotted && bg->GetStatus() == STATUS_IN_PROGRESS)
        {
            record.WorldStatesSnapshotted = true;
            WorldPackets::WorldState::InitWorldStates initial;
            bg->FillInitialWorldStates(initial);
            for (auto const& state : initial.Worldstates)
            {
                WorldPackets::WorldState::UpdateWorldState update;
                update.VariableID = state.VariableID;
                update.Value = state.Value;
                record.Packets.push_back({ timestamp, *update.Write() });
            }
        }

        for (auto const& [guid, participant] : bg->GetPlayers())
        {
            if (participant.OfflineRemoveTime)
                continue;

            Player* player = ObjectAccessor::FindConnectedPlayer(guid);
            if (!player || !player->IsInWorld() || player->GetBattlegroundId() != bg->GetInstanceID())
                continue;

            // An All-Star swap is mid-way: its name, class and bars land
            // together once it is done.
            if (AllStar::IsSwapInProgress(player))
                continue;

            uint64 const raw = guid.GetRawValue();

            ReplayRosterEvent identity = CaptureParticipantIdentity(bg, player, participant.Team);
            auto lastItr = record.LastRoster.find(raw);
            if (lastItr == record.LastRoster.end() || !SameIdentity(lastItr->second, identity))
            {
                identity.TimestampMs = timestamp;
                record.RosterEvents.push_back(identity);
                record.LastRoster[raw] = identity;
            }

            std::vector<ReplayBarButton> buttons = CaptureActionBars(player);
            uint64 const barHash = HashActionBars(buttons);
            auto barItr = record.LastBarHash.find(raw);
            if (barItr == record.LastBarHash.end() || barItr->second != barHash)
            {
                ResolveMacroButtons(player, buttons);
                record.LastBarHash[raw] = barHash;
                record.LastBars[raw] = buttons;

                ReplayBarSnapshot snapshot;
                snapshot.TimestampMs = timestamp;
                snapshot.Guid = raw;
                snapshot.Buttons = std::move(buttons);
                record.BarSnapshots.push_back(std::move(snapshot));
            }

            RecordParticipantCooldowns(record, player, record.LastBars[raw], timestamp, nowMs);
        }
    }

    // This match's record, or nullptr. One left by an earlier match on the same
    // instance id is dropped here (MatchRecord::MatchSerial). RecordsLock held.
    MatchRecord* FindRecord(Battleground* bg)
    {
        auto const itr = Records.find(bg->GetInstanceID());
        if (itr == Records.end())
            return nullptr;
        if (itr->second.MatchSerial != bg->GetMatchSerial())
        {
            TC_LOG_INFO("arena.replay", "Dropped the unfinished recording of an earlier match on instance {} ({} packets, {} actors).",
                bg->GetInstanceID(), uint32(itr->second.Packets.size()), uint32(itr->second.Actors.size()));
            Records.erase(itr);
            return nullptr;
        }
        return &itr->second;
    }

    MatchRecord& GetOrCreateRecord(Battleground* bg)
    {
        if (!FindRecord(bg))
            Records[bg->GetInstanceID()].MatchSerial = bg->GetMatchSerial();
        MatchRecord& record = Records[bg->GetInstanceID()];

        if (!record.RecordStartMs)
            record.RecordStartMs = getMSTime();

        record.TypeId = bg->GetTypeID(false);
        if (record.TypeId == BATTLEGROUND_AA || record.TypeId == BATTLEGROUND_SSH || record.TypeId == BATTLEGROUND_ASA)
            record.TypeId = bg->GetTypeID(true);

        record.ArenaTypeId = bg->GetArenaType();
        record.MapId = bg->GetMapId();

        RefreshActorsFromBattleground(bg, record);
        return record;
    }

    std::vector<uint8> ToRawGuidBytes(uint64 raw)
    {
        std::vector<uint8> bytes(8);
        for (uint8 i = 0; i < 8; ++i)
            bytes[i] = uint8((raw >> (i * 8)) & 0xFF);
        return bytes;
    }

    std::vector<uint8> ToPackedGuidBytes(uint64 raw)
    {
        std::vector<uint8> out;
        out.reserve(9);

        uint8 mask = 0;
        std::vector<uint8> nonZero;
        nonZero.reserve(8);

        for (uint8 i = 0; i < 8; ++i)
        {
            uint8 b = uint8((raw >> (i * 8)) & 0xFF);
            if (b)
            {
                mask |= uint8(1 << i);
                nonZero.push_back(b);
            }
        }

        out.push_back(mask);
        out.insert(out.end(), nonZero.begin(), nonZero.end());
        return out;
    }

    void ReplaceAllBytes(std::vector<uint8>& payload, std::vector<uint8> const& from, std::vector<uint8> const& to)
    {
        if (from.empty())
            return;

        // Never do length-changing replacements inside replay packets.
        // SMSG_UPDATE_OBJECT and movement payloads are structured binary streams; shifting bytes corrupts the
        // remainder of the packet and can crash the 3.3.5 client.
        if (from.size() != to.size())
        {
            TC_LOG_ERROR("arena.replay", "Skipped unsafe replay GUID rewrite: fromSize={} toSize={}",
                uint32(from.size()), uint32(to.size()));
            return;
        }

        auto it = payload.begin();
        while (it != payload.end())
        {
            it = std::search(it, payload.end(), from.begin(), from.end());
            if (it == payload.end())
                break;

            std::copy(to.begin(), to.end(), it);
            it += to.size();
        }
    }

    ReplayActor const* FindReplayActorByGuid(MatchRecord const& match, ObjectGuid guid)
    {
        if (!guid)
            return nullptr;

        for (ReplayActor const& actor : match.Actors)
        {
            if (actor.OriginalGuid == guid || actor.FakeGuid == guid)
                return &actor;
        }

        return nullptr;
    }

    ReplayActor const* FindReplayActorByOriginalGuid(MatchRecord const& match, ObjectGuid guid)
    {
        if (!guid)
            return nullptr;

        for (ReplayActor const& actor : match.Actors)
        {
            if (actor.OriginalGuid == guid)
                return &actor;
        }

        return nullptr;
    }

    ReplayActor const* FindReplayActorByOriginalGuidOrCounter(MatchRecord const& match, ObjectGuid guid)
    {
        if (!guid)
            return nullptr;

        uint32 const counter = guid.GetCounter();
        for (ReplayActor const& actor : match.Actors)
        {
            if (actor.OriginalGuid == guid)
                return &actor;

            // Some recorded 3.3.5 update-object VALUES blocks in this branch contain a packed low GUID only
            // (example: 00 01 be for Tijuana) even though our MatchRecord actor GUID is a Player ObjectGuid.
            // Match those owner GUIDs by low counter so the update block is rewritten to the fake replay actor.
            if (counter && actor.OriginalGuid.GetCounter() == counter)
                return &actor;
        }

        return nullptr;
    }

    ReplayActor const* FindReplayActorByGuidOrCounter(MatchRecord const& match, ObjectGuid guid)
    {
        if (!guid)
            return nullptr;

        uint32 const counter = guid.GetCounter();
        for (ReplayActor const& actor : match.Actors)
        {
            if (actor.OriginalGuid == guid || actor.FakeGuid == guid)
                return &actor;

            if (counter && (actor.OriginalGuid.GetCounter() == counter || actor.FakeGuid.GetCounter() == counter))
                return &actor;
        }

        return nullptr;
    }

    bool IsReplayActorGuid(MatchRecord const& match, ObjectGuid guid)
    {
        return FindReplayActorByGuidOrCounter(match, guid) != nullptr;
    }

    bool HasRemaining(std::vector<uint8> const& payload, size_t pos, size_t count)
    {
        return pos <= payload.size() && count <= payload.size() - pos;
    }

    bool ReadUInt8(std::vector<uint8> const& payload, size_t& pos, uint8& value)
    {
        if (!HasRemaining(payload, pos, 1))
            return false;

        value = payload[pos++];
        return true;
    }

    bool ReadUInt16(std::vector<uint8> const& payload, size_t& pos, uint16& value)
    {
        if (!HasRemaining(payload, pos, 2))
            return false;

        value = uint16(payload[pos]) | (uint16(payload[pos + 1]) << 8);
        pos += 2;
        return true;
    }

    bool ReadUInt32(std::vector<uint8> const& payload, size_t& pos, uint32& value)
    {
        if (!HasRemaining(payload, pos, 4))
            return false;

        value = uint32(payload[pos]) |
            (uint32(payload[pos + 1]) << 8) |
            (uint32(payload[pos + 2]) << 16) |
            (uint32(payload[pos + 3]) << 24);
        pos += 4;
        return true;
    }

    void WriteUInt16(std::vector<uint8>& payload, size_t pos, uint16 value)
    {
        if (!HasRemaining(payload, pos, 2))
            return;

        payload[pos] = uint8(value & 0xFF);
        payload[pos + 1] = uint8((value >> 8) & 0xFF);
    }

    void WriteUInt32(std::vector<uint8>& payload, size_t pos, uint32 value)
    {
        if (!HasRemaining(payload, pos, 4))
            return;

        payload[pos] = uint8(value & 0xFF);
        payload[pos + 1] = uint8((value >> 8) & 0xFF);
        payload[pos + 2] = uint8((value >> 16) & 0xFF);
        payload[pos + 3] = uint8((value >> 24) & 0xFF);
    }

    bool ReadUInt64At(std::vector<uint8> const& payload, size_t pos, uint64& value)
    {
        if (!HasRemaining(payload, pos, 8))
            return false;

        value = 0;
        for (uint8 i = 0; i < 8; ++i)
            value |= uint64(payload[pos + i]) << (i * 8);

        return true;
    }

    void WriteUInt64(std::vector<uint8>& payload, size_t pos, uint64 value)
    {
        if (!HasRemaining(payload, pos, 8))
            return;

        for (uint8 i = 0; i < 8; ++i)
            payload[pos + i] = uint8((value >> (i * 8)) & 0xFF);
    }

    uint32 CountSetBits(uint32 value)
    {
        uint32 count = 0;
        while (value)
        {
            value &= value - 1;
            ++count;
        }

        return count;
    }

    bool ReadPackedGuid(std::vector<uint8> const& payload, size_t& pos, ObjectGuid& guid)
    {
        uint8 mask = 0;
        if (!ReadUInt8(payload, pos, mask))
            return false;

        uint64 raw = 0;
        for (uint8 i = 0; i < 8; ++i)
        {
            if (!(mask & (1 << i)))
                continue;

            uint8 byte = 0;
            if (!ReadUInt8(payload, pos, byte))
                return false;

            raw |= uint64(byte) << (i * 8);
        }

        guid = ObjectGuid(raw);
        return true;
    }

    bool SkipPackedGuid(std::vector<uint8> const& payload, size_t& pos)
    {
        ObjectGuid ignored;
        return ReadPackedGuid(payload, pos, ignored);
    }

    bool WritePackedGuidInPlace(std::vector<uint8>& payload, size_t start, size_t end, ObjectGuid guid)
    {
        std::vector<uint8> packed = ToPackedGuidBytes(guid.GetRawValue());
        if (packed.size() != end - start)
        {
            TC_LOG_ERROR("arena.replay", "Replay packed GUID rewrite refused: oldSize={} newSize={} guid={}",
                uint32(end - start), uint32(packed.size()), guid.GetRawValue());
            return false;
        }

        if (!HasRemaining(payload, start, packed.size()))
            return false;

        std::copy(packed.begin(), packed.end(), payload.begin() + start);
        return true;
    }

    bool WritePackedGuidResize(std::vector<uint8>& payload, size_t start, size_t end, ObjectGuid guid, size_t* posAfter = nullptr)
    {
        if (start > end || end > payload.size())
            return false;

        std::vector<uint8> packed = ToPackedGuidBytes(guid.GetRawValue());
        payload.erase(payload.begin() + start, payload.begin() + end);
        payload.insert(payload.begin() + start, packed.begin(), packed.end());

        if (posAfter)
            *posAfter = start + packed.size();

        return true;
    }

    bool RewritePackedGuidAtResize(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match, ObjectGuid* parsedGuid = nullptr)
    {
        size_t const guidStart = pos;

        ObjectGuid guid;
        if (!ReadPackedGuid(payload, pos, guid))
            return false;

        size_t const guidEnd = pos;
        if (parsedGuid)
            *parsedGuid = guid;

        if (ReplayActor const* actor = FindReplayActorByOriginalGuidOrCounter(match, guid))
        {
            if (!WritePackedGuidResize(payload, guidStart, guidEnd, actor->FakeGuid, &pos))
                return false;

            TC_LOG_DEBUG("arena.replay", "Replay update-object packed GUID owner rewrite original={} fake={} oldSize={} newSize={}",
                guid.GetRawValue(), actor->FakeGuid.GetRawValue(), uint32(guidEnd - guidStart),
                uint32(pos - guidStart));
        }

        return true;
    }

    bool RewriteFirstPackedGuidIfReplayActor(std::vector<uint8>& payload, MatchRecord const& match)
    {
        size_t pos = 0;
        size_t guidStart = pos;

        ObjectGuid guid;
        if (!ReadPackedGuid(payload, pos, guid))
            return false;

        size_t guidEnd = pos;
        if (ReplayActor const* actor = FindReplayActorByOriginalGuid(match, guid))
            return WritePackedGuidInPlace(payload, guidStart, guidEnd, actor->FakeGuid);

        return false;
    }

    ReplayActor const* RewriteFirstPackedGuidIfReplayActorOrCounter(std::vector<uint8>& payload, MatchRecord const& match)
    {
        size_t pos = 0;
        size_t guidStart = pos;

        ObjectGuid guid;
        if (!ReadPackedGuid(payload, pos, guid))
            return nullptr;

        size_t guidEnd = pos;
        if (ReplayActor const* actor = FindReplayActorByOriginalGuidOrCounter(match, guid))
        {
            if (WritePackedGuidInPlace(payload, guidStart, guidEnd, actor->FakeGuid))
                return actor;

            return nullptr;
        }

        return nullptr;
    }

    uint32 RewriteAllPackedReplayActorGuidByteSequences(std::vector<uint8>& payload, MatchRecord const& match)
    {
        // Use only packed GUID byte sequences, never raw 8-byte replacement.
        //
        // Our fake low-guid generator preserves the same nonzero-byte mask as the original low-guid, so packed
        // original and packed fake GUIDs are the same length. This makes in-place replacement safe.
        //
        // This is intentionally used only on packet types that are known to contain multiple packed GUID fields
        // and were observed leaking original packed GUIDs in the crash probe.
        uint32 replacements = 0;

        for (ReplayActor const& actor : match.Actors)
        {
            std::vector<uint8> from = ToPackedGuidBytes(actor.OriginalGuid.GetRawValue());
            std::vector<uint8> to = ToPackedGuidBytes(actor.FakeGuid.GetRawValue());

            if (from.empty() || from.size() != to.size())
                continue;

            auto it = payload.begin();
            while (it != payload.end())
            {
                it = std::search(it, payload.end(), from.begin(), from.end());
                if (it == payload.end())
                    break;

                std::copy(to.begin(), to.end(), it);
                it += to.size();
                ++replacements;
            }
        }

        return replacements;
    }

    bool RewritePackedGuidAt(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match);

    bool RewriteAuraUpdatePacketGuids(std::vector<uint8>& payload, MatchRecord const& match)
    {
        // SMSG_AURA_UPDATE / SMSG_AURA_UPDATE_ALL:
        //   target packed guid
        //   repeated AuraApplication::BuildUpdatePacket entries:
        //     uint8  slot
        //     uint32 spellId      (0 for remove)
        //     uint8  flags
        //     uint8  casterLevel
        //     uint8  charges/stack
        //     packed caster guid  when !(flags & AFLAG_CASTER)
        //     uint32 maxDuration  when flags & AFLAG_DURATION
        //     uint32 duration     when flags & AFLAG_DURATION
        //
        // Probe showed SMSG_AURA_UPDATE still had orig=1 right before the crash. The old code only rewrote
        // the target packed GUID and missed the caster packed GUID inside aura entries.
        constexpr uint8 REPLAY_AFLAG_CASTER = 0x08;
        constexpr uint8 REPLAY_AFLAG_DURATION = 0x20;
        constexpr uint32 REPLAY_SPELL_GHOST = 8326;
        constexpr uint32 REPLAY_SPELL_GHOST_WISP = 20584;  // the night elf ghost (Player::BuildPlayerRepop)

        size_t pos = 0;
        if (!RewritePackedGuidAt(payload, pos, match))
            return false;

        std::vector<uint8> filtered;
        filtered.reserve(payload.size());
        filtered.insert(filtered.end(), payload.begin(), payload.begin() + pos);

        while (pos < payload.size())
        {
            size_t const entryStart = pos;

            uint8 slot = 0;
            if (!ReadUInt8(payload, pos, slot))
                return false;

            uint32 spellId = 0;
            if (!ReadUInt32(payload, pos, spellId))
                return false;

            // Aura removal entry: slot + zero spell id.
            if (!spellId)
            {
                filtered.insert(filtered.end(), payload.begin() + entryStart, payload.begin() + pos);
                continue;
            }

            uint8 flags = 0;
            uint8 casterLevel = 0;
            uint8 charges = 0;

            if (!ReadUInt8(payload, pos, flags))
                return false;
            if (!ReadUInt8(payload, pos, casterLevel))
                return false;
            if (!ReadUInt8(payload, pos, charges))
                return false;

            (void)slot;
            (void)casterLevel;
            (void)charges;

            if (!(flags & REPLAY_AFLAG_CASTER))
            {
                if (!RewritePackedGuidAt(payload, pos, match))
                    return false;
            }

            if (flags & REPLAY_AFLAG_DURATION)
            {
                if (!HasRemaining(payload, pos, 8))
                    return false;

                pos += 8;
            }

            if (spellId == REPLAY_SPELL_GHOST || spellId == REPLAY_SPELL_GHOST_WISP)
            {
                // Arena replays keep fake participant objects alive after death so later combat/movement packets
                // cannot target a destroyed player object. Do not replay the death ghost aura, though: it makes
                // dead participants render as visible ghosts to replay viewers. Convert it to an explicit removal
                // for this aura slot and drop the variable-length apply payload.
                filtered.push_back(slot);
                filtered.push_back(0);
                filtered.push_back(0);
                filtered.push_back(0);
                filtered.push_back(0);
                continue;
            }

            filtered.insert(filtered.end(), payload.begin() + entryStart, payload.begin() + pos);
        }

        payload.swap(filtered);
        return true;
    }

    bool FirstRawGuidIsOriginalReplayActor(std::vector<uint8> const& payload, MatchRecord const& match, ObjectGuid* outGuid = nullptr)
    {
        uint64 raw = 0;
        if (!ReadUInt64At(payload, 0, raw))
            return false;

        ObjectGuid guid(raw);
        if (FindReplayActorByOriginalGuid(match, guid))
        {
            if (outGuid)
                *outGuid = guid;

            return true;
        }

        return false;
    }

    bool RewriteFirstRawGuidIfReplayActor(std::vector<uint8>& payload, MatchRecord const& match)
    {
        uint64 raw = 0;
        if (!ReadUInt64At(payload, 0, raw))
            return false;

        ObjectGuid guid(raw);
        if (ReplayActor const* actor = FindReplayActorByOriginalGuid(match, guid))
        {
            WriteUInt64(payload, 0, actor->FakeGuid.GetRawValue());
            return true;
        }

        return false;
    }

    void WriteUInt64BytesLE(std::array<uint8, 8>& bytes, uint64 value)
    {
        for (uint8 i = 0; i < 8; ++i)
            bytes[i] = uint8((value >> (i * 8)) & 0xFF);
    }

    uint32 RewriteAllRawReplayActorGuids(std::vector<uint8>& payload, MatchRecord const& match)
    {
        // Raw 8-byte GUID rewrite. Use this only on packet layouts that are known/probed to contain raw GUIDs.
        // V98 showed SMSG_MONSTER_MOVE still had origRaw=1 after offset-0 rewrite, so the raw actor GUID is not
        // necessarily at byte 0 in this branch's packet layout.
        uint32 replacements = 0;

        if (payload.size() < 8)
            return replacements;

        for (ReplayActor const& actor : match.Actors)
        {
            std::array<uint8, 8> originalBytes{};
            std::array<uint8, 8> fakeBytes{};

            WriteUInt64BytesLE(originalBytes, actor.OriginalGuid.GetRawValue());
            WriteUInt64BytesLE(fakeBytes, actor.FakeGuid.GetRawValue());

            for (size_t i = 0; i + 8 <= payload.size(); ++i)
            {
                if (std::equal(originalBytes.begin(), originalBytes.end(), payload.begin() + i))
                {
                    std::copy(fakeBytes.begin(), fakeBytes.end(), payload.begin() + i);
                    ++replacements;
                    i += 7;
                }
            }
        }

        return replacements;
    }

    // MSG_MOVE_* beyond the plain set carry the mover's MovementInfo; the
    // SMSG_SPLINE_* ones only a guid (and a speed).
    bool IsReplayObserverMovementOpcode(uint16 opcode)
    {
        switch (opcode)
        {
            case MSG_MOVE_SET_RUN_SPEED: case MSG_MOVE_SET_RUN_BACK_SPEED: case MSG_MOVE_SET_WALK_SPEED:
            case MSG_MOVE_SET_SWIM_SPEED: case MSG_MOVE_SET_SWIM_BACK_SPEED: case MSG_MOVE_SET_TURN_RATE:
            case MSG_MOVE_TELEPORT: case MSG_MOVE_KNOCK_BACK: case MSG_MOVE_ROOT: case MSG_MOVE_UNROOT:
            case MSG_MOVE_START_SWIM: case MSG_MOVE_STOP_SWIM: case MSG_MOVE_SET_PITCH:
            case MSG_MOVE_START_PITCH_UP: case MSG_MOVE_START_PITCH_DOWN: case MSG_MOVE_STOP_PITCH:
            case MSG_MOVE_SET_RUN_MODE: case MSG_MOVE_SET_WALK_MODE:
            case MSG_MOVE_FEATHER_FALL: case MSG_MOVE_WATER_WALK: case MSG_MOVE_HOVER:
            case SMSG_SPLINE_SET_RUN_SPEED: case SMSG_SPLINE_SET_RUN_BACK_SPEED: case SMSG_SPLINE_SET_WALK_SPEED:
            case SMSG_SPLINE_SET_SWIM_SPEED: case SMSG_SPLINE_SET_SWIM_BACK_SPEED: case SMSG_SPLINE_SET_TURN_RATE:
            case SMSG_SPLINE_MOVE_ROOT: case SMSG_SPLINE_MOVE_UNROOT:
            case SMSG_SPLINE_MOVE_FEATHER_FALL: case SMSG_SPLINE_MOVE_NORMAL_FALL:
            case SMSG_SPLINE_MOVE_WATER_WALK: case SMSG_SPLINE_MOVE_LAND_WALK:
            case SMSG_SPLINE_MOVE_SET_HOVER: case SMSG_SPLINE_MOVE_UNSET_HOVER:
            case SMSG_SPLINE_MOVE_START_SWIM: case SMSG_SPLINE_MOVE_STOP_SWIM:
            case SMSG_SPLINE_MOVE_SET_RUN_MODE: case SMSG_SPLINE_MOVE_SET_WALK_MODE:
                return true;
            default:
                return false;
        }
    }

    bool IsReplaySplineStateOpcode(uint16 opcode)
    {
        switch (opcode)
        {
            case SMSG_SPLINE_SET_RUN_SPEED: case SMSG_SPLINE_SET_RUN_BACK_SPEED: case SMSG_SPLINE_SET_WALK_SPEED:
            case SMSG_SPLINE_SET_SWIM_SPEED: case SMSG_SPLINE_SET_SWIM_BACK_SPEED: case SMSG_SPLINE_SET_TURN_RATE:
            case SMSG_SPLINE_MOVE_ROOT: case SMSG_SPLINE_MOVE_UNROOT:
            case SMSG_SPLINE_MOVE_FEATHER_FALL: case SMSG_SPLINE_MOVE_NORMAL_FALL:
            case SMSG_SPLINE_MOVE_WATER_WALK: case SMSG_SPLINE_MOVE_LAND_WALK:
            case SMSG_SPLINE_MOVE_SET_HOVER: case SMSG_SPLINE_MOVE_UNSET_HOVER:
            case SMSG_SPLINE_MOVE_START_SWIM: case SMSG_SPLINE_MOVE_STOP_SWIM:
            case SMSG_SPLINE_MOVE_SET_RUN_MODE: case SMSG_SPLINE_MOVE_SET_WALK_MODE:
                return true;
            default:
                return false;
        }
    }

    bool IsMovementLikeOpcode(uint16 opcode)
    {
        switch (opcode)
        {
            case MSG_MOVE_START_FORWARD:
            case MSG_MOVE_SET_FACING:
            case MSG_MOVE_HEARTBEAT:
            case MSG_MOVE_JUMP:
            case MSG_MOVE_FALL_LAND:
            case MSG_MOVE_START_STRAFE_RIGHT:
            case MSG_MOVE_STOP_STRAFE:
            case MSG_MOVE_START_STRAFE_LEFT:
            case MSG_MOVE_STOP:
            case MSG_MOVE_START_BACKWARD:
            case MSG_MOVE_START_TURN_LEFT:
            case MSG_MOVE_STOP_TURN:
            case MSG_MOVE_START_TURN_RIGHT:
            case SMSG_FORCE_RUN_SPEED_CHANGE:
            case SMSG_FORCE_FLIGHT_SPEED_CHANGE:
            case SMSG_FORCE_SWIM_SPEED_CHANGE:
            case SMSG_FORCE_RUN_BACK_SPEED_CHANGE:
            case SMSG_MONSTER_MOVE:
                return true;
            default:
                // the observers' movement state (WatchList): all start with
                // the mover's packed guid
                return IsReplayObserverMovementOpcode(opcode);
        }
    }

    bool RewritePackedGuidAt(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match)
    {
        size_t guidStart = pos;

        ObjectGuid guid;
        if (!ReadPackedGuid(payload, pos, guid))
            return false;

        size_t guidEnd = pos;
        if (ReplayActor const* actor = FindReplayActorByOriginalGuid(match, guid))
            WritePackedGuidInPlace(payload, guidStart, guidEnd, actor->FakeGuid);

        return true;
    }

    bool RewriteRawGuidAt(std::vector<uint8>& payload, size_t pos, MatchRecord const& match)
    {
        uint64 raw = 0;
        if (!ReadUInt64At(payload, pos, raw))
            return false;

        ObjectGuid guid(raw);
        if (ReplayActor const* actor = FindReplayActorByOriginalGuid(match, guid))
            WriteUInt64(payload, pos, actor->FakeGuid.GetRawValue());

        return true;
    }

    bool RewriteRawGuidAndAdvance(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match)
    {
        if (!HasRemaining(payload, pos, 8))
            return false;

        RewriteRawGuidAt(payload, pos, match);
        pos += 8;
        return true;
    }

    bool SkipReplayCString(std::vector<uint8> const& payload, size_t& pos)
    {
        while (pos < payload.size())
        {
            uint8 ch = payload[pos++];
            if (!ch)
                return true;
        }

        return false;
    }

    bool RewriteSpellTargetDataGuids(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match)
    {
        constexpr uint32 REPLAY_TARGET_FLAG_UNIT            = 0x00000002;
        constexpr uint32 REPLAY_TARGET_FLAG_ITEM            = 0x00000010;
        constexpr uint32 REPLAY_TARGET_FLAG_SOURCE_LOCATION = 0x00000020;
        constexpr uint32 REPLAY_TARGET_FLAG_DEST_LOCATION   = 0x00000040;
        constexpr uint32 REPLAY_TARGET_FLAG_CORPSE_ENEMY    = 0x00000200;
        constexpr uint32 REPLAY_TARGET_FLAG_GAMEOBJECT      = 0x00000800;
        constexpr uint32 REPLAY_TARGET_FLAG_TRADE_ITEM      = 0x00001000;
        constexpr uint32 REPLAY_TARGET_FLAG_STRING          = 0x00002000;
        constexpr uint32 REPLAY_TARGET_FLAG_CORPSE_ALLY     = 0x00008000;
        constexpr uint32 REPLAY_TARGET_FLAG_UNIT_MINIPET    = 0x00010000;
        constexpr uint32 REPLAY_TARGET_FLAG_DEST_TARGET     = 0x00040000;

        uint32 targetFlags = 0;
        if (!ReadUInt32(payload, pos, targetFlags))
            return false;

        // Matches SpellCastTargets::Write() / SpellTargetData serialization in this source.
        if (targetFlags & (REPLAY_TARGET_FLAG_UNIT | REPLAY_TARGET_FLAG_CORPSE_ALLY | REPLAY_TARGET_FLAG_GAMEOBJECT |
                           REPLAY_TARGET_FLAG_CORPSE_ENEMY | REPLAY_TARGET_FLAG_UNIT_MINIPET))
        {
            if (!RewritePackedGuidAt(payload, pos, match))
                return false;
        }

        if (targetFlags & (REPLAY_TARGET_FLAG_ITEM | REPLAY_TARGET_FLAG_TRADE_ITEM))
        {
            if (!RewritePackedGuidAt(payload, pos, match))
                return false;
        }

        if (targetFlags & REPLAY_TARGET_FLAG_SOURCE_LOCATION)
        {
            if (!RewritePackedGuidAt(payload, pos, match))
                return false;

            if (!HasRemaining(payload, pos, 3 * 4))
                return false;

            pos += 3 * 4;
        }

        if (targetFlags & REPLAY_TARGET_FLAG_DEST_LOCATION)
        {
            if (!RewritePackedGuidAt(payload, pos, match))
                return false;

            if (!HasRemaining(payload, pos, 3 * 4))
                return false;

            pos += 3 * 4;
        }

        if (targetFlags & REPLAY_TARGET_FLAG_STRING)
        {
            if (!SkipReplayCString(payload, pos))
                return false;
        }

        // This flag is followed by one uint8 at the very end of SpellCastData in this source.
        // No GUID lives there, so do not consume it here; SpellCastData appends it after cast-flag optional data.
        (void)REPLAY_TARGET_FLAG_DEST_TARGET;

        return true;
    }

    bool RewriteSpellCastDataGuids(std::vector<uint8>& payload, MatchRecord const& match, bool hasGoTargets)
    {
        constexpr uint8 REPLAY_SPELL_MISS_REFLECT = 11;

        std::vector<uint8> original = payload;
        size_t pos = 0;

        if (!RewritePackedGuidAt(payload, pos, match)) // CasterGUID; can be item guid
        {
            payload.swap(original);
            return false;
        }

        if (!RewritePackedGuidAt(payload, pos, match)) // CasterUnit; this is the actor guid
        {
            payload.swap(original);
            return false;
        }

        // CastID + SpellID + CastFlags + CastTime
        if (!HasRemaining(payload, pos, 1 + 4 + 4 + 4))
        {
            payload.swap(original);
            return false;
        }

        pos += 1 + 4 + 4 + 4;

        if (hasGoTargets)
        {
            uint8 hitCount = 0;
            if (!ReadUInt8(payload, pos, hitCount))
            {
                payload.swap(original);
                return false;
            }

            for (uint8 i = 0; i < hitCount; ++i)
            {
                if (!RewriteRawGuidAndAdvance(payload, pos, match))
                {
                    payload.swap(original);
                    return false;
                }
            }

            uint8 missCount = 0;
            if (!ReadUInt8(payload, pos, missCount))
            {
                payload.swap(original);
                return false;
            }

            for (uint8 i = 0; i < missCount; ++i)
            {
                if (!RewriteRawGuidAndAdvance(payload, pos, match))
                {
                    payload.swap(original);
                    return false;
                }

                uint8 missReason = 0;
                if (!ReadUInt8(payload, pos, missReason))
                {
                    payload.swap(original);
                    return false;
                }

                if (missReason == REPLAY_SPELL_MISS_REFLECT)
                {
                    if (!HasRemaining(payload, pos, 1))
                    {
                        payload.swap(original);
                        return false;
                    }

                    pos += 1;
                }
            }
        }

        if (!RewriteSpellTargetDataGuids(payload, pos, match))
        {
            payload.swap(original);
            return false;
        }

        return true;
    }

    void RewriteTwoPackedGuids(std::vector<uint8>& payload, MatchRecord const& match)
    {
        std::vector<uint8> original = payload;
        size_t pos = 0;

        if (!RewritePackedGuidAt(payload, pos, match) || !RewritePackedGuidAt(payload, pos, match))
            payload.swap(original);
    }

    void RewritePacketPackedGuidAfterUInt32(std::vector<uint8>& payload, MatchRecord const& match)
    {
        std::vector<uint8> original = payload;
        size_t pos = 4;

        if (!RewritePackedGuidAt(payload, pos, match))
            payload.swap(original);
    }

    void RewriteRawGuidPair(std::vector<uint8>& payload, MatchRecord const& match)
    {
        RewriteRawGuidAt(payload, 0, match);
        RewriteRawGuidAt(payload, 8, match);
    }

    void RewriteNonUpdatePacketGuids(uint16 opcode, std::vector<uint8>& payload, MatchRecord const& match)
    {
        // V10 and earlier used global byte replacement for both raw and packed player GUIDs.
        // That is unsafe for low player GUIDs, for example raw 0x4D is:
        //   4D 00 00 00 00 00 00 00
        // which can appear in update masks, field values, timestamps, or padding.
        //
        // V12 still avoids global replacement, but now rewrites the understood spell/combat packet layouts too.
        if (opcode == SMSG_MONSTER_MOVE)
        {
            // Probe V98 still showed:
            //   opcode=221 origPacked=0 origRaw=1 fakeRaw=0
            //
            // So the raw original actor GUID is not necessarily at offset 0 in this branch's SMSG_MONSTER_MOVE
            // layout. Rewrite every raw replay actor GUID in this packet. This is safe here because raw GUID
            // replacement is fixed-width 8 -> 8 bytes, and we only do it for SMSG_MONSTER_MOVE.
            uint32 rawReplacements = RewriteAllRawReplayActorGuids(payload, match);
            if (!rawReplacements)
                RewriteFirstPackedGuidIfReplayActor(payload, match);

            if (rawReplacements)
                TC_LOG_DEBUG("arena.replay", "Replay rewrote {} raw GUID leak(s) in SMSG_MONSTER_MOVE", rawReplacements);

            return;
        }

        if (IsMovementLikeOpcode(opcode))
        {
            RewriteFirstPackedGuidIfReplayActor(payload, match);
            return;
        }

        switch (opcode)
        {
            case SMSG_SPELL_START:
                RewriteSpellCastDataGuids(payload, match, false);
                return;
            case SMSG_SPELL_GO:
                RewriteSpellCastDataGuids(payload, match, true);
                return;
            case SMSG_SPELL_FAILURE:
            case SMSG_SPELL_FAILED_OTHER:
                // Kick/interrupt uses these packets to tell nearby clients to stop the cast visual.
                // Without rewriting the caster GUID, the stop applies to the original player GUID, not the fake replay actor,
                // so the fake actor can keep glowing hands for the rest of the replay.
                RewriteFirstPackedGuidIfReplayActorOrCounter(payload, match);
                return;
            case MSG_CHANNEL_START:
            case MSG_CHANNEL_UPDATE:
                // Channel start/update/clear layout starts with the packed unit GUID.
                // Especially important for MSG_CHANNEL_UPDATE time=0, which clears channel visuals.
                RewriteFirstPackedGuidIfReplayActorOrCounter(payload, match);
                return;
            case SMSG_ATTACK_START:
                RewriteRawGuidPair(payload, match);
                return;
            case SMSG_ATTACK_STOP:
                RewriteTwoPackedGuids(payload, match);
                return;
            case SMSG_ATTACKERSTATEUPDATE:
                RewritePacketPackedGuidAfterUInt32(payload, match); // attacker
                {
                    std::vector<uint8> original = payload;
                    size_t pos = 4;
                    if (RewritePackedGuidAt(payload, pos, match) && RewritePackedGuidAt(payload, pos, match))
                        return;

                    payload.swap(original);
                }
                return;
            case SMSG_SPELLNONMELEEDAMAGELOG:
            case SMSG_PERIODICAURALOG:
            case SMSG_SPELLHEALLOG:
            case SMSG_SPELLENERGIZELOG:
                RewriteTwoPackedGuids(payload, match);
                return;
            case SMSG_SPELLDAMAGESHIELD:
                RewriteRawGuidPair(payload, match);
                return;
            case SMSG_SPELLLOGEXECUTE:
            {
                RewriteFirstPackedGuidIfReplayActor(payload, match);
                uint32 replacements = RewriteAllPackedReplayActorGuidByteSequences(payload, match);
                if (replacements)
                    TC_LOG_DEBUG("arena.replay", "Replay rewrote {} packed GUID leak(s) in SMSG_SPELLLOGEXECUTE", replacements);
                return;
            }
            case SMSG_AURA_UPDATE:
            case SMSG_AURA_UPDATE_ALL:
            {
                if (!RewriteAuraUpdatePacketGuids(payload, match))
                {
                    // Keep playback intact if the aura layout is unexpected, but still try the safe old first-guid path.
                    RewriteFirstPackedGuidIfReplayActor(payload, match);
                    TC_LOG_DEBUG("arena.replay", "Replay aura GUID structural rewrite failed; used first-guid fallback opcode={}", opcode);
                }

                // Belt-and-suspenders: after the structural parse, replace any same-length packed replay actor GUID
                // that remains in the aura payload. This fixes optional caster GUIDs/layout variants without dropping
                // the aura packet.
                uint32 replacements = RewriteAllPackedReplayActorGuidByteSequences(payload, match);
                if (replacements)
                    TC_LOG_DEBUG("arena.replay", "Replay rewrote {} packed GUID leak(s) in aura update opcode={}", replacements, opcode);
                return;
            }
            case SMSG_SPELL_DELAYED:
            case SMSG_POWER_UPDATE:
            case SMSG_CANCEL_AUTO_REPEAT:
                RewriteFirstPackedGuidIfReplayActor(payload, match);
                return;
            case SMSG_EMOTE:
                RewriteRawGuidAt(payload, 4, match);
                return;
            case SMSG_AI_REACTION:
                RewriteFirstRawGuidIfReplayActor(payload, match);
                return;
            case SMSG_DESTROY_OBJECT:
            case SMSG_ARENA_UNIT_DESTROYED:
            {
                ObjectGuid originalActorGuid;
                if (FirstRawGuidIsOriginalReplayActor(payload, match, &originalActorGuid))
                {
                    // Do not replay destruction of arena participants as fake replay-player destruction.
                    // The replay stream can still contain later movement/combat/spell packets for that actor.
                    // Destroying the fake player and then updating/targeting it later can crash the 3.3.5 client.
                    TC_LOG_INFO("arena.replay", "Replay skipped actor destroy-like packet opcode={} originalGuid={} to preserve replay actor lifecycle",
                        opcode, originalActorGuid.GetRawValue());
                    payload.clear();
                    return;
                }

                RewriteFirstRawGuidIfReplayActor(payload, match);
                return;
            }
            default:
                return;
        }
    }

    bool ReplayActorShouldUseFriendlyGreenName(ReplayActor const& actor)
    {
        // Existing replay/addon convention uses team 67 as the green team.
        // User prefers this side to render friendly/green if the client allows it.
        return actor.Team == HORDE || actor.Team == 67;
    }

    uint32 ReplayFriendlyFactionTemplateForViewer(Player const* /*viewer*/)
    {
        // Use the explicit friendly template instead of the viewer faction. Using the viewer faction can
        // vary under GM / arena faction state and can make both sides appear green.
        return FACTION_FRIENDLY;
    }

    uint32 ReplayYellowFactionTemplateForActor(ReplayActor const& /*actor*/)
    {
        // FACTION_CREATURE is neutral/yellow to normal players in 3.3.5.
        // Force non-green replay actors back to this so recorded player faction updates cannot turn both teams green.
        return FACTION_CREATURE;
    }

    uint32 ReplayNameColorFactionTemplateForActor(Player const* viewer, ReplayActor const& actor)
    {
        return ReplayActorShouldUseFriendlyGreenName(actor)
            ? ReplayFriendlyFactionTemplateForViewer(viewer)
            : ReplayYellowFactionTemplateForActor(actor);
    }

    uint32 ReplayGreenNameUnitBytes2ForActor(ReplayActor const& actor, uint32 originalBytes2)
    {
        if (!ReplayActorShouldUseFriendlyGreenName(actor))
            return originalBytes2;

        // Clear PvP/FFA display bits from UNIT_FIELD_BYTES_2.
        // Red worked by forcing these bits on; green is the friendly/non-hostile counterpart.
        uint32 shift = uint32(UNIT_BYTES_2_OFFSET_PVP_FLAG) * 8u;
        uint32 clearMask = ~(0xFFu << shift);

        return originalBytes2 & clearMask;
    }

    uint32 ReplayGreenNameUnitFlagsForActor(ReplayActor const& actor, uint32 originalFlags)
    {
        if (!ReplayActorShouldUseFriendlyGreenName(actor))
            return originalFlags;

        uint32 flags = originalFlags;
        flags &= ~UNIT_FLAG_NON_ATTACKABLE;
        flags &= ~UNIT_FLAG_PACIFIED;
        flags &= ~UNIT_FLAG_IMMUNE_TO_PC;
        return flags;
    }

    uint32 ReplayGreenNamePlayerFlagsForActor(ReplayActor const& actor, uint32 originalFlags)
    {
        if (!ReplayActorShouldUseFriendlyGreenName(actor))
            return originalFlags;

        uint32 flags = originalFlags;
        flags &= ~PLAYER_FLAGS_IN_PVP;
        flags &= ~PLAYER_FLAGS_CONTESTED_PVP;
        return flags;
    }

    bool ReplayUpdateFieldIsSafeForRemoteReplayActor(uint32 fieldIndex)
    {
        // The replay recorder can capture OWNER/PRIVATE update fields from a real player.
        // Replaying those fields onto fake remote Player objects can crash the 3.3.5 client.
        //
        // Keep only fields that a normal remote viewer should be allowed to see.
        // This mirrors the public/safe portions of UpdateFields.h for 3.3.5a.

        // Object fields.
        if (fieldIndex < OBJECT_END)
            return fieldIndex != OBJECT_FIELD_PADDING;

        // Unit fields.
        if (fieldIndex < UNIT_END)
        {
            // Private GUID/owner-only fields.
            if (fieldIndex == UNIT_FIELD_CRITTER || fieldIndex == UNIT_FIELD_CRITTER + 1)
                return false;

            // Owner/private power regen.
            if (fieldIndex >= UNIT_FIELD_POWER_REGEN_FLAT_MODIFIER && fieldIndex < UNIT_FIELD_LEVEL)
                return false;

            if (fieldIndex == UNIT_FIELD_RANGEDATTACKTIME)
                return false;

            // Owner/private damage fields.
            if (fieldIndex >= UNIT_FIELD_MINDAMAGE && fieldIndex <= UNIT_FIELD_MAXOFFHANDDAMAGE)
                return false;

            if (fieldIndex == UNIT_FIELD_PETEXPERIENCE || fieldIndex == UNIT_FIELD_PETNEXTLEVELEXP)
                return false;

            // Owner/private stats and resistances.
            if (fieldIndex >= UNIT_FIELD_STAT0 && fieldIndex < UNIT_FIELD_BASE_MANA)
                return false;

            if (fieldIndex == UNIT_FIELD_BASE_HEALTH)
                return false;

            // Owner/private attack power, ranged attack power, power cost, modifiers.
            if (fieldIndex >= UNIT_FIELD_ATTACK_POWER && fieldIndex <= UNIT_FIELD_MAXHEALTHMODIFIER)
                return false;

            if (fieldIndex == UNIT_FIELD_PADDING)
                return false;

            return true;
        }

        // Public player fields visible to remote clients.
        if (fieldIndex >= PLAYER_DUEL_ARBITER && fieldIndex <= PLAYER_GUILD_TIMESTAMP)
            return true;

        if (fieldIndex >= PLAYER_VISIBLE_ITEM_1_ENTRYID && fieldIndex <= PLAYER_FAKE_INEBRIATION)
            return true;

        return false;
    }

    struct ReplayUpdateFieldValue
    {
        uint32 FieldIndex = 0;
        uint32 Value = 0;
    };

    void AppendUInt32LE(std::vector<uint8>& out, uint32 value)
    {
        out.push_back(uint8(value & 0xFF));
        out.push_back(uint8((value >> 8) & 0xFF));
        out.push_back(uint8((value >> 16) & 0xFF));
        out.push_back(uint8((value >> 24) & 0xFF));
    }

    void RewriteTargetGuidInKeptValues(std::vector<ReplayUpdateFieldValue>& keptValues, MatchRecord const& match, ObjectGuid blockGuid)
    {
        size_t lowIndex = std::numeric_limits<size_t>::max();
        size_t highIndex = std::numeric_limits<size_t>::max();
        uint32 low = 0;
        uint32 high = 0;

        for (size_t i = 0; i < keptValues.size(); ++i)
        {
            if (keptValues[i].FieldIndex == UNIT_FIELD_TARGET)
            {
                lowIndex = i;
                low = keptValues[i].Value;
            }
            else if (keptValues[i].FieldIndex == UNIT_FIELD_TARGET + 1)
            {
                highIndex = i;
                high = keptValues[i].Value;
            }
        }

        if (lowIndex == std::numeric_limits<size_t>::max() || highIndex == std::numeric_limits<size_t>::max())
            return;

        ObjectGuid originalTarget(uint64(low) | (uint64(high) << 32));
        if (ReplayActor const* targetActor = FindReplayActorByOriginalGuidOrCounter(match, originalTarget))
        {
            uint64 targetFakeRaw = targetActor->FakeGuid.GetRawValue();
            keptValues[lowIndex].Value = uint32(targetFakeRaw & 0xFFFFFFFFu);
            keptValues[highIndex].Value = uint32((targetFakeRaw >> 32) & 0xFFFFFFFFu);

            TC_LOG_DEBUG("arena.replay", "Replay target GUID rewrite owner={} originalTarget={} fakeTarget={}",
                blockGuid.ToString(), originalTarget.ToString(), targetActor->FakeGuid.ToString());
        }
    }

    // Releasing spirit (Player::BuildPlayerRepop) turns a dead body into a ghost:
    // PLAYER_FLAGS_GHOST, 1 health, a wisp display for a night elf. The living on the
    // other team never see that ghost, and the replay viewer should not either, yet a
    // recorder on the ghost's own team does, so the recording follows it. While a
    // participant is released none of that reaches the viewer: the body stays dead where
    // it fell until a block shows them alive (no ghost flag) again.
    //
    // `released` tracks it across packets; `isCreate` says the values are a create
    // block's, which carries every field that is set, so no PLAYER_FLAGS means alive.
    void HideReleasedReplayActorGhost(ReplayActor const& actor, std::vector<ReplayUpdateFieldValue>& values,
        std::unordered_set<uint64>& released, bool isCreate)
    {
        uint64 const raw = actor.OriginalGuid.GetRawValue();
        bool isReleased = released.count(raw) != 0;

        auto flags = std::find_if(values.begin(), values.end(),
            [](ReplayUpdateFieldValue const& value) { return value.FieldIndex == PLAYER_FLAGS; });

        if (flags != values.end())
            isReleased = (flags->Value & PLAYER_FLAGS_GHOST) != 0;
        else if (isCreate)
            isReleased = false;

        if (!isReleased)
        {
            released.erase(raw);
            return;
        }

        released.insert(raw);

        if (flags != values.end())
            flags->Value &= ~uint32(PLAYER_FLAGS_GHOST);

        values.erase(std::remove_if(values.begin(), values.end(), [](ReplayUpdateFieldValue const& value)
        {
            return value.FieldIndex == UNIT_FIELD_HEALTH || value.FieldIndex == UNIT_FIELD_DISPLAYID;
        }), values.end());
    }

    bool PatchUpdateValuesBlock(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match, ObjectGuid blockGuid,
        std::unordered_set<uint64>* released = nullptr, bool isCreate = false)
    {
        size_t blockPayloadStart = pos;

        uint8 blockCount = 0;
        if (!ReadUInt8(payload, pos, blockCount))
            return false;

        std::vector<uint32> masks;
        masks.reserve(blockCount);

        for (uint8 i = 0; i < blockCount; ++i)
        {
            uint32 mask = 0;
            if (!ReadUInt32(payload, pos, mask))
                return false;

            masks.push_back(mask);
        }

        ReplayActor const* actor = FindReplayActorByOriginalGuidOrCounter(match, blockGuid);
        if (actor && (actor->Name == "Ago" || actor->Name == "ago" || actor->Name == "AGO"))
        {
            TC_LOG_ERROR("arena.replay",
                "REPLAY_V112 Ago VALUES block owner originalGuid={} fakeGuid={} blockPayloadStart={}",
                actor->OriginalGuid.GetRawValue(), actor->FakeGuid.GetRawValue(), uint32(blockPayloadStart));
        }

        uint64 fakeRaw = actor ? actor->FakeGuid.GetRawValue() : 0;
        uint32 fakeLow = uint32(fakeRaw & 0xFFFFFFFFu);
        uint32 fakeHigh = uint32((fakeRaw >> 32) & 0xFFFFFFFFu);

        std::vector<ReplayUpdateFieldValue> keptValues;
        keptValues.reserve(32);
        uint32 removedPrivateFields = 0;

        for (uint32 block = 0; block < masks.size(); ++block)
        {
            uint32 mask = masks[block];

            for (uint8 bit = 0; bit < 32; ++bit)
            {
                if (!(mask & (uint32(1) << bit)))
                    continue;

                if (!HasRemaining(payload, pos, 4))
                    return false;

                uint32 fieldIndex = block * 32 + bit;
                uint32 value =
                    uint32(payload[pos]) |
                    (uint32(payload[pos + 1]) << 8) |
                    (uint32(payload[pos + 2]) << 16) |
                    (uint32(payload[pos + 3]) << 24);

                pos += 4;

                // If this VALUES block belongs to a replay actor, never send owner/private fields to the
                // replay spectator's client as if they were public remote-player fields.
                if (actor && !ReplayUpdateFieldIsSafeForRemoteReplayActor(fieldIndex))
                {
                    ++removedPrivateFields;
                    continue;
                }

                if (actor)
                {
                    if (fieldIndex == OBJECT_FIELD_GUID)
                        value = fakeLow;
                    else if (fieldIndex == OBJECT_FIELD_GUID + 1)
                        value = fakeHigh;
                    else if (fieldIndex == UNIT_FIELD_FACTIONTEMPLATE)
                        value = ReplayNameColorFactionTemplateForActor(nullptr, *actor);
                    else if (fieldIndex == UNIT_FIELD_BYTES_2)
                    {
                        uint32 patched = ReplayGreenNameUnitBytes2ForActor(*actor, value);
                        if (patched != value)
                            TC_LOG_DEBUG("arena.replay", "Replay green-name UNIT_FIELD_BYTES_2 rewrite fake={} team={} old={} new={}",
                                actor->FakeGuid.ToString(), actor->Team, value, patched);
                        value = patched;
                    }
                    else if (fieldIndex == UNIT_FIELD_FLAGS)
                        value = ReplayGreenNameUnitFlagsForActor(*actor, value);
                    else if (fieldIndex == PLAYER_FLAGS)
                        value = ReplayGreenNamePlayerFlagsForActor(*actor, value);
                }

                keptValues.push_back({ fieldIndex, value });
            }
        }

        if (actor && released)
            HideReleasedReplayActorGhost(*actor, keptValues, *released, isCreate);

        RewriteTargetGuidInKeptValues(keptValues, match, blockGuid);

        std::vector<uint32> newMasks;
        if (!keptValues.empty())
        {
            uint32 highestField = keptValues.back().FieldIndex;
            newMasks.assign((highestField / 32) + 1, 0);

            for (ReplayUpdateFieldValue const& kept : keptValues)
                newMasks[kept.FieldIndex / 32] |= (uint32(1) << (kept.FieldIndex % 32));
        }

        if (newMasks.size() > 0xFF)
            return false;

        std::vector<uint8> rebuilt;
        rebuilt.reserve(1 + newMasks.size() * 4 + keptValues.size() * 4);
        rebuilt.push_back(uint8(newMasks.size()));

        for (uint32 mask : newMasks)
            AppendUInt32LE(rebuilt, mask);

        for (ReplayUpdateFieldValue const& kept : keptValues)
            AppendUInt32LE(rebuilt, kept.Value);

        size_t blockPayloadEnd = pos;
        payload.erase(payload.begin() + blockPayloadStart, payload.begin() + blockPayloadEnd);
        payload.insert(payload.begin() + blockPayloadStart, rebuilt.begin(), rebuilt.end());
        pos = blockPayloadStart + rebuilt.size();

        if (actor && removedPrivateFields)
        {
            TC_LOG_ERROR("arena.replay", "REPLAY_V112 stripped {} owner/private update field(s) from replay actor VALUES block name='{}' originalGuid={} fakeGuid={} keptFields={} newMaskBlocks={}",
                removedPrivateFields,
                actor->Name,
                actor->OriginalGuid.GetRawValue(),
                actor->FakeGuid.GetRawValue(),
                uint32(keptValues.size()),
                uint32(newMasks.size()));
        }

        if (actor && (actor->Name == "Ago" || actor->Name == "ago" || actor->Name == "AGO"))
        {
            TC_LOG_ERROR("arena.replay",
                "REPLAY_V112 Ago VALUES rewritten keptFields={} newMaskBlocks={} removedPrivate={}",
                uint32(keptValues.size()), uint32(newMasks.size()), removedPrivateFields);
        }

        return true;
    }


    bool SkipMovementCreateData(std::vector<uint8>& payload, size_t& pos, MatchRecord const& match, ObjectGuid blockGuid, uint8 objectTypeId = 0xFF)
    {
        // Mirrored from Object::BuildMovementUpdate().
        // This is intentionally conservative: if the layout looks unsafe, return false and leave the packet alone
        // rather than shifting bytes or making the client parse garbage.
        constexpr uint8 REPLAY_TYPEID_PLAYER = 4;

        constexpr uint16 REPLAY_UPDATEFLAG_SELF = 0x0001;
        constexpr uint16 REPLAY_UPDATEFLAG_TRANSPORT = 0x0002;
        constexpr uint16 REPLAY_UPDATEFLAG_HAS_TARGET = 0x0004;
        constexpr uint16 REPLAY_UPDATEFLAG_UNKNOWN = 0x0008;
        constexpr uint16 REPLAY_UPDATEFLAG_LOWGUID = 0x0010;
        constexpr uint16 REPLAY_UPDATEFLAG_LIVING = 0x0020;
        constexpr uint16 REPLAY_UPDATEFLAG_STATIONARY_POSITION = 0x0040;
        constexpr uint16 REPLAY_UPDATEFLAG_VEHICLE = 0x0080;
        constexpr uint16 REPLAY_UPDATEFLAG_POSITION = 0x0100;
        constexpr uint16 REPLAY_UPDATEFLAG_ROTATION = 0x0200;

        constexpr uint32 REPLAY_MOVEMENTFLAG_ONTRANSPORT = 0x00000200;
        constexpr uint32 REPLAY_MOVEMENTFLAG_FALLING = 0x00001000;
        constexpr uint32 REPLAY_MOVEMENTFLAG_SWIMMING = 0x00200000;
        constexpr uint32 REPLAY_MOVEMENTFLAG_FLYING = 0x02000000;
        constexpr uint32 REPLAY_MOVEMENTFLAG_SPLINE_ELEVATION = 0x04000000;
        constexpr uint32 REPLAY_MOVEMENTFLAG_SPLINE_ENABLED = 0x08000000;
        constexpr uint16 REPLAY_MOVEMENTFLAG2_ALWAYS_ALLOW_PITCHING = 0x0020;
        constexpr uint16 REPLAY_MOVEMENTFLAG2_INTERPOLATED_MOVEMENT = 0x0400;

        size_t flagsPos = pos;
        uint16 flags = 0;
        if (!ReadUInt16(payload, pos, flags))
            return false;

        bool clearedSelfFromPlayerCreate = false;

        // Packets recorded from a player's own session can have UPDATEFLAG_SELF on that player's create block.
        // During replay that actor is NOT the active client player, so leaving SELF set can make WoW treat a
        // replay ghost as the local player object and explode while parsing the create block.
        //
        // Important player-specific detail from Object::BuildMovementUpdate():
        // if TYPEID_PLAYER and UPDATEFLAG_LOWGUID are present, the payload is:
        //   self player create:     0x0000002F
        //   non-self player create: 0x00000008
        //
        // V9 cleared the SELF bit but left the lowguid payload as 0x2F. That can make player ghosts invalid
        // while normal units/pets still render. V10 also patches that LOWGUID payload to 0x08 below.
        if ((flags & REPLAY_UPDATEFLAG_SELF) && objectTypeId == REPLAY_TYPEID_PLAYER && IsReplayActorGuid(match, blockGuid))
        {
            flags &= ~REPLAY_UPDATEFLAG_SELF;
            WriteUInt16(payload, flagsPos, flags);
            clearedSelfFromPlayerCreate = true;
        }

        if (flags & REPLAY_UPDATEFLAG_LIVING)
        {
            size_t movementStart = pos;

            uint32 movementFlags = 0;
            uint16 extraMovementFlags = 0;

            if (!ReadUInt32(payload, pos, movementFlags))
                return false;

            if (!ReadUInt16(payload, pos, extraMovementFlags))
                return false;

            // time + x/y/z/o
            if (!HasRemaining(payload, pos, 4 + 16))
                return false;

            pos += 4 + 16;

            if (movementFlags & REPLAY_MOVEMENTFLAG_ONTRANSPORT)
            {
                if (!RewritePackedGuidAtResize(payload, pos, match))
                    return false;

                // transport x/y/z/o + transport time + transport seat
                if (!HasRemaining(payload, pos, 16 + 4 + 1))
                    return false;

                pos += 16 + 4 + 1;

                if (extraMovementFlags & REPLAY_MOVEMENTFLAG2_INTERPOLATED_MOVEMENT)
                {
                    if (!HasRemaining(payload, pos, 4))
                        return false;

                    pos += 4;
                }
            }

            if ((movementFlags & (REPLAY_MOVEMENTFLAG_SWIMMING | REPLAY_MOVEMENTFLAG_FLYING)) ||
                (extraMovementFlags & REPLAY_MOVEMENTFLAG2_ALWAYS_ALLOW_PITCHING))
            {
                if (!HasRemaining(payload, pos, 4))
                    return false;

                pos += 4;
            }

            // fall time
            if (!HasRemaining(payload, pos, 4))
                return false;

            pos += 4;

            if (movementFlags & REPLAY_MOVEMENTFLAG_FALLING)
            {
                if (!HasRemaining(payload, pos, 16))
                    return false;

                pos += 16;
            }

            if (movementFlags & REPLAY_MOVEMENTFLAG_SPLINE_ELEVATION)
            {
                if (!HasRemaining(payload, pos, 4))
                    return false;

                pos += 4;
            }

            // walk/run/runback/swim/swimback/flight/flightback/turn/pitch
            if (!HasRemaining(payload, pos, 9 * 4))
                return false;

            pos += 9 * 4;

            // Arena player create packets should not have a server-side spline create block. If they do,
            // parsing it here without a full MoveSpline parser is unsafe, so stop and leave the packet unchanged.
            if (movementFlags & REPLAY_MOVEMENTFLAG_SPLINE_ENABLED)
            {
                TC_LOG_ERROR("arena.replay", "Replay update-object parser refused spline-enabled movement block guid={} movementStart={}",
                    blockGuid.GetRawValue(), uint32(movementStart));
                return false;
            }
        }
        else
        {
            if (flags & REPLAY_UPDATEFLAG_POSITION)
            {
                if (!RewritePackedGuidAtResize(payload, pos, match))
                    return false;

                // position x/y/z + transport-or-absolute x/y/z + orientation + corpse orientation/zero
                if (!HasRemaining(payload, pos, 3 * 4 + 3 * 4 + 4 + 4))
                    return false;

                pos += 3 * 4 + 3 * 4 + 4 + 4;
            }
            else if (flags & REPLAY_UPDATEFLAG_STATIONARY_POSITION)
            {
                if (!HasRemaining(payload, pos, 4 * 4))
                    return false;

                pos += 4 * 4;
            }
        }

        if (flags & REPLAY_UPDATEFLAG_UNKNOWN)
        {
            if (!HasRemaining(payload, pos, 4))
                return false;

            pos += 4;
        }

        if (flags & REPLAY_UPDATEFLAG_LOWGUID)
        {
            if (!HasRemaining(payload, pos, 4))
                return false;

            if (clearedSelfFromPlayerCreate)
            {
                // Object::BuildMovementUpdate() writes 0x2F for self player creates and 0x08 for non-self
                // player creates. Since this replay actor is now a non-self ghost, patch the payload too.
                WriteUInt32(payload, pos, 0x00000008);
            }

            pos += 4;
        }

        if (flags & REPLAY_UPDATEFLAG_HAS_TARGET)
        {
            if (!RewritePackedGuidAtResize(payload, pos, match))
                return false;
        }

        if (flags & REPLAY_UPDATEFLAG_TRANSPORT)
        {
            if (!HasRemaining(payload, pos, 4))
                return false;

            pos += 4;
        }

        if (flags & REPLAY_UPDATEFLAG_VEHICLE)
        {
            if (!HasRemaining(payload, pos, 8))
                return false;

            pos += 8;
        }

        if (flags & REPLAY_UPDATEFLAG_ROTATION)
        {
            if (!HasRemaining(payload, pos, 8))
                return false;

            pos += 8;
        }

        return true;
    }

    bool RewriteUpdateObjectPayloadBlocks(std::vector<uint8>& payload, MatchRecord const& match, size_t pos, uint32 blockCount, char const* layoutName, size_t& endPos,
        std::unordered_set<uint64>* released = nullptr)
    {
        constexpr uint8 REPLAY_UPDATETYPE_VALUES = 0;
        constexpr uint8 REPLAY_UPDATETYPE_MOVEMENT = 1;
        constexpr uint8 REPLAY_UPDATETYPE_CREATE_OBJECT = 2;
        constexpr uint8 REPLAY_UPDATETYPE_CREATE_OBJECT2 = 3;
        constexpr uint8 REPLAY_UPDATETYPE_OUT_OF_RANGE_OBJECTS = 4;
        constexpr uint8 REPLAY_UPDATETYPE_NEAR_OBJECTS = 5;

        for (uint32 block = 0; block < blockCount; ++block)
        {
            uint8 updateType = 0;
            if (!ReadUInt8(payload, pos, updateType))
            {
                TC_LOG_DEBUG("arena.replay", "Replay update-object {} parser failed reading updateType block={}/{} pos={}",
                    layoutName ? layoutName : "unknown", block, blockCount, uint32(pos));
                return false;
            }

            if (updateType == REPLAY_UPDATETYPE_OUT_OF_RANGE_OBJECTS || updateType == REPLAY_UPDATETYPE_NEAR_OBJECTS)
            {
                size_t const countPos = pos;
                uint32 guidCount = 0;
                if (!ReadUInt32(payload, pos, guidCount))
                    return false;

                uint32 keptCount = 0;
                for (uint32 i = 0; i < guidCount; ++i)
                {
                    size_t const guidPos = pos;
                    ObjectGuid guid;
                    if (!ReadPackedGuid(payload, pos, guid))
                        return false;

                    // A participant leaves a recorder's sight when they stealth, vanish or
                    // release spirit, and the viewer keeps them, as with SMSG_DESTROY_OBJECT
                    // (RewriteNonUpdatePacketGuids): replay actors live the whole replay.
                    if (updateType == REPLAY_UPDATETYPE_OUT_OF_RANGE_OBJECTS && FindReplayActorByOriginalGuid(match, guid))
                    {
                        payload.erase(payload.begin() + guidPos, payload.begin() + pos);
                        pos = guidPos;
                        continue;
                    }

                    pos = guidPos;
                    if (!RewritePackedGuidAtResize(payload, pos, match, &guid))
                        return false;

                    ++keptCount;
                }

                if (keptCount != guidCount)
                    WriteUInt32(payload, countPos, keptCount);

                continue;
            }

            if (updateType > REPLAY_UPDATETYPE_NEAR_OBJECTS)
            {
                TC_LOG_DEBUG("arena.replay", "Replay update-object {} parser saw invalid updateType={} block={}/{} pos={}",
                    layoutName ? layoutName : "unknown", uint32(updateType), block, blockCount, uint32(pos));
                return false;
            }

            ObjectGuid blockGuid;
            if (!RewritePackedGuidAtResize(payload, pos, match, &blockGuid))
                return false;

            switch (updateType)
            {
                case REPLAY_UPDATETYPE_VALUES:
                {
                    if (!PatchUpdateValuesBlock(payload, pos, match, blockGuid, released, false))
                        return false;

                    break;
                }
                case REPLAY_UPDATETYPE_MOVEMENT:
                {
                    if (!SkipMovementCreateData(payload, pos, match, blockGuid))
                        return false;

                    break;
                }
                case REPLAY_UPDATETYPE_CREATE_OBJECT:
                case REPLAY_UPDATETYPE_CREATE_OBJECT2:
                {
                    uint8 objectTypeId = 0;
                    if (!ReadUInt8(payload, pos, objectTypeId))
                        return false;

                    if (!SkipMovementCreateData(payload, pos, match, blockGuid, objectTypeId))
                        return false;

                    if (!PatchUpdateValuesBlock(payload, pos, match, blockGuid, released, true))
                        return false;

                    break;
                }
                default:
                    return false;
            }
        }

        endPos = pos;
        return true;
    }

    bool TryRewriteUpdateObjectPayloadLayout(std::vector<uint8> const& originalPayload, MatchRecord const& match, bool hasHeaderByte, std::vector<uint8>& rewritten, size_t& endPos,
        std::unordered_set<uint64>* released = nullptr)
    {
        rewritten = originalPayload;
        endPos = 0;

        size_t pos = 0;
        uint32 blockCount = 0;

        if (!ReadUInt32(rewritten, pos, blockCount))
            return false;

        if (hasHeaderByte)
        {
            uint8 transportOrMapHeader = 0;
            if (!ReadUInt8(rewritten, pos, transportOrMapHeader))
                return false;

            // In 3.3.5 update-object packets this byte is normally 0/1. Be conservative so we don't
            // accidentally treat a normal no-header VALUES packet as a header-layout packet.
            if (transportOrMapHeader > 1)
                return false;
        }

        char const* layoutName = hasHeaderByte ? "with-header-byte" : "no-header-byte";
        if (!RewriteUpdateObjectPayloadBlocks(rewritten, match, pos, blockCount, layoutName, endPos, released))
            return false;

        if (endPos != rewritten.size())
        {
            TC_LOG_DEBUG("arena.replay", "Replay update-object {} parser rejected because endPos={} size={} blockCount={}",
                layoutName, uint32(endPos), uint32(rewritten.size()), blockCount);
            return false;
        }

        return true;
    }

    bool RewriteUpdateObjectPayload(std::vector<uint8>& payload, MatchRecord const& match, std::unordered_set<uint64>* released = nullptr)
    {
        // 3.3.5 update-object payloads are annoyingly easy to misparse across branches:
        //
        //   layout A: uint32 blockCount;             blocks...
        //   layout B: uint32 blockCount; uint8 unk; blocks...
        //
        // The deterministic crash packet started:
        //
        //   04 00 00 00 00 01 be ...
        //
        // Treating byte 4 as UPDATETYPE_VALUES corrupts the stream if it is actually the extra header byte.
        // Treating byte 5 as the first update type corrupts no-header packets.
        //
        // So v107 tries both layouts on copies and only accepts a rewrite that consumes the entire payload.
        // Prefer the header layout when it parses cleanly, because the crash packet has exactly the ambiguous
        // 04 00 00 00 00 prefix.
        std::vector<uint8> rewritten;
        size_t endPos = 0;

        // Each layout attempt tracks releases on its own copy; only the one that
        // parses is kept.
        std::unordered_set<uint64> releasedAttempt;
        std::unordered_set<uint64>* attempt = released ? &releasedAttempt : nullptr;

        if (released)
            releasedAttempt = *released;

        if (TryRewriteUpdateObjectPayloadLayout(payload, match, false, rewritten, endPos, attempt))
        {
            payload.swap(rewritten);
            if (released)
                released->swap(releasedAttempt);
            TC_LOG_DEBUG("arena.replay", "Replay update-object used no-header-byte layout size={}", uint32(payload.size()));
            return true;
        }

        if (released)
            releasedAttempt = *released;

        if (TryRewriteUpdateObjectPayloadLayout(payload, match, true, rewritten, endPos, attempt))
        {
            payload.swap(rewritten);
            if (released)
                released->swap(releasedAttempt);
            TC_LOG_DEBUG("arena.replay", "Replay update-object used with-header-byte layout size={}", uint32(payload.size()));
            return true;
        }

        TC_LOG_ERROR("arena.replay", "Replay update-object parser failed both layouts size={}", uint32(payload.size()));
        return false;
    }


    bool RewriteCompressedUpdateObjectPayload(std::vector<uint8>& payload, MatchRecord const& match)
    {
        if (payload.size() < 4)
            return false;

        uint32 uncompressedSize =
            uint32(payload[0]) |
            (uint32(payload[1]) << 8) |
            (uint32(payload[2]) << 16) |
            (uint32(payload[3]) << 24);

        if (!uncompressedSize || uncompressedSize > 16 * 1024 * 1024)
            return false;

        std::vector<uint8> decompressed(uncompressedSize);
        uLongf actualSize = uncompressedSize;

        int zResult = uncompress(decompressed.data(), &actualSize, payload.data() + 4, uLong(payload.size() - 4));
        if (zResult != Z_OK || actualSize != uncompressedSize)
        {
            TC_LOG_DEBUG("arena.replay", "Replay compressed update rewrite skipped: zlib result={} expected={} actual={} payload={}",
                zResult, uncompressedSize, uint32(actualSize), uint32(payload.size()));
            return false;
        }

        if (!RewriteUpdateObjectPayload(decompressed, match))
        {
            TC_LOG_ERROR("arena.replay", "Replay compressed update parser failed; sending original packet without GUID rewrite");
            return false;
        }


        // V11 rewrites update-object packets structurally. It does not do global raw/packed GUID replacement.
        // Therefore the uncompressed update-object size must stay stable. Keep this explicit so any future bad
        // rewrite is visible in logs instead of silently crashing the client.
        uint32 const rewrittenUncompressedSize = uint32(decompressed.size());
        if (rewrittenUncompressedSize != uncompressedSize)
        {
            TC_LOG_ERROR("arena.replay", "Replay compressed update changed uncompressed size old={} new={}; refusing rewrite",
                uncompressedSize, rewrittenUncompressedSize);
            return false;
        }

        uLongf compressedBound = compressBound(uLong(decompressed.size()));
        std::vector<uint8> compressed(compressedBound);

        zResult = compress2(compressed.data(), &compressedBound, decompressed.data(), uLong(decompressed.size()), Z_BEST_SPEED);
        if (zResult != Z_OK)
        {
            TC_LOG_DEBUG("arena.replay", "Replay compressed update recompress failed: zlib result={}", zResult);
            return false;
        }

        compressed.resize(compressedBound);

        payload.clear();
        payload.reserve(4 + compressed.size());
        payload.push_back(uint8(rewrittenUncompressedSize & 0xFF));
        payload.push_back(uint8((rewrittenUncompressedSize >> 8) & 0xFF));
        payload.push_back(uint8((rewrittenUncompressedSize >> 16) & 0xFF));
        payload.push_back(uint8((rewrittenUncompressedSize >> 24) & 0xFF));
        payload.insert(payload.end(), compressed.begin(), compressed.end());
        return true;
    }


    
    bool RewriteCompressedUpdateObjectPayloadToUncompressed(std::vector<uint8>& payload, MatchRecord const& match,
        std::unordered_set<uint64>* released = nullptr)
    {
        if (payload.size() < 4)
            return false;

        uint32 uncompressedSize =
            uint32(payload[0]) |
            (uint32(payload[1]) << 8) |
            (uint32(payload[2]) << 16) |
            (uint32(payload[3]) << 24);

        if (!uncompressedSize || uncompressedSize > 16 * 1024 * 1024)
            return false;

        std::vector<uint8> decompressed(uncompressedSize);
        uLongf actualSize = uncompressedSize;

        int zResult = uncompress(decompressed.data(), &actualSize, payload.data() + 4, uLong(payload.size() - 4));
        if (zResult != Z_OK || actualSize != uncompressedSize)
        {
            TC_LOG_ERROR("arena.replay", "REPLAY_V104 compressed update decompress failed zlib={} expected={} actual={} rawSize={}",
                zResult, uncompressedSize, uint32(actualSize), uint32(payload.size()));
            return false;
        }

        if (!RewriteUpdateObjectPayload(decompressed, match, released))
        {
            TC_LOG_ERROR("arena.replay", "REPLAY_V104 compressed update parser failed after decompress; skipping compressed update rawSize={} uncompressedSize={}",
                uint32(payload.size()), uncompressedSize);
            return false;
        }

        payload.swap(decompressed);
        return true;
    }

size_t CountBytes(std::vector<uint8> const& payload, std::vector<uint8> const& needle)
    {
        if (needle.empty())
            return 0;

        size_t count = 0;
        auto it = payload.begin();
        while (it != payload.end())
        {
            it = std::search(it, payload.end(), needle.begin(), needle.end());
            if (it == payload.end())
                break;

            ++count;
            ++it;
        }

        return count;
    }

    size_t CountActorGuidHitsInPayload(std::vector<uint8> const& payload, MatchRecord const& match)
    {
        size_t hits = 0;
        for (ReplayActor const& actor : match.Actors)
        {
            uint64 original = actor.OriginalGuid.GetRawValue();
            if (!original)
                continue;

            hits += CountBytes(payload, ToRawGuidBytes(original));
            hits += CountBytes(payload, ToPackedGuidBytes(original));
        }

        return hits;
    }

    bool ExtractCompressedUpdatePayloadBytes(std::vector<uint8> const& payload, std::vector<uint8>& decompressed)
    {
        decompressed.clear();

        if (payload.size() < 4)
            return false;

        uint32 uncompressedSize =
            uint32(payload[0]) |
            (uint32(payload[1]) << 8) |
            (uint32(payload[2]) << 16) |
            (uint32(payload[3]) << 24);

        if (!uncompressedSize || uncompressedSize > 16 * 1024 * 1024)
            return false;

        decompressed.assign(uncompressedSize, 0);
        uLongf actualSize = uncompressedSize;
        int zResult = uncompress(decompressed.data(), &actualSize, payload.data() + 4, uLong(payload.size() - 4));
        if (zResult != Z_OK || actualSize != uncompressedSize)
        {
            decompressed.clear();
            return false;
        }

        return true;
    }

    bool PacketPayloadContainsOriginalActorGuid(uint16 opcode, std::vector<uint8> const& payload, MatchRecord const& match)
    {
        if (opcode == SMSG_COMPRESSED_UPDATE_OBJECT)
        {
            std::vector<uint8> decompressed;
            if (!ExtractCompressedUpdatePayloadBytes(payload, decompressed))
                return false;

            return CountActorGuidHitsInPayload(decompressed, match) > 0;
        }

        return CountActorGuidHitsInPayload(payload, match) > 0;
    }

    bool ExtractCompressedUpdatePayloadForAudit(WorldPacket const& packet, std::vector<uint8>& decompressed)
    {
        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        return ExtractCompressedUpdatePayloadBytes(payload, decompressed);
    }

    struct ReplayAudit
    {
        uint32 UpdatePackets = 0;
        uint32 CompressedUpdatePackets = 0;
        uint32 AuraPackets = 0;
        uint32 AuraUpdatePackets = 0;
        uint32 AuraUpdateAllPackets = 0;
        uint32 ZeroTimeUpdatePackets = 0;
        uint32 ActorGuidHits = 0;
        uint32 ZeroTimeActorGuidHits = 0;
    };

    ReplayAudit BuildReplayAudit(MatchRecord const& match)
    {
        ReplayAudit audit;

        for (PacketRecord const& frame : match.Packets)
        {
            if (frame.Packet.GetOpcode() == SMSG_AURA_UPDATE)
            {
                ++audit.AuraPackets;
                ++audit.AuraUpdatePackets;
            }
            else if (frame.Packet.GetOpcode() == SMSG_AURA_UPDATE_ALL)
            {
                ++audit.AuraPackets;
                ++audit.AuraUpdateAllPackets;
            }

            if (frame.Packet.GetOpcode() == SMSG_UPDATE_OBJECT)
            {
                ++audit.UpdatePackets;
                if (frame.TimestampMs == 0)
                    ++audit.ZeroTimeUpdatePackets;

                std::vector<uint8> payload(frame.Packet.size());
                if (!payload.empty())
                    std::memcpy(payload.data(), frame.Packet.contents(), payload.size());

                size_t hits = CountActorGuidHitsInPayload(payload, match);
                audit.ActorGuidHits += uint32(hits);
                if (frame.TimestampMs == 0)
                    audit.ZeroTimeActorGuidHits += uint32(hits);
            }
            else if (frame.Packet.GetOpcode() == SMSG_COMPRESSED_UPDATE_OBJECT)
            {
                ++audit.CompressedUpdatePackets;
                if (frame.TimestampMs == 0)
                    ++audit.ZeroTimeUpdatePackets;

                std::vector<uint8> payload;
                if (ExtractCompressedUpdatePayloadForAudit(frame.Packet, payload))
                {
                    size_t hits = CountActorGuidHitsInPayload(payload, match);
                    audit.ActorGuidHits += uint32(hits);
                    if (frame.TimestampMs == 0)
                        audit.ZeroTimeActorGuidHits += uint32(hits);
                }
            }
        }

        return audit;
    }

    uint32 ReplayPacketRawGuidHitCount(WorldPacket const& packet, MatchRecord const& match)
    {
        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        uint32 hits = 0;
        for (ReplayActor const& actor : match.Actors)
        {
            if (payload.size() < 8)
                continue;

            uint64 const originalRaw = actor.OriginalGuid.GetRawValue();

            for (size_t i = 0; i + 8 <= payload.size(); ++i)
            {
                uint64 raw = uint64(payload[i]) |
                    (uint64(payload[i + 1]) << 8) |
                    (uint64(payload[i + 2]) << 16) |
                    (uint64(payload[i + 3]) << 24) |
                    (uint64(payload[i + 4]) << 32) |
                    (uint64(payload[i + 5]) << 40) |
                    (uint64(payload[i + 6]) << 48) |
                    (uint64(payload[i + 7]) << 56);

                if (raw == originalRaw)
                    ++hits;
            }
        }

        return hits;
    }

    std::string ReplayPacketProbeGuids(WorldPacket const& packet, MatchRecord const& match)
    {
        std::ostringstream ss;

        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        uint32 originalPackedHits = 0;
        uint32 originalRawHits = 0;
        uint32 fakePackedHits = 0;
        uint32 fakeRawHits = 0;

        for (ReplayActor const& actor : match.Actors)
        {
            originalPackedHits += CountBytes(payload, ToPackedGuidBytes(actor.OriginalGuid.GetRawValue()));
            fakePackedHits += CountBytes(payload, ToPackedGuidBytes(actor.FakeGuid.GetRawValue()));

            if (payload.size() >= 8)
            {
                uint64 const originalRaw = actor.OriginalGuid.GetRawValue();
                uint64 const fakeRaw = actor.FakeGuid.GetRawValue();

                for (size_t i = 0; i + 8 <= payload.size(); ++i)
                {
                    uint64 raw = uint64(payload[i]) |
                        (uint64(payload[i + 1]) << 8) |
                        (uint64(payload[i + 2]) << 16) |
                        (uint64(payload[i + 3]) << 24) |
                        (uint64(payload[i + 4]) << 32) |
                        (uint64(payload[i + 5]) << 40) |
                        (uint64(payload[i + 6]) << 48) |
                        (uint64(payload[i + 7]) << 56);

                    if (raw == originalRaw)
                        ++originalRawHits;
                    else if (raw == fakeRaw)
                        ++fakeRawHits;
                }
            }
        }

        ss << "origPacked=" << originalPackedHits
           << " origRaw=" << originalRawHits
           << " fakePacked=" << fakePackedHits
           << " fakeRaw=" << fakeRawHits;

        return ss.str();
    }

    void LogReplayPacketProbe(Player* viewer, PlaybackState const& state, PacketRecord const& frame, WorldPacket const& packet, size_t cursorBeforeSend, uint32 elapsedMs)
    {
        if (!viewer)
            return;

        // ERROR on purpose so it appears even when debug categories are quiet.
        TC_LOG_ERROR("arena.replay",
            "REPLAY_PROBE_V103 wall={} unixMs={} viewer={} bg={} cursor={} total={} elapsed={} frameTs={} opcode={} size={} selectedRaw={} selectedLow={} paused={} stepBudget={} {}",
            ReplayWallClockString(),
            ReplayUnixMilliseconds(),
            viewer->GetGUID().GetCounter(),
            state.BgInstanceId,
            uint32(cursorBeforeSend),
            uint32(state.Match.Packets.size()),
            elapsedMs,
            frame.TimestampMs,
            packet.GetOpcode(),
            uint32(packet.size()),
            viewer->GetTarget().GetRawValue(),
            viewer->GetTarget().GetCounter(),
            state.ProbePaused ? 1u : 0u,
            state.ProbeStepBudget,
            ReplayPacketProbeGuids(packet, state.Match));
    }

    std::string ReplayHexPreview(std::vector<uint8> const& payload, size_t maxBytes = 512)
    {
        std::ostringstream ss;
        ss << std::hex << std::setfill('0');

        size_t const count = std::min(payload.size(), maxBytes);
        for (size_t i = 0; i < count; ++i)
        {
            if (i)
                ss << ' ';

            ss << std::setw(2) << uint32(payload[i]);
        }

        if (payload.size() > maxBytes)
            ss << " ...";

        return ss.str();
    }

    bool IsKnownCrashUpdateObjectPacket(PacketRecord const& frame, uint16 outOpcode, std::vector<uint8> const& payload)
    {
        // V104 proved compression itself is not the problem:
        //   raw SMSG_COMPRESSED_UPDATE_OBJECT at cursor 1514:
        //     frameTs=29376 rawSize=94
        //   converted to:
        //     SMSG_UPDATE_OBJECT size=286
        // and the client still crashed immediately after that one stepped packet.
        //
        // Until we parse the bad update block/field precisely, skip exactly that deterministic replay packet.
        return frame.Packet.GetOpcode() == SMSG_COMPRESSED_UPDATE_OBJECT
            && outOpcode == SMSG_UPDATE_OBJECT
            && frame.TimestampMs == 29376
            && frame.Packet.size() == 94
            && payload.size() == 286;
    }

    // A released participant's ghost walks off to wherever it waits; the viewer keeps
    // the body where it fell (HideReleasedReplayActorGhost), so none of that is replayed.
    bool IsReleasedReplayActorMovement(PacketRecord const& frame, std::unordered_set<uint64> const& released)
    {
        if (released.empty() || frame.Packet.empty() || !IsMovementLikeOpcode(frame.Packet.GetOpcode()))
            return false;

        // Every movement-like opcode starts with the mover's packed guid.
        uint8 const* data = frame.Packet.contents();
        size_t const size = frame.Packet.size();
        uint8 const mask = data[0];
        size_t pos = 1;
        uint64 mover = 0;

        for (uint8 i = 0; i < 8; ++i)
        {
            if (!(mask & (1 << i)))
                continue;

            if (pos >= size)
                return false;

            mover |= uint64(data[pos++]) << (i * 8);
        }

        return released.count(mover) != 0;
    }

    bool BuildPlaybackPacket(PacketRecord const& frame, MatchRecord const& match, WorldPacket& out,
        std::unordered_set<uint64>* released = nullptr)
    {
        std::vector<uint8> payload;
        payload.resize(frame.Packet.size());

        if (!payload.empty())
            std::memcpy(payload.data(), frame.Packet.contents(), payload.size());

        bool rewriteOk = true;
        uint16 outOpcode = frame.Packet.GetOpcode();

        if (frame.Packet.GetOpcode() == SMSG_COMPRESSED_UPDATE_OBJECT)
        {
            // V104: do not replay compressed update-object packets as compressed packets.
            //
            // The pause/step probe identified the deterministic crash packet as:
            //   cursor=1514 frameTs=29376 opcode=502 size=95
            //
            // 502 decimal is 0x1F6 / SMSG_COMPRESSED_UPDATE_OBJECT. Convert it to a normal
            // SMSG_UPDATE_OBJECT after decompressing and applying the same structural GUID rewrite. This removes
            // the client's compressed-update-object handler from the equation without dropping the update itself.
            rewriteOk = RewriteCompressedUpdateObjectPayloadToUncompressed(payload, match, released);
            if (!rewriteOk)
            {
                TC_LOG_ERROR("arena.replay", "REPLAY_V104 skipped compressed update-object timestamp={} rawSize={} because conversion failed",
                    frame.TimestampMs, uint32(frame.Packet.size()));
                return false;
            }

            outOpcode = SMSG_UPDATE_OBJECT;
        }
        else if (frame.Packet.GetOpcode() == SMSG_UPDATE_OBJECT)
        {
            rewriteOk = RewriteUpdateObjectPayload(payload, match, released);
        }
        else
        {
            RewriteNonUpdatePacketGuids(frame.Packet.GetOpcode(), payload, match);
        }

        if (outOpcode == SMSG_UPDATE_OBJECT || outOpcode == SMSG_COMPRESSED_UPDATE_OBJECT)
        {
            if (PacketPayloadContainsOriginalActorGuid(outOpcode, payload, match))
            {
                TC_LOG_ERROR("arena.replay", "Replay skipped unsafe update-object packet originalOpcode={} outOpcode={} timestamp={} size={} rewriteOk={} because original actor GUIDs remained",
                    frame.Packet.GetOpcode(), outOpcode, frame.TimestampMs, uint32(frame.Packet.size()), rewriteOk ? 1u : 0u);
                return false;
            }
        }

        if ((outOpcode == SMSG_AURA_UPDATE || outOpcode == SMSG_AURA_UPDATE_ALL || outOpcode == SMSG_SPELLLOGEXECUTE)
            && PacketPayloadContainsOriginalActorGuid(outOpcode, payload, match))
        {
            TC_LOG_ERROR("arena.replay", "Replay WARNING original actor GUID still present after v94 rewrite opcode={} timestamp={} size={}",
                outOpcode, frame.TimestampMs, uint32(payload.size()));
        }

        if (outOpcode == SMSG_MONSTER_MOVE && PacketPayloadContainsOriginalActorGuid(outOpcode, payload, match))
        {
            TC_LOG_ERROR("arena.replay", "Replay WARNING original actor GUID still present after v99 SMSG_MONSTER_MOVE raw rewrite timestamp={} size={}",
                frame.TimestampMs, uint32(payload.size()));
        }

        if (payload.empty() && (outOpcode == SMSG_DESTROY_OBJECT || outOpcode == SMSG_ARENA_UNIT_DESTROYED))
            return false;

        if (frame.Packet.GetOpcode() == SMSG_COMPRESSED_UPDATE_OBJECT && outOpcode == SMSG_UPDATE_OBJECT)
        {
            TC_LOG_ERROR("arena.replay", "REPLAY_V108 converted compressed update-object timestamp={} rawSize={} rewrittenUncompressedSize={}",
                frame.TimestampMs, uint32(frame.Packet.size()), uint32(payload.size()));
        }

        out = WorldPacket(outOpcode, payload.size());
        if (!payload.empty())
            out.append(payload.data(), payload.size());

        return true;
    }

    void SendReplayNameResponse(WorldSession* session, ReplayActor const& actor)
    {
        if (!session)
            return;

        WorldPacket data(SMSG_NAME_QUERY_RESPONSE, 8 + 1 + actor.Name.size() + 1 + 1 + 1 + 1 + 1);
        data << actor.FakeGuid.WriteAsPacked();
        data << uint8(0);              // name known
        data << actor.Name;            // player name
        data << uint8(0);              // realm name
        data << uint8(actor.Race);
        data << uint8(actor.Gender);
        data << uint8(actor.Class);
        data << uint8(0);              // declined names disabled
        session->SendPacket(&data);
    }

    void SendDestroyObjectToReplayViewer(Player* viewer, ObjectGuid guid, char const* reason)
    {
        if (!viewer || !viewer->GetSession() || !guid)
            return;

        WorldPacket data(SMSG_DESTROY_OBJECT, 8 + 1);
        data << uint64(guid.GetRawValue());
        data << uint8(0); // onDeath=false
        viewer->GetSession()->SendPacket(&data);

        TC_LOG_DEBUG("arena.replay", "Replay destroy-original sent viewer={} guid={} reason={}",
            viewer->GetGUID().GetCounter(), guid.GetRawValue(), reason ? reason : "");
    }

    void SendDestroyOriginalActorObjects(Player* viewer, PlaybackState& state, char const* reason, bool forceNow = false)
    {
        // V92: no-op by design.
        //
        // Destroying original replay actor objects was intended to clean up duplicate client objects, but the crash
        // happens at a stable point while the client still reports a locked replay target. A stale destroyed player
        // object pointer is more dangerous than a duplicate visual object.
        //
        // Keep the function/call sites so we can re-enable a safer cleanup later if needed.
        (void)viewer;
        (void)state;
        (void)reason;
        (void)forceNow;
    }


    bool IsViewerReadyForReplay(Player const* viewer, PlaybackState const& state)
    {
        if (!viewer)
            return false;

        Battleground const* bg = viewer->GetBattleground();
        if (!bg)
            return false;

        if (bg->GetInstanceID() != state.BgInstanceId)
            return false;

        if (!bg->IsReplay())
            return false;

        if (!viewer->IsInWorld())
            return false;

        if (!viewer->GetMap())
            return false;

        if (viewer->GetMapId() != state.Match.MapId)
            return false;

        return true;
    }

    bool TrySkipReplayCountdown(Player* viewer, PlaybackState const& state)
    {
        if (!viewer || !viewer->GetSession())
            return false;

        Battleground* bg = viewer->GetBattleground();
        if (!bg || !bg->IsReplay() || bg->GetInstanceID() != state.BgInstanceId)
            return false;

        if (!bg->FindBgMap())
        {
            // Important: do not force-start before the replay map exists.
            return false;
        }

        if (!bg->GetPlayersSize())
            return false;

        if (bg->GetStatus() == STATUS_IN_PROGRESS)
        {
            bg->StartingEventOpenDoors();
            return true;
        }

        if (bg->GetStatus() != STATUS_WAIT_JOIN)
        {
            (void)0; // replay system message removed
            bg->StartingEventOpenDoors();
            return false;
        }

        // Do not call SkipStartDelay() from the replay script. It performs normal arena start work and
        // can still race with setup on local branches. Replays are visual-only, so force the BG lifecycle
        // into IN_PROGRESS and open the doors.
        bg->StartingEventOpenDoors();
        bg->SetStartDelayTime(0);
        bg->SetStatus(STATUS_IN_PROGRESS);

        WorldPacket status;
        BattlegroundQueueTypeId bgQueueTypeId = sBattlegroundMgr->BGQueueTypeId(bg->GetTypeID(), bg->GetArenaType());
        uint32 queueSlot = viewer->GetBattlegroundQueueIndex(bgQueueTypeId);
        sBattlegroundMgr->BuildBattlegroundStatusPacket(&status, bg, queueSlot, STATUS_IN_PROGRESS, 0, bg->GetStartTime(), bg->GetArenaType(), viewer->GetBGTeam());
        viewer->SendDirectMessage(&status);

        return true;
    }


    void SendInitialReplayNameResponses(Player* viewer, PlaybackState& state)
    {
        if (!viewer || !viewer->GetSession())
            return;

        for (ReplayActor const& actor : state.Match.Actors)
            SendReplayNameResponse(viewer->GetSession(), actor);

        state.SentInitialNameResponses = true;
    }

    std::string ReplayASGuidString(ObjectGuid guid)
    {
        std::ostringstream ss;
        ss << "0x" << std::uppercase << std::hex << std::setw(16) << std::setfill('0') << guid.GetRawValue();
        return ss.str();
    }

    void SendReplayASRaw(Player* viewer, std::string const& payload)
    {
        if (!viewer || !viewer->GetSession())
            return;

        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, ObjectGuid::Empty, ObjectGuid::Empty, std::string("ASSUN\t") + payload, 0);
        viewer->GetSession()->SendPacket(&data);
    }

    void SendReplayASCommand(Player* viewer, ObjectGuid targetGuid, char const* prefix, std::string const& value)
    {
        if (!targetGuid.IsPlayer())
            return;

        SendReplayASRaw(viewer, ReplayASGuidString(targetGuid) + ";" + prefix + "=" + value + ";");
    }

    void SendReplayGreenNameValueUpdate(Player* viewer, ReplayActor const& actor)
    {
        if (!viewer || !viewer->GetSession())
            return;

        constexpr uint8 REPLAY_UPDATETYPE_VALUES = 0;

        uint32 const factionField = UNIT_FIELD_FACTIONTEMPLATE;

        if (!ReplayActorShouldUseFriendlyGreenName(actor))
        {
            // Keep the yellow/neutral side yellow. Do not send the green-side flag/bytes overrides to these actors.
            WorldPacket data(SMSG_UPDATE_OBJECT, 32);
            data << uint32(1);
            data << uint8(REPLAY_UPDATETYPE_VALUES);
            data << actor.FakeGuid.WriteAsPacked();

            uint8 const blockCount = uint8(factionField / 32 + 1);
            data << uint8(blockCount);
            for (uint8 block = 0; block < blockCount; ++block)
            {
                uint32 mask = 0;
                if (factionField / 32 == block)
                    mask |= uint32(1) << (factionField % 32);

                data << uint32(mask);
            }

            data << uint32(ReplayYellowFactionTemplateForActor(actor));
            viewer->GetSession()->SendPacket(&data);
            return;
        }

        uint32 const field0 = UNIT_FIELD_FACTIONTEMPLATE;
        uint32 const field1 = UNIT_FIELD_FLAGS;
        uint32 const field2 = UNIT_FIELD_BYTES_2;
        uint32 const field3 = PLAYER_FLAGS;
        uint32 const maxField = PLAYER_FLAGS;
        uint8 const blockCount = uint8(maxField / 32 + 1);

        WorldPacket data(SMSG_UPDATE_OBJECT, 128);
        data << uint32(1);
        data << uint8(REPLAY_UPDATETYPE_VALUES);
        data << actor.FakeGuid.WriteAsPacked();

        data << uint8(blockCount);
        for (uint8 block = 0; block < blockCount; ++block)
        {
            uint32 mask = 0;

            if (field0 / 32 == block)
                mask |= uint32(1) << (field0 % 32);
            if (field1 / 32 == block)
                mask |= uint32(1) << (field1 % 32);
            if (field2 / 32 == block)
                mask |= uint32(1) << (field2 % 32);
            if (field3 / 32 == block)
                mask |= uint32(1) << (field3 % 32);

            data << uint32(mask);
        }

        // Values must be written in ascending field order:
        // UNIT_FIELD_FACTIONTEMPLATE < UNIT_FIELD_FLAGS < UNIT_FIELD_BYTES_2 < PLAYER_FLAGS
        data << uint32(ReplayFriendlyFactionTemplateForViewer(viewer));
        data << uint32(ReplayGreenNameUnitFlagsForActor(actor, 0));
        data << uint32(ReplayGreenNameUnitBytes2ForActor(actor, 0));
        data << uint32(ReplayGreenNamePlayerFlagsForActor(actor, 0));

        viewer->GetSession()->SendPacket(&data);
    }

    void SendReplayGreenNameUpdates(Player* viewer, PlaybackState& state, char const* reason)
    {
        if (!viewer || !viewer->GetSession())
            return;

        uint32 sent = 0;
        for (ReplayActor const& actor : state.Match.Actors)
        {
            SendReplayGreenNameValueUpdate(viewer, actor);
            ++sent;
        }

        TC_LOG_DEBUG("arena.replay", "Replay persistent name-color update viewer={} sent={} burst={} faction={} reason={}",
            viewer->GetGUID().GetCounter(), sent, uint32(state.NameColorUpdateBursts), viewer->GetFaction(), reason ? reason : "");
    }

    void MaybeSendReplayGreenNameUpdates(Player* viewer, PlaybackState& state, uint32 nowMs)
    {
        // Keep doing this for the entire replay. Later replay packets can overwrite actor display fields,
        // so these forced friendly/green updates run after replay packets and win last.
        constexpr uint32 NAME_COLOR_UPDATE_INTERVAL_MS = 250;

        if (state.LastNameColorUpdateMs && nowMs - state.LastNameColorUpdateMs < NAME_COLOR_UPDATE_INTERVAL_MS)
            return;

        state.LastNameColorUpdateMs = nowMs;
        ++state.NameColorUpdateBursts;

        SendReplayGreenNameUpdates(viewer, state, "persistent actor friendly/green update");
    }

    void SendReplayActorChannelClearValueUpdate(Player* viewer, ReplayActor const& actor)
    {
        if (!viewer || !viewer->GetSession())
            return;

        // Dedicated real client update, independent of recorded VALUES packets.
        //
        // v109/v111 injected clears into replayed VALUES blocks, but that only helps when the actor receives a
        // later VALUES block that parses cleanly. If the hand-glow state came from SMSG_SPELL_START or an earlier
        // channel update and no later VALUES update arrives, the glow persists forever.
        //
        // This sends the actual clear update to the fake actor every few ticks:
        //   UNIT_FIELD_CHANNEL_OBJECT low/high = 0
        //   UNIT_CHANNEL_SPELL = 0
        uint32 const field0 = UNIT_FIELD_CHANNEL_OBJECT;
        uint32 const field1 = UNIT_FIELD_CHANNEL_OBJECT + 1;
        uint32 const field2 = UNIT_CHANNEL_SPELL;
        uint8 const blockCount = uint8((field2 / 32) + 1);

        WorldPacket data(SMSG_UPDATE_OBJECT, 64);
        data << uint32(1);
        data << uint8(0); // UPDATETYPE_VALUES
        data << actor.FakeGuid.WriteAsPacked();

        data << uint8(blockCount);
        for (uint8 block = 0; block < blockCount; ++block)
        {
            uint32 mask = 0;
            if (field0 / 32 == block)
                mask |= uint32(1) << (field0 % 32);
            if (field1 / 32 == block)
                mask |= uint32(1) << (field1 % 32);
            if (field2 / 32 == block)
                mask |= uint32(1) << (field2 % 32);

            data << uint32(mask);
        }

        // Values in ascending field order.
        data << uint32(0);
        data << uint32(0);
        data << uint32(0);

        viewer->GetSession()->SendPacket(&data);
    }

    void SendReplayActorChannelClearUpdates(Player* viewer, PlaybackState& state, char const* reason)
    {
        if (!viewer || !viewer->GetSession())
            return;

        for (ReplayActor const& actor : state.Match.Actors)
            SendReplayActorChannelClearValueUpdate(viewer, actor);

        TC_LOG_DEBUG("arena.replay", "REPLAY_V112 sent channel-clear update to {} replay actor(s) viewer={} burst={} reason={}",
            uint32(state.Match.Actors.size()), viewer->GetGUID().GetCounter(), state.ChannelClearBursts, reason ? reason : "");
    }

    void MaybeSendReplayActorChannelClearUpdates(Player* viewer, PlaybackState& state, uint32 nowMs)
    {
        constexpr uint32 CHANNEL_CLEAR_INTERVAL_MS = 250;

        if (state.LastChannelClearMs && nowMs - state.LastChannelClearMs < CHANNEL_CLEAR_INTERVAL_MS)
            return;

        state.LastChannelClearMs = nowMs;
        ++state.ChannelClearBursts;

        SendReplayActorChannelClearUpdates(viewer, state, "periodic stale channel visual cleanup");
    }

    void SendReplayASCommand(Player* viewer, ObjectGuid targetGuid, char const* prefix, uint32 value)
    {
        SendReplayASCommand(viewer, targetGuid, prefix, std::to_string(value));
    }

    uint32 ReplayASPowerTypeForClass(uint8 playerClass)
    {
        switch (playerClass)
        {
            case CLASS_WARRIOR:
                return POWER_RAGE;
            case CLASS_ROGUE:
                return POWER_ENERGY;
            case CLASS_DEATH_KNIGHT:
                return POWER_RUNIC_POWER;
            default:
                return POWER_MANA;
        }
    }

    void SendReplayASInitial(Player* viewer, PlaybackState& state)
    {
        if (!viewer || !viewer->GetSession())
            return;

        SendReplayASRaw(viewer, "ENABLE");
        SendReplayASRaw(viewer, "REQUESTRESET");

        uint32 durationSeconds = state.Match.Packets.empty() ? 0 : state.Match.Packets.back().TimestampMs / IN_MILLISECONDS;

        for (ReplayActor const& actor : state.Match.Actors)
        {
            ObjectGuid guid = actor.FakeGuid;
            uint32 powerType = ReplayASPowerTypeForClass(actor.Class);
            uint32 maxPower = powerType == POWER_RAGE || powerType == POWER_RUNIC_POWER ? 100u : (powerType == POWER_ENERGY ? 100u : 1u);
            uint32 currentPower = powerType == POWER_RAGE || powerType == POWER_RUNIC_POWER ? 0u : maxPower;
            uint32 team = actor.Team ? actor.Team : ALLIANCE;

            SendReplayASCommand(viewer, guid, "NME", actor.Name.empty() ? "Replay" : actor.Name);
            // The squad before the team: the team update is what lays the
            // frames out, and a squad match lays them out by squad.
            SendReplayASCommand(viewer, guid, "SQD", uint32(actor.Squad));
            SendReplayASCommand(viewer, guid, "TEM", team);
            SendReplayASCommand(viewer, guid, "CLA", uint32(actor.Class));
            SendReplayASCommand(viewer, guid, "MHP", 100u);
            SendReplayASCommand(viewer, guid, "CHP", 100u);
            SendReplayASCommand(viewer, guid, "STA", 1u);
            SendReplayASCommand(viewer, guid, "PWT", powerType);
            SendReplayASCommand(viewer, guid, "MPW", maxPower);
            SendReplayASCommand(viewer, guid, "CPW", currentPower);
            SendReplayASCommand(viewer, guid, "PHP", 0u);
            SendReplayASCommand(viewer, guid, "PET", 0u);
            SendReplayASCommand(viewer, guid, "RES", 1u);
            SendReplayASCommand(viewer, guid, "CDC", 1u);
            SendReplayASCommand(viewer, guid, "TIM", durationSeconds);

            state.SentPowerType[guid.GetRawValue()] = powerType;
            state.SentClass[guid.GetRawValue()] = actor.Class;
        }

        state.SentReplayASInitial = true;
        SendReplayGreenNameUpdates(viewer, state, "initial replay addon setup");
    }

    ReplayActor* FindMutableReplayActorByOriginal(MatchRecord& match, uint64 originalRaw)
    {
        for (ReplayActor& actor : match.Actors)
            if (actor.OriginalGuid.GetRawValue() == originalRaw)
                return &actor;
        return nullptr;
    }

    ReplayActor* FindMutableReplayActorByFake(MatchRecord& match, ObjectGuid fakeGuid)
    {
        for (ReplayActor& actor : match.Actors)
            if (actor.FakeGuid == fakeGuid)
                return &actor;
        return nullptr;
    }

    // A participant became someone else from here on: another team for this
    // Buffle Shuffle round, the next character of an All-Star life. The
    // actor row changes (name colours, later frames read it) and the frames
    // and the client's name cache are told.
    void SendSpectateParty(Player* viewer, PlaybackState& state);

    // Teams changed mid-replay (a Buffle Shuffle round): the last round is
    // over. The first seconds are the roster settling, not a deal.
    void NoteReplayRedeal(PlaybackState& state)
    {
        constexpr uint32 REPLAY_REDEAL_AFTER_MS = 15000;
        if (!state.PlaybackClockStarted || getMSTimeDiff(state.PlaybackStartMs, getMSTime()) < REPLAY_REDEAL_AFTER_MS)
            return;
        state.SawRedeal = true;
        state.RoundRedealt = true;
    }

    void ApplyReplayRosterEvent(Player* viewer, PlaybackState& state, ReplayRosterEvent const& event)
    {
        ReplayActor* actor = FindMutableReplayActorByOriginal(state.Match, event.Guid);
        if (!actor)
            return;

        bool const identityChanged = actor->Name != event.Name || actor->Race != event.Race
            || actor->Class != event.Class || actor->Gender != event.Gender;
        bool const sideChanged = actor->Team != event.Team || actor->Squad != event.Squad;

        actor->Name = event.Name;
        actor->Race = event.Race;
        actor->Class = event.Class;
        actor->Gender = event.Gender;
        actor->Team = event.Team;
        actor->Squad = event.Squad;

        ObjectGuid const uiGuid = actor->FakeGuid;
        uint64 const uiRaw = uiGuid.GetRawValue();

        if (identityChanged)
        {
            SendReplayNameResponse(viewer->GetSession(), *actor);
            SendReplayASCommand(viewer, uiGuid, "NME", actor->Name.empty() ? "Replay" : actor->Name);

            if (state.SentClass[uiRaw] != actor->Class)
            {
                state.SentClass[uiRaw] = actor->Class;
                SendReplayASCommand(viewer, uiGuid, "CLA", uint32(actor->Class));
            }
        }

        if (sideChanged)
        {
            SendReplayASCommand(viewer, uiGuid, "SQD", uint32(actor->Squad));
            SendReplayASCommand(viewer, uiGuid, "TEM", actor->Team ? actor->Team : uint32(ALLIANCE));
            SendReplayGreenNameValueUpdate(viewer, *actor);
        }

        if (sideChanged)
            NoteReplayRedeal(state);

        if (state.SpectatedOriginal && (sideChanged || identityChanged))
        {
            state.PartySent.clear();                        // a new name goes out too
            SendSpectateParty(viewer, state);
        }

        TC_LOG_DEBUG("arena.replay", "Replay roster event viewer={} fake={} name='{}' class={} team={} squad={} ts={}",
            viewer->GetGUID().GetCounter(), uiRaw, actor->Name, uint32(actor->Class), actor->Team, uint32(actor->Squad), event.TimestampMs);
    }

    // ------------------------------------------------------------------ spectate
    //
    // The spectated player's buttons go on the viewer's own default action
    // bars, the way an All-Star life's do (AllStar::SyncClient): the client is
    // taught every spell on them first (SMSG_LEARNED_SPELL - a bars packet
    // clears any button whose spell the client does not know), then ONE
    // SMSG_ACTION_BUTTONS, and their cooldowns go out as the viewer's own
    // (SMSG_SPELL_COOLDOWN). The server never changes the viewer's saved bars:
    // what the client says back about buttons is ignored meanwhile
    // (BorrowedActionBars), and stopping sends REMOVED for the borrowed spells,
    // then the viewer's real bars. See reference_client_action_bar_packets.

    // Shapeshift form -> bonus action bar (SpellShapeshiftForm.dbc
    // BonusActionBar, not loaded by this core): the main bar shows slots
    // 72 + (bar - 1) * 12 .. +11 in that form. The viewer is in no form, so the
    // spectated player's page is put on the viewer's slots 0..11.
    uint8 ReplayFormBonusBar(uint32 form)
    {
        switch (form)
        {
            case FORM_CAT:              return 1;
            case FORM_BEAR:             return 3;
            case FORM_DIREBEAR:         return 3;
            case FORM_MOONKIN:          return 4;
            case FORM_BATTLESTANCE:     return 1;
            case FORM_DEFENSIVESTANCE:  return 2;
            case FORM_BERSERKERSTANCE:  return 3;
            case FORM_STEALTH:          return 1;
            case FORM_SHADOW:           return 1;
            default:                    return 0;
        }
    }

    ReplayBarSnapshot const* SpectatedBars(PlaybackState const& state)
    {
        auto const itr = state.LatestBars.find(state.SpectatedOriginal);
        if (itr == state.LatestBars.end() || itr->second >= state.Match.BarSnapshots.size())
            return nullptr;
        return &state.Match.BarSnapshots[itr->second];
    }

    void SendSpectateBars(Player* viewer, PlaybackState& state)
    {
        if (!state.SpectatedOriginal || !viewer->GetSession())
            return;

        ReplayActor const* actor = FindMutableReplayActorByOriginal(state.Match, state.SpectatedOriginal);
        ReplayBarSnapshot const* snapshot = SpectatedBars(state);
        if (!actor || !snapshot)
            return;

        // The viewer's buttons: spells, items, and a macro as the spell it
        // casts (the viewer has none of the player's macros).
        std::array<uint32, MAX_ACTION_BUTTONS> packed{};
        for (ReplayBarButton const& button : snapshot->Buttons)
        {
            if (button.Slot >= MAX_ACTION_BUTTONS)
                continue;
            uint8 const type = uint8(button.Packed >> 24);
            if (type == ACTION_BUTTON_SPELL || type == ACTION_BUTTON_ITEM)
                packed[button.Slot] = button.Packed;
            else if ((type == ACTION_BUTTON_MACRO || type == ACTION_BUTTON_CMACRO) && button.MacroSpell)
                packed[button.Slot] = button.MacroSpell | (uint32(ACTION_BUTTON_SPELL) << 24);
        }

        uint32 form = 0;
        if (auto formItr = state.SentForm.find(actor->FakeGuid.GetRawValue()); formItr != state.SentForm.end())
            form = formItr->second;
        if (uint8 const bonus = ReplayFormBonusBar(form))
        {
            uint8 const first = uint8(72 + (bonus - 1) * 12);
            bool any = false;
            for (uint8 i = 0; i < 12; ++i)
                any = any || packed[first + i] != 0;
            if (any)
                for (uint8 i = 0; i < 12; ++i)
                    packed[i] = packed[first + i];
        }

        // Taught first: every spell on the bars the viewer does not know.
        for (uint32 value : packed)
        {
            if (!value || uint8(value >> 24) != ACTION_BUTTON_SPELL)
                continue;
            uint32 const spell = value & 0x00FFFFFF;
            if (viewer->HasSpell(spell) || state.SpectateLearned.count(spell) || !sSpellMgr->GetSpellInfo(spell))
                continue;
            WorldPacket learned(SMSG_LEARNED_SPELL, 6);
            learned << uint32(spell);
            learned << uint16(0);
            viewer->SendDirectMessage(&learned);
            state.SpectateLearned.insert(spell);
        }

        BorrowedActionBars::SetBorrowed(viewer->GetGUID(), true);

        WorldPacket bars(SMSG_ACTION_BUTTONS, 1 + MAX_ACTION_BUTTONS * 4);
        bars << uint8(1);
        for (uint32 value : packed)
            bars << uint32(value);
        viewer->SendDirectMessage(&bars);
    }

    // A cooldown the spectated player has (or no longer has), as the viewer's own.
    void SendSpectateCooldown(Player* viewer, PlaybackState& state, uint8 kind, uint32 id, uint32 remainingMs)
    {
        uint32 const spell = kind == REPLAY_COOLDOWN_ITEM ? ItemUseSpell(id) : id;
        if (!spell)
            return;

        if (remainingMs)
        {
            WorldPacket data(SMSG_SPELL_COOLDOWN, 8 + 1 + 4 + 4);
            data << uint64(viewer->GetGUID().GetRawValue());
            data << uint8(0);
            data << uint32(spell);
            data << uint32(remainingMs);
            viewer->SendDirectMessage(&data);
            state.SpectateCooldowns.insert(spell);
        }
        else if (state.SpectateCooldowns.erase(spell))
        {
            WorldPacket data(SMSG_CLEAR_COOLDOWN, 4 + 8);
            data << uint32(spell);
            data << uint64(viewer->GetGUID().GetRawValue());
            viewer->SendDirectMessage(&data);
        }
    }

    void ClearSpectateCooldowns(Player* viewer, PlaybackState& state)
    {
        for (uint32 spell : state.SpectateCooldowns)
        {
            WorldPacket data(SMSG_CLEAR_COOLDOWN, 4 + 8);
            data << uint32(spell);
            data << uint64(viewer->GetGUID().GetRawValue());
            viewer->SendDirectMessage(&data);
        }
        state.SpectateCooldowns.clear();
    }

    // The watched player's party, on the viewer's party frames: their
    // teammates (their squad in a squad match), as Group::SendUpdateToPlayer
    // lays a list out. The units are the replay's fake actors, in the
    // viewer's world already, so the frames read their health, power and auras
    // themselves. More than four make it a raid, the first four in the
    // viewer's subgroup.
    ObjectGuid ReplayPartyGuid(Player const* viewer)
    {
        return ObjectGuid(HighGuid::Group, 0xFFF00000u | (viewer->GetGUID().GetCounter() & 0x000FFFFFu));
    }

    void ClearSpectateParty(Player* viewer, PlaybackState& state);

    void SendSpectateParty(Player* viewer, PlaybackState& state)
    {
        ReplayActor const* watched = state.SpectatedOriginal
            ? FindReplayActorByOriginalGuid(state.Match, ObjectGuid(state.SpectatedOriginal)) : nullptr;
        if (!watched)
            return;

        std::vector<ReplayActor const*> mates;
        for (ReplayActor const& actor : state.Match.Actors)
        {
            if (&actor == watched)
                continue;
            bool const same = watched->Squad != BATTLEGROUND_NO_SQUAD ? actor.Squad == watched->Squad : actor.Team == watched->Team;
            if (same)
                mates.push_back(&actor);
        }

        std::vector<uint64> sent;
        for (ReplayActor const* mate : mates)
            sent.push_back(mate->FakeGuid.GetRawValue());
        sent.push_back(watched->FakeGuid.GetRawValue());
        if (state.PartyShown && sent == state.PartySent)
            return;

        if (mates.empty())
        {
            ClearSpectateParty(viewer, state);
            state.PartySent = sent;
            return;
        }

        constexpr uint8 REPLAY_GROUPTYPE_NORMAL = 0x00;
        constexpr uint8 REPLAY_GROUPTYPE_RAID = 0x02;
        constexpr uint8 REPLAY_MEMBER_STATUS_ONLINE = 0x01;
        bool const raid = mates.size() > 4;

        WorldPacket data(SMSG_GROUP_LIST, 4 + 8 + 4 + 4 + mates.size() * 30 + 8 + 13);
        data << uint8(raid ? REPLAY_GROUPTYPE_RAID : REPLAY_GROUPTYPE_NORMAL);
        data << uint8(0);                                   // the viewer's subgroup
        data << uint8(0);                                   // flags
        data << uint8(0);                                   // roles
        data << uint64(ReplayPartyGuid(viewer).GetRawValue());
        data << uint32(++state.PartyCounter);
        data << uint32(mates.size());
        for (size_t i = 0; i < mates.size(); ++i)
        {
            data << (mates[i]->Name.empty() ? std::string("Replay") : mates[i]->Name);
            data << uint64(mates[i]->FakeGuid.GetRawValue());
            data << uint8(REPLAY_MEMBER_STATUS_ONLINE);
            data << uint8(raid ? (i + 1) / 5 : 0);           // the viewer and the first four in group 1
            data << uint8(0);                               // flags
            data << uint8(0);                               // roles
        }
        data << uint64(watched->FakeGuid.GetRawValue());    // leader: the watched player, no one's crown
        data << uint8(0);                                   // loot: free for all
        data << uint64(0);
        data << uint8(2);                                   // threshold: uncommon
        data << uint8(0) << uint8(0) << uint8(0);           // dungeon / raid difficulty, dynamic
        viewer->SendDirectMessage(&data);

        state.PartyShown = true;
        state.PartySent = std::move(sent);
    }

    // The viewer's real party back (or none), as Group::RemoveMember empties it.
    void ClearSpectateParty(Player* viewer, PlaybackState& state)
    {
        state.PartySent.clear();
        if (!state.PartyShown)
            return;
        state.PartyShown = false;

        if (Group* group = viewer->GetGroup())
        {
            group->SendUpdateToPlayer(viewer->GetGUID());
            return;
        }

        WorldPacket data(SMSG_GROUP_LIST, 1 + 1 + 1 + 1 + 8 + 4 + 4 + 8);
        data << uint8(0x10) << uint8(0) << uint8(0) << uint8(0);
        data << uint64(ReplayPartyGuid(viewer).GetRawValue()) << uint32(++state.PartyCounter) << uint32(0) << uint64(0);
        viewer->SendDirectMessage(&data);
    }

    // The viewer is a camera while spectating, not a goblin standing in the
    // middle of the fight: an invisible model (the client's InvisibleStalker,
    // as triggers use), and the one they had back after.
    constexpr uint32 REPLAY_SPECTATE_HIDDEN_DISPLAY = 11686;

    void HideSpectatingViewer(Player* viewer, PlaybackState& state)
    {
        if (!viewer->IsSpectator() || viewer->GetDisplayId() == REPLAY_SPECTATE_HIDDEN_DISPLAY)
            return;
        state.HiddenFromDisplay = viewer->GetDisplayId();
        viewer->SetDisplayId(REPLAY_SPECTATE_HIDDEN_DISPLAY);
    }

    void ShowSpectatingViewer(Player* viewer, PlaybackState& state)
    {
        uint32 const before = state.HiddenFromDisplay;
        state.HiddenFromDisplay = 0;
        if (!before || viewer->GetDisplayId() != REPLAY_SPECTATE_HIDDEN_DISPLAY)
            return;                     // left the replay: SetIsSpectator(false) restored it already
        if (viewer->IsSpectator())
            viewer->SetDisplayId(before);
        else
            viewer->RestoreDisplayId();
    }

    // The viewer's own bars and spellbook back. Safe to call when nothing is
    // borrowed.
    void StopSpectateBars(Player* viewer, PlaybackState& state)
    {
        if (viewer && viewer->GetSession())
        {
            ClearSpectateParty(viewer, state);
            ShowSpectatingViewer(viewer, state);
        }

        bool const borrowed = state.SpectatedOriginal || !state.SpectateLearned.empty() || !state.SpectateCooldowns.empty();
        state.SpectatedOriginal = 0;
        if (!borrowed || !viewer || !viewer->GetSession())
        {
            state.SpectateLearned.clear();
            state.SpectateCooldowns.clear();
            return;
        }

        ClearSpectateCooldowns(viewer, state);

        // REMOVED first (the client clears those buttons and tells the server,
        // ignored), then the real bars, all of them spells the client knows.
        for (uint32 spell : state.SpectateLearned)
        {
            if (viewer->HasSpell(spell))
                continue;
            WorldPacket removed(SMSG_REMOVED_SPELL, 4);
            removed << uint32(spell);
            viewer->SendDirectMessage(&removed);
        }
        state.SpectateLearned.clear();

        viewer->SendActionButtons(1);
        BorrowedActionBars::SetBorrowed(viewer->GetGUID(), false);   // keeps ignoring a few seconds

        TC_LOG_DEBUG("arena.replay", "Replay spectate bars restored viewer={}", viewer->GetGUID().GetCounter());
    }

    void StartSpectateBars(Player* viewer, PlaybackState& state, uint64 fakeRaw)
    {
        ReplayActor* actor = FindMutableReplayActorByFake(state.Match, ObjectGuid(fakeRaw));
        if (!actor)
            return;

        uint64 const original = actor->OriginalGuid.GetRawValue();
        if (state.SpectatedOriginal && state.SpectatedOriginal != original)
            ClearSpectateCooldowns(viewer, state);   // the last player's are not this one's
        state.SpectatedOriginal = original;

        SendSpectateBars(viewer, state);
        SendSpectateParty(viewer, state);
        HideSpectatingViewer(viewer, state);

        uint32 const nowMs = getMSTime();
        if (auto itr = state.ActorCooldownEnds.find(original); itr != state.ActorCooldownEnds.end())
            for (auto const& [key, end] : itr->second)
                if (end > nowMs)
                    SendSpectateCooldown(viewer, state, uint8(key >> 32), uint32(key & 0xFFFFFFFF), end - nowMs);

        TC_LOG_DEBUG("arena.replay", "Replay spectate viewer={} actor='{}' learned={}",
            viewer->GetGUID().GetCounter(), actor->Name, uint32(state.SpectateLearned.size()));
    }

    // A spectate ended by moving: the viewer steps out of the player they were
    // watching, so they start from where that player stands, facing their way.
    void LandViewerOnActor(Player* viewer, PlaybackState const& state, uint64 original)
    {
        if (!original || viewer->GetMapId() != state.Match.MapId || viewer->IsBeingTeleported())
            return;

        auto const itr = state.ActorPositions.find(original);
        if (itr == state.ActorPositions.end())
            return;

        Position const& at = itr->second;
        if (!at.IsPositionValid() || viewer->GetExactDist(&at) > 500.0f)
            return;

        viewer->NearTeleportTo(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), at.GetOrientation());
        TC_LOG_DEBUG("arena.replay", "Replay spectate landed viewer={} at {}", viewer->GetGUID().GetCounter(), at.ToString());
    }

    // The addon's request, if one came in since the last update.
    void ApplyPendingSpectateRequest(Player* viewer, PlaybackState& state)
    {
        uint64 request = 0;
        {
            std::lock_guard<std::mutex> lock(SpectateRequestLock);
            auto const itr = SpectateRequests.find(viewer->GetGUID().GetCounter());
            if (itr == SpectateRequests.end())
                return;
            request = itr->second;
            SpectateRequests.erase(itr);
        }

        if (request == SPECTATE_REQUEST_LAND)
        {
            uint64 const spectated = state.SpectatedOriginal;
            StopSpectateBars(viewer, state);
            LandViewerOnActor(viewer, state, spectated);
        }
        else if (request)
            StartSpectateBars(viewer, state, request);
        else
            StopSpectateBars(viewer, state);
    }

    // A participant's action bars as of now; the spectate bars follow them.
    void ApplyReplayBarSnapshot(Player* viewer, PlaybackState& state, size_t index)
    {
        ReplayBarSnapshot const& snapshot = state.Match.BarSnapshots[index];
        state.LatestBars[snapshot.Guid] = index;
        if (state.SpectatedOriginal == snapshot.Guid)
            SendSpectateBars(viewer, state);
    }

    // A cooldown on a participant's button, kept for a spectate that starts
    // later and given to the viewer while they spectate that participant.
    void ApplyReplayCooldownEvent(Player* viewer, PlaybackState& state, ReplayCooldownEvent const& event)
    {
        uint64 const key = (uint64(event.Kind) << 32) | event.Id;
        std::unordered_map<uint64, uint32>& ends = state.ActorCooldownEnds[event.Guid];
        if (event.RemainingMs)
            ends[key] = getMSTime() + event.RemainingMs;
        else
            ends.erase(key);

        if (state.SpectatedOriginal == event.Guid)
            SendSpectateCooldown(viewer, state, event.Kind, event.Id, event.RemainingMs);
    }

    // Everything on the V3 timelines up to `timestampMs` (inclusive), in order.
    void ApplyReplayTimelinesUpTo(Player* viewer, PlaybackState& state, uint32 timestampMs)
    {
        MatchRecord const& match = state.Match;

        while (state.RosterCursor < match.RosterEvents.size() && match.RosterEvents[state.RosterCursor].TimestampMs <= timestampMs)
            ApplyReplayRosterEvent(viewer, state, match.RosterEvents[state.RosterCursor++]);

        while (state.BarCursor < match.BarSnapshots.size() && match.BarSnapshots[state.BarCursor].TimestampMs <= timestampMs)
            ApplyReplayBarSnapshot(viewer, state, state.BarCursor++);

        while (state.CooldownCursor < match.CooldownEvents.size() && match.CooldownEvents[state.CooldownCursor].TimestampMs <= timestampMs)
            ApplyReplayCooldownEvent(viewer, state, match.CooldownEvents[state.CooldownCursor++]);
    }

    constexpr uint32 REPLAY_OBJECT_FIELD_GUID_LOW       = 0x0000;
    constexpr uint32 REPLAY_OBJECT_FIELD_GUID_HIGH      = 0x0001;
    constexpr uint32 REPLAY_UNIT_FIELD_CHARMEDBY_LOW    = 0x000C;
    constexpr uint32 REPLAY_UNIT_FIELD_CHARMEDBY_HIGH   = 0x000D;
    constexpr uint32 REPLAY_UNIT_FIELD_SUMMONEDBY_LOW   = 0x000E;
    constexpr uint32 REPLAY_UNIT_FIELD_SUMMONEDBY_HIGH  = 0x000F;
    constexpr uint32 REPLAY_UNIT_FIELD_CREATEDBY_LOW    = 0x0010;
    constexpr uint32 REPLAY_UNIT_FIELD_CREATEDBY_HIGH   = 0x0011;
    constexpr uint32 REPLAY_UNIT_FIELD_HEALTH           = 0x0018;
    constexpr uint32 REPLAY_UNIT_FIELD_POWER1           = 0x0019;
    constexpr uint32 REPLAY_UNIT_FIELD_MAXHEALTH        = 0x0020;
    constexpr uint32 REPLAY_UNIT_FIELD_MAXPOWER1        = 0x0021;

    uint32 ReplayASPowerFieldForType(uint32 powerType)
    {
        return REPLAY_UNIT_FIELD_POWER1 + powerType;
    }

    uint32 ReplayASMaxPowerFieldForType(uint32 powerType)
    {
        return REPLAY_UNIT_FIELD_MAXPOWER1 + powerType;
    }

    bool ReplayASReadFieldMap(std::vector<uint8> const& payload, size_t& pos, std::unordered_map<uint32, uint32>& values)
    {
        uint8 maskBlockCount = 0;
        if (!ReadUInt8(payload, pos, maskBlockCount))
            return false;

        std::vector<uint32> masks;
        masks.reserve(maskBlockCount);

        for (uint8 i = 0; i < maskBlockCount; ++i)
        {
            uint32 mask = 0;
            if (!ReadUInt32(payload, pos, mask))
                return false;

            masks.push_back(mask);
        }

        for (uint32 block = 0; block < masks.size(); ++block)
        {
            uint32 mask = masks[block];

            for (uint8 bit = 0; bit < 32; ++bit)
            {
                if (!(mask & (uint32(1) << bit)))
                    continue;

                uint32 value = 0;
                if (!ReadUInt32(payload, pos, value))
                    return false;

                values[block * 32 + bit] = value;
            }
        }

        return true;
    }

    bool ReplayASGetField(std::unordered_map<uint32, uint32> const& values, uint32 field, uint32& value)
    {
        auto itr = values.find(field);
        if (itr == values.end())
            return false;

        value = itr->second;
        return true;
    }

    ObjectGuid ReplayASGuidFromFields(std::unordered_map<uint32, uint32> const& values, uint32 lowField, uint32 highField)
    {
        uint32 low = 0;
        uint32 high = 0;

        if (!ReplayASGetField(values, lowField, low) || !ReplayASGetField(values, highField, high))
            return ObjectGuid::Empty;

        uint64 raw = uint64(low) | (uint64(high) << 32);
        return ObjectGuid(raw);
    }

    ReplayActor const* FindReplayASPetCapableFallbackOwner(MatchRecord const& match)
    {
        ReplayActor const* fallback = nullptr;
        uint32 count = 0;

        for (ReplayActor const& actor : match.Actors)
        {
            // Hunter, Warlock, Death Knight, Mage. Hunter/Warlock are the important 3.3.5 pet classes;
            // DK/Mage are included for ghoul/water elemental edge cases.
            if (actor.Class != CLASS_HUNTER && actor.Class != CLASS_WARLOCK && actor.Class != CLASS_DEATH_KNIGHT && actor.Class != CLASS_MAGE)
                continue;

            fallback = &actor;
            ++count;
        }

        return count == 1 ? fallback : nullptr;
    }

    ReplayActor const* FindReplayASOwnerFromAnyGuidPair(MatchRecord const& match, std::unordered_map<uint32, uint32> const& values)
    {
        // First try the known owner-style unit fields.
        ObjectGuid ownerGuid = ReplayASGuidFromFields(values, REPLAY_UNIT_FIELD_CHARMEDBY_LOW, REPLAY_UNIT_FIELD_CHARMEDBY_HIGH);
        if (ReplayActor const* owner = FindReplayActorByGuid(match, ownerGuid))
            return owner;

        ownerGuid = ReplayASGuidFromFields(values, REPLAY_UNIT_FIELD_SUMMONEDBY_LOW, REPLAY_UNIT_FIELD_SUMMONEDBY_HIGH);
        if (ReplayActor const* owner = FindReplayActorByGuid(match, ownerGuid))
            return owner;

        ownerGuid = ReplayASGuidFromFields(values, REPLAY_UNIT_FIELD_CREATEDBY_LOW, REPLAY_UNIT_FIELD_CREATEDBY_HIGH);
        if (ReplayActor const* owner = FindReplayActorByGuid(match, ownerGuid))
            return owner;

        // Some pet-like units do not reliably carry the exact owner field in every replay update.
        // Scan adjacent update-field pairs for any replay actor GUID. This is intentionally only used
        // on non-player unit update packets after the object has already failed actor matching.
        for (auto const& lowItr : values)
        {
            auto highItr = values.find(lowItr.first + 1);
            if (highItr == values.end())
                continue;

            ObjectGuid candidate(uint64(lowItr.second) | (uint64(highItr->second) << 32));
            if (ReplayActor const* owner = FindReplayActorByGuid(match, candidate))
                return owner;
        }

        // Last fallback: if this replay has exactly one pet-capable player, attach the pet frame there.
        return FindReplayASPetCapableFallbackOwner(match);
    }

    // Rage and runic power are kept x10; the frames show what the bar shows.
    uint32 ReplayASDisplayPower(uint32 powerType, uint32 value)
    {
        return powerType == POWER_RAGE || powerType == POWER_RUNIC_POWER ? value / 10 : value;
    }

    void NoteReplayDeath(PlaybackState& state, uint64 victim);
    void NoteReplayRedeal(PlaybackState& state);

    void SendReplayASPlayerStatusFromValues(Player* viewer, PlaybackState& state, ObjectGuid objectGuid, std::unordered_map<uint32, uint32> const& values)
    {
        MatchRecord const& match = state.Match;
        ReplayActor const* actor = FindReplayActorByGuid(match, objectGuid);
        if (!actor)
            return;

        ObjectGuid uiGuid = actor->FakeGuid;
        uint64 const uiRaw = uiGuid.GetRawValue();

        uint32 health = 0;
        uint32 maxHealth = 0;
        if (ReplayASGetField(values, REPLAY_UNIT_FIELD_MAXHEALTH, maxHealth) && maxHealth > 0)
            SendReplayASCommand(viewer, uiGuid, "MHP", maxHealth);

        if (ReplayASGetField(values, REPLAY_UNIT_FIELD_HEALTH, health))
        {
            uint64 const original = actor->OriginalGuid.GetRawValue();
            auto const [alive, first] = state.ActorAlive.try_emplace(original, health > 0);
            if (!first)
            {
                if (alive->second && !health)
                    NoteReplayDeath(state, original);
                alive->second = health > 0;
            }
            SendReplayASCommand(viewer, uiGuid, "CHP", health);
            SendReplayASCommand(viewer, uiGuid, "STA", health > 0 ? 1u : 0u);
        }

        // Class and power type from the unit itself (UNIT_FIELD_BYTES_0:
        // race, class, gender, display power): an All-Star life changes the
        // class in place, and a druid's form changes the power it shows.
        uint32 bytes0 = 0;
        if (ReplayASGetField(values, UNIT_FIELD_BYTES_0, bytes0))
        {
            uint32 const unitClass = (bytes0 >> 8) & 0xFF;
            uint32 const displayPower = (bytes0 >> 24) & 0xFF;

            auto classItr = state.SentClass.find(uiRaw);
            if (unitClass && (classItr == state.SentClass.end() || classItr->second != unitClass))
            {
                state.SentClass[uiRaw] = unitClass;
                SendReplayASCommand(viewer, uiGuid, "CLA", unitClass);
            }

            auto powerItr = state.SentPowerType.find(uiRaw);
            if (displayPower < MAX_POWERS && (powerItr == state.SentPowerType.end() || powerItr->second != displayPower))
            {
                state.SentPowerType[uiRaw] = displayPower;
                SendReplayASCommand(viewer, uiGuid, "PWT", displayPower);
            }
        }

        // Replays saved before the roster timeline (V3) only have the unit
        // fields: a Buffle Shuffle round's move shows as the arena-team byte
        // (PLAYER_BYTES_3 byte 3, 1 = the Alliance side, Player::SetBGTeam),
        // which a two-team arena sends every viewer alike.
        uint32 bytes3 = 0;
        if (match.FormatVersion < ARENA_REPLAY_V3_VERSION && ReplayASGetField(values, PLAYER_BYTES_3, bytes3))
        {
            uint32 const team = ((bytes3 >> 24) & 0xFF) ? uint32(ALLIANCE) : uint32(HORDE);
            ReplayActor* mutableActor = FindMutableReplayActorByFake(state.Match, uiGuid);
            if (mutableActor && mutableActor->Team != team)
            {
                NoteReplayRedeal(state);
                mutableActor->Team = team;
                SendReplayASCommand(viewer, uiGuid, "TEM", team);
                SendReplayGreenNameValueUpdate(viewer, *mutableActor);

                // A Buffle Shuffle round's new teams: the watched player's
                // party follows (it only sends when the list changed).
                if (state.SpectatedOriginal)
                    SendSpectateParty(viewer, state);
            }
        }

        // The shapeshift form (UNIT_FIELD_BYTES_2 byte 3) picks the stance or
        // form bar the spectate view shows.
        uint32 bytes2 = 0;
        if (ReplayASGetField(values, UNIT_FIELD_BYTES_2, bytes2))
        {
            uint32 const form = (bytes2 >> 24) & 0xFF;
            auto formItr = state.SentForm.find(uiRaw);
            if (formItr == state.SentForm.end() || formItr->second != form)
            {
                state.SentForm[uiRaw] = form;
                // A new form or stance shows its own main bar page.
                if (state.SpectatedOriginal && state.SpectatedOriginal == actor->OriginalGuid.GetRawValue())
                    SendSpectateBars(viewer, state);
            }
        }

        uint32 powerType = ReplayASPowerTypeForClass(actor->Class);
        if (auto powerItr = state.SentPowerType.find(uiRaw); powerItr != state.SentPowerType.end())
            powerType = powerItr->second;
        else
        {
            state.SentPowerType[uiRaw] = powerType;
            SendReplayASCommand(viewer, uiGuid, "PWT", powerType);
        }

        uint32 maxPower = 0;
        if (ReplayASGetField(values, ReplayASMaxPowerFieldForType(powerType), maxPower) && maxPower > 0)
            SendReplayASCommand(viewer, uiGuid, "MPW", ReplayASDisplayPower(powerType, maxPower));

        uint32 currentPower = 0;
        if (ReplayASGetField(values, ReplayASPowerFieldForType(powerType), currentPower))
            SendReplayASCommand(viewer, uiGuid, "CPW", ReplayASDisplayPower(powerType, currentPower));

        // UI-only target feed for the addon.
        // This uses the same verified UNIT_FIELD_TARGET pair that v23 rewrites for the default Blizzard UI.
        // Because SendReplayASForPlaybackPacket receives the already-rewritten playback packet, this target
        // may already be the fake GUID; FindReplayActorByGuid accepts original or fake.
        ObjectGuid targetGuid = ReplayASGuidFromFields(values, UNIT_FIELD_TARGET, UNIT_FIELD_TARGET + 1);
        if (targetGuid)
        {
            if (ReplayActor const* targetActor = FindReplayActorByGuid(match, targetGuid))
                SendReplayASCommand(viewer, uiGuid, "TRG", ReplayASGuidString(targetActor->FakeGuid));
            else
                SendReplayASCommand(viewer, uiGuid, "TRG", 0u);
        }
    }

    void SendReplayASPetStatusFromValues(Player* viewer, MatchRecord const& match, std::unordered_map<uint32, uint32> const& values)
    {
        ReplayActor const* owner = FindReplayASOwnerFromAnyGuidPair(match, values);
        if (!owner)
            return;

        uint32 health = 0;
        uint32 maxHealth = 0;

        if (!ReplayASGetField(values, REPLAY_UNIT_FIELD_HEALTH, health))
            return;

        uint32 pct = 0;
        if (ReplayASGetField(values, REPLAY_UNIT_FIELD_MAXHEALTH, maxHealth) && maxHealth > 0)
            pct = std::min<uint32>(100u, uint32(std::ceil(double(health) * 100.0 / double(maxHealth))));
        else
            pct = health > 0 ? 100u : 0u;

        // Send PET before PHP so the icon texture is ready before UpdatePet shows the frame.
        // 0 is the addon's generic question-mark icon; PHP is what controls visibility.
        SendReplayASCommand(viewer, owner->FakeGuid, "PET", 0u);
        SendReplayASCommand(viewer, owner->FakeGuid, "PHP", pct);
    }

    bool ReadReplayFloat(std::vector<uint8> const& payload, size_t& pos, float& value)
    {
        uint32 bits = 0;
        if (!ReadUInt32(payload, pos, bits))
            return false;
        std::memcpy(&value, &bits, sizeof(value));
        return std::isfinite(value);
    }

    bool ReadReplayXYZ(std::vector<uint8> const& payload, size_t& pos, Position& at)
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!ReadReplayFloat(payload, pos, x) || !ReadReplayFloat(payload, pos, y) || !ReadReplayFloat(payload, pos, z))
            return false;
        at.Relocate(x, y, z);
        return true;
    }

    void NoteReplayActorPosition(PlaybackState& state, ObjectGuid guid, Position const& at)
    {
        if (!at.IsPositionValid())
            return;
        if (ReplayActor const* actor = FindReplayActorByGuid(state.Match, guid))
            state.ActorPositions[actor->OriginalGuid.GetRawValue()] = at;
    }

    // A create / movement block's position (Object::BuildMovementUpdate): read
    // at the block's update flags, without moving pos.
    void NoteReplayActorCreatePosition(PlaybackState& state, std::vector<uint8> const& payload, size_t pos, ObjectGuid blockGuid)
    {
        if (!FindReplayActorByGuid(state.Match, blockGuid))
            return;

        constexpr uint16 REPLAY_UPDATEFLAG_LIVING = 0x0020;
        uint16 flags = 0;
        if (!ReadUInt16(payload, pos, flags) || !(flags & REPLAY_UPDATEFLAG_LIVING))
            return;

        // movement flags, extra movement flags, time, then x/y/z/o
        if (!HasRemaining(payload, pos, 4 + 2 + 4))
            return;
        pos += 4 + 2 + 4;

        Position at;
        float o = 0.0f;
        if (!ReadReplayXYZ(payload, pos, at) || !ReadReplayFloat(payload, pos, o))
            return;
        at.SetOrientation(o);
        NoteReplayActorPosition(state, blockGuid, at);
    }

    // A participant's movement as it plays: MSG_MOVE_* carry the mover's
    // MovementInfo, SMSG_MONSTER_MOVE (a charge, a leap) the spline's end.
    void TrackReplayActorPosition(PlaybackState& state, WorldPacket const& packet)
    {
        uint16 const opcode = packet.GetOpcode();
        if (!IsMovementLikeOpcode(opcode))
            return;
        // no MovementInfo in these: a guid and a speed or a state
        if (opcode == SMSG_FORCE_RUN_SPEED_CHANGE || opcode == SMSG_FORCE_FLIGHT_SPEED_CHANGE || opcode == SMSG_FORCE_SWIM_SPEED_CHANGE
            || opcode == SMSG_FORCE_RUN_BACK_SPEED_CHANGE || IsReplaySplineStateOpcode(opcode))
            return;

        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        size_t pos = 0;
        ObjectGuid mover;
        if (!ReadPackedGuid(payload, pos, mover) || !FindReplayActorByGuid(state.Match, mover))
            return;

        Position at;
        if (opcode != SMSG_MONSTER_MOVE)
        {
            // movement flags, extra movement flags, time, then x/y/z/o
            if (!HasRemaining(payload, pos, 4 + 2 + 4))
                return;
            pos += 4 + 2 + 4;
            float o = 0.0f;
            if (!ReadReplayXYZ(payload, pos, at) || !ReadReplayFloat(payload, pos, o))
                return;
            at.SetOrientation(o);
            NoteReplayActorPosition(state, mover, at);
            return;
        }

        // Movement::PacketBuilder::WriteMonsterMove: a byte, the start, the
        // spline id, the facing type and its data, the flags, the optional
        // animation and parabolic parts, the duration, then the path, whose
        // last point (linear: the first one written) is where it ends.
        uint8 unused = 0;
        uint32 splineId = 0;
        uint8 type = 0;
        if (!ReadUInt8(payload, pos, unused) || !ReadReplayXYZ(payload, pos, at)
            || !ReadUInt32(payload, pos, splineId) || !ReadUInt8(payload, pos, type))
            return;

        float facing = 0.0f;
        bool hasFacing = false;
        Position facingSpot;
        bool hasFacingSpot = false;
        switch (type)
        {
            case 1:                                     // stop: it is where the start says
            {
                if (auto const known = state.ActorPositions.find(FindReplayActorByGuid(state.Match, mover)->OriginalGuid.GetRawValue());
                    known != state.ActorPositions.end())
                    at.SetOrientation(known->second.GetOrientation());
                NoteReplayActorPosition(state, mover, at);
                return;
            }
            case 2:                                     // facing a spot
                if (!ReadReplayXYZ(payload, pos, facingSpot))
                    return;
                hasFacingSpot = true;
                break;
            case 3:                                     // facing a target
                if (!HasRemaining(payload, pos, 8))
                    return;
                pos += 8;
                break;
            case 4:                                     // facing an angle
                if (!ReadReplayFloat(payload, pos, facing))
                    return;
                hasFacing = true;
                break;
            default:
                break;
        }

        uint32 splineFlags = 0;
        if (!ReadUInt32(payload, pos, splineFlags))
            return;
        if (splineFlags & Movement::MoveSplineFlag::Animation)
        {
            if (!HasRemaining(payload, pos, 1 + 4))
                return;
            pos += 1 + 4;
        }
        if (!HasRemaining(payload, pos, 4))             // duration
            return;
        pos += 4;
        if (splineFlags & Movement::MoveSplineFlag::Parabolic)
        {
            if (!HasRemaining(payload, pos, 4 + 4))
                return;
            pos += 4 + 4;
        }

        uint32 count = 0;
        if (!ReadUInt32(payload, pos, count) || !count || count > 1000)
            return;

        Position end;
        if (splineFlags & Movement::MoveSplineFlag::Mask_CatmullRom)
        {
            if (!HasRemaining(payload, pos, size_t(count) * 12))
                return;
            pos += size_t(count - 1) * 12;
        }
        if (!ReadReplayXYZ(payload, pos, end))
            return;

        if (hasFacing)
            end.SetOrientation(facing);
        else if (hasFacingSpot)
            end.SetOrientation(end.GetAbsoluteAngle(&facingSpot));
        else
            end.SetOrientation(at.GetAbsoluteAngle(&end));
        NoteReplayActorPosition(state, mover, end);
    }

    // A replay saved before world states were recorded: the arena readout
    // rebuilt from the actors, the way Arena::UpdateArenaWorldState counts -
    // each squad's living members in a squad match (its line shown while it
    // has anyone), else each side's (3600 green = Horde, 3601 gold =
    // Alliance). A released ghost is dead; health not seen yet is alive.
    void UpdateLegacyReplayWorldStates(Player* viewer, PlaybackState& state)
    {
        if (state.HasRecordedWorldStates)
            return;

        constexpr uint32 GREEN = 3600, GOLD = 3601, SQUAD_SHOW_FIRST = 9431, SQUAD_ALIVE_FIRST = 9441;
        constexpr uint8 SQUADS = 4;

        bool squadMatch = false;
        std::array<uint32, SQUADS> squadAlive{};
        std::array<bool, SQUADS> squadPresent{};
        uint32 greenAlive = 0, goldAlive = 0;
        for (ReplayActor const& actor : state.Match.Actors)
        {
            uint64 const original = actor.OriginalGuid.GetRawValue();
            auto const alive = state.ActorAlive.find(original);
            bool const living = (alive == state.ActorAlive.end() || alive->second) && !state.ReleasedActors.count(original);
            if (actor.Squad < SQUADS)
            {
                squadMatch = true;
                squadPresent[actor.Squad] = true;
                squadAlive[actor.Squad] += living ? 1 : 0;
            }
            if (actor.Team == HORDE)
                greenAlive += living ? 1 : 0;
            else if (actor.Team == ALLIANCE)
                goldAlive += living ? 1 : 0;
        }

        std::vector<std::pair<uint32, uint32>> wanted;
        if (squadMatch)
        {
            for (uint8 squad = 0; squad < SQUADS; ++squad)
            {
                wanted.emplace_back(SQUAD_SHOW_FIRST + squad, squadPresent[squad] ? 1 : 0);
                wanted.emplace_back(SQUAD_ALIVE_FIRST + squad, squadAlive[squad]);
            }
        }
        else
        {
            wanted.emplace_back(GREEN, greenAlive);
            wanted.emplace_back(GOLD, goldAlive);
        }

        for (auto const& [variable, value] : wanted)
        {
            auto const sent = state.SentWorldStates.find(variable);
            if (sent != state.SentWorldStates.end() && sent->second == value)
                continue;
            state.SentWorldStates[variable] = value;

            WorldPackets::WorldState::UpdateWorldState update;
            update.VariableID = int32(variable);
            update.Value = int32(value);
            viewer->SendDirectMessage(update.Write());
        }
    }

    void NoteReplayPetOwner(PlaybackState& state, ObjectGuid pet, std::unordered_map<uint32, uint32> const& values)
    {
        if (ReplayActor const* owner = FindReplayASOwnerFromAnyGuidPair(state.Match, values))
            state.PetOwners[pet.GetRawValue()] = owner->OriginalGuid.GetRawValue();
    }

    // Who a combat log line counts for: an actor, or a pet's owner. 0: no one.
    uint64 ReplayScoreOwner(PlaybackState const& state, ObjectGuid guid)
    {
        if (ReplayActor const* actor = FindReplayActorByGuid(state.Match, guid))
            return actor->OriginalGuid.GetRawValue();
        auto const pet = state.PetOwners.find(guid.GetRawValue());
        return pet != state.PetOwners.end() ? pet->second : 0;
    }

    void NoteReplayDamage(PlaybackState& state, ObjectGuid attacker, ObjectGuid victim, uint32 damage)
    {
        uint64 const from = ReplayScoreOwner(state, attacker);
        if (!from || !damage)
            return;
        state.Scores[from].DamageDone += damage;
        if (ReplayActor const* target = FindReplayActorByGuid(state.Match, victim))
            if (target->OriginalGuid.GetRawValue() != from)
                state.LastDamager[target->OriginalGuid.GetRawValue()] = from;
    }

    void NoteReplayHealing(PlaybackState& state, ObjectGuid healer, uint32 heal, uint32 overheal)
    {
        uint64 const from = ReplayScoreOwner(state, healer);
        if (from && heal > overheal)
            state.Scores[from].HealingDone += heal - overheal;
    }

    void NoteReplayDeath(PlaybackState& state, uint64 victim)
    {
        auto const killer = state.LastDamager.find(victim);
        if (killer == state.LastDamager.end())
            return;
        ++state.Scores[killer->second].KillingBlows;
        state.LastDamager.erase(killer);
    }

    void TrackReplayScores(PlaybackState& state, WorldPacket const& packet)
    {
        uint16 const opcode = packet.GetOpcode();
        if (opcode != SMSG_SPELLNONMELEEDAMAGELOG && opcode != SMSG_ATTACKERSTATEUPDATE
            && opcode != SMSG_PERIODICAURALOG && opcode != SMSG_SPELLHEALLOG)
            return;

        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        size_t pos = 0;
        switch (opcode)
        {
            case SMSG_SPELLNONMELEEDAMAGELOG:   // target, attacker, spell, damage
            {
                ObjectGuid target, attacker;
                uint32 spell = 0, damage = 0;
                if (ReadPackedGuid(payload, pos, target) && ReadPackedGuid(payload, pos, attacker)
                    && ReadUInt32(payload, pos, spell) && ReadUInt32(payload, pos, damage))
                    NoteReplayDamage(state, attacker, target, damage);
                return;
            }
            case SMSG_ATTACKERSTATEUPDATE:      // hit info, attacker, target, damage
            {
                uint32 hitInfo = 0, damage = 0;
                ObjectGuid attacker, target;
                if (ReadUInt32(payload, pos, hitInfo) && ReadPackedGuid(payload, pos, attacker)
                    && ReadPackedGuid(payload, pos, target) && ReadUInt32(payload, pos, damage))
                    NoteReplayDamage(state, attacker, target, damage);
                return;
            }
            case SMSG_SPELLHEALLOG:             // target, healer, spell, heal, overheal
            {
                ObjectGuid target, healer;
                uint32 spell = 0, heal = 0, overheal = 0;
                if (ReadPackedGuid(payload, pos, target) && ReadPackedGuid(payload, pos, healer)
                    && ReadUInt32(payload, pos, spell) && ReadUInt32(payload, pos, heal) && ReadUInt32(payload, pos, overheal))
                    NoteReplayHealing(state, healer, heal, overheal);
                return;
            }
            case SMSG_PERIODICAURALOG:          // target, caster, spell, count, aura type, then its amounts
            {
                ObjectGuid target, caster;
                uint32 spell = 0, count = 0, auraType = 0, amount = 0, over = 0;
                if (!ReadPackedGuid(payload, pos, target) || !ReadPackedGuid(payload, pos, caster)
                    || !ReadUInt32(payload, pos, spell) || !ReadUInt32(payload, pos, count) || count != 1
                    || !ReadUInt32(payload, pos, auraType) || !ReadUInt32(payload, pos, amount) || !ReadUInt32(payload, pos, over))
                    return;
                if (auraType == SPELL_AURA_PERIODIC_DAMAGE || auraType == SPELL_AURA_PERIODIC_DAMAGE_PERCENT)
                    NoteReplayDamage(state, caster, target, amount);
                else if (auraType == SPELL_AURA_PERIODIC_HEAL || auraType == SPELL_AURA_OBS_MOD_HEALTH)
                    NoteReplayHealing(state, caster, amount, over);
                return;
            }
            default:
                return;
        }
    }

    // MSG_PVP_LOG_DATA as Battleground::BuildPvPLogDataPacket writes an
    // arena's: the two rating and team-name blocks, "not over", then a row per
    // participant (guid, killing blows, side, damage, healing, no objectives).
    // A squad match spectated from inside a squad reads the way that player's
    // own board did: their squad on one side, everyone else on the other.
    void SendReplayScoreboard(Player* viewer, PlaybackState const& state)
    {
        ReplayActor const* spectated = state.SpectatedOriginal ? FindReplayActorByOriginalGuid(state.Match, ObjectGuid(state.SpectatedOriginal)) : nullptr;
        bool const squadView = spectated && spectated->Squad != BATTLEGROUND_NO_SQUAD;
        uint8 const viewerSide = squadView && spectated->Team == HORDE ? uint8(PVP_TEAM_HORDE) : uint8(PVP_TEAM_ALLIANCE);
        uint8 const otherSide = viewerSide == PVP_TEAM_ALLIANCE ? uint8(PVP_TEAM_HORDE) : uint8(PVP_TEAM_ALLIANCE);

        // The saved team names by side: the winners' side is the one their
        // first listed member was on.
        std::array<std::string, PVP_TEAMS_COUNT> names;
        for (ReplayActor const& actor : state.Match.Actors)
        {
            if (!state.Match.WinnerGuids.count(actor.OriginalGuid.GetRawValue()))
                continue;
            uint8 const side = actor.Team == HORDE ? uint8(PVP_TEAM_HORDE) : uint8(PVP_TEAM_ALLIANCE);
            names[side] = state.Match.WinnerTeamName;
            names[side == PVP_TEAM_HORDE ? PVP_TEAM_ALLIANCE : PVP_TEAM_HORDE] = state.Match.LoserTeamName;
            break;
        }

        WorldPacket data(MSG_PVP_LOG_DATA, 1 + 2 * 12 + 2 * 16 + 1 + 4 + state.Match.Actors.size() * 29);
        data << uint8(1);                                   // arena
        for (uint8 i = 0; i < PVP_TEAMS_COUNT; ++i)
            data << uint32(0) << uint32(0) << uint32(0);    // rating lost, won, matchmaker rating
        for (uint8 i = 0; i < PVP_TEAMS_COUNT; ++i)
            data << names[i];
        data << uint8(0);                                   // not over

        data << uint32(state.Match.Actors.size());
        for (ReplayActor const& actor : state.Match.Actors)
        {
            uint8 side = actor.Team == HORDE ? uint8(PVP_TEAM_HORDE) : uint8(PVP_TEAM_ALLIANCE);
            if (squadView)
                side = actor.Squad == spectated->Squad ? viewerSide : otherSide;

            PlaybackState::ScoreLine line;
            if (auto const score = state.Scores.find(actor.OriginalGuid.GetRawValue()); score != state.Scores.end())
                line = score->second;

            data << uint64(actor.FakeGuid.GetRawValue());
            data << uint32(line.KillingBlows);
            data << uint8(side);
            data << uint32(line.DamageDone);
            data << uint32(line.HealingDone);
            data << uint32(0);                              // objectives
        }

        viewer->SendDirectMessage(&data);
    }

    void ApplyPendingScoreRequest(Player* viewer, PlaybackState const& state)
    {
        {
            std::lock_guard<std::mutex> lock(SpectateRequestLock);
            if (!ScoreRequests.erase(viewer->GetGUID().GetCounter()))
                return;
        }
        SendReplayScoreboard(viewer, state);
    }

    void UpdateReplayRounds(Player* viewer, PlaybackState& state)
    {
        uint32 standing[2] = { 0, 0 };      // gold (Alliance), green (Horde)
        uint32 seated[2] = { 0, 0 };
        for (ReplayActor const& actor : state.Match.Actors)
        {
            if (actor.Squad != BATTLEGROUND_NO_SQUAD)
                return;                     // a squad match plays no rounds
            int const side = actor.Team == ALLIANCE ? 0 : (actor.Team == HORDE ? 1 : -1);
            if (side < 0)
                continue;
            uint64 const original = actor.OriginalGuid.GetRawValue();
            auto const alive = state.ActorAlive.find(original);
            bool const living = (alive == state.ActorAlive.end() || alive->second) && !state.ReleasedActors.count(original);
            ++seated[side];
            standing[side] += living ? 1 : 0;
        }
        if (!seated[0] || !seated[1])
            return;

        bool const everyoneUp = standing[0] == seated[0] && standing[1] == seated[1];
        if (state.RoundDecided)
        {
            if (state.RoundRedealt || everyoneUp)
                state.RoundDecided = false;
            state.RoundRedealt = false;
        }
        else if (!standing[0] || !standing[1])
        {
            state.RoundDecided = true;
            state.RoundRedealt = false;
            uint32 const winner = standing[0] ? ALLIANCE : (standing[1] ? HORDE : 0);
            if (winner)
                for (ReplayActor const& actor : state.Match.Actors)
                    if (actor.Team == winner)
                        ++state.RoundWins[actor.OriginalGuid.GetRawValue()];
        }

        if (!state.SawRedeal)
            return;
        for (ReplayActor const& actor : state.Match.Actors)
        {
            uint64 const original = actor.OriginalGuid.GetRawValue();
            uint32 const wins = state.RoundWins[original];
            auto const sent = state.SentRoundWins.find(original);
            if (sent != state.SentRoundWins.end() && sent->second == wins)
                continue;
            state.SentRoundWins[original] = wins;
            SendReplayASCommand(viewer, actor.FakeGuid, "RWN", wins);
        }
    }

    bool SendReplayASStatusFromUpdatePayload(Player* viewer, PlaybackState& state, std::vector<uint8>& payload)
    {
        MatchRecord const& match = state.Match;
        constexpr uint8 REPLAY_UPDATETYPE_VALUES = 0;
        constexpr uint8 REPLAY_UPDATETYPE_MOVEMENT = 1;
        constexpr uint8 REPLAY_UPDATETYPE_CREATE_OBJECT = 2;
        constexpr uint8 REPLAY_UPDATETYPE_CREATE_OBJECT2 = 3;
        constexpr uint8 REPLAY_UPDATETYPE_OUT_OF_RANGE_OBJECTS = 4;
        constexpr uint8 REPLAY_UPDATETYPE_NEAR_OBJECTS = 5;

        size_t pos = 0;
        uint32 blockCount = 0;

        if (!ReadUInt32(payload, pos, blockCount))
            return false;

        for (uint32 block = 0; block < blockCount; ++block)
        {
            uint8 updateType = 0;
            if (!ReadUInt8(payload, pos, updateType))
                return false;

            if (updateType == REPLAY_UPDATETYPE_OUT_OF_RANGE_OBJECTS || updateType == REPLAY_UPDATETYPE_NEAR_OBJECTS)
            {
                uint32 guidCount = 0;
                if (!ReadUInt32(payload, pos, guidCount))
                    return false;

                for (uint32 i = 0; i < guidCount; ++i)
                {
                    if (!SkipPackedGuid(payload, pos))
                        return false;
                }

                continue;
            }

            ObjectGuid blockGuid;
            if (!ReadPackedGuid(payload, pos, blockGuid))
                return false;

            switch (updateType)
            {
                case REPLAY_UPDATETYPE_VALUES:
                {
                    std::unordered_map<uint32, uint32> values;
                    if (!ReplayASReadFieldMap(payload, pos, values))
                        return false;

                    if (FindReplayActorByGuid(match, blockGuid))
                        SendReplayASPlayerStatusFromValues(viewer, state, blockGuid, values);
                    else
                    {
                        NoteReplayPetOwner(state, blockGuid, values);
                        SendReplayASPetStatusFromValues(viewer, match, values);
                    }

                    break;
                }
                case REPLAY_UPDATETYPE_MOVEMENT:
                {
                    NoteReplayActorCreatePosition(state, payload, pos, blockGuid);
                    if (!SkipMovementCreateData(payload, pos, match, blockGuid))
                        return false;

                    break;
                }
                case REPLAY_UPDATETYPE_CREATE_OBJECT:
                case REPLAY_UPDATETYPE_CREATE_OBJECT2:
                {
                    uint8 objectTypeId = 0;
                    if (!ReadUInt8(payload, pos, objectTypeId))
                        return false;

                    NoteReplayActorCreatePosition(state, payload, pos, blockGuid);
                    if (!SkipMovementCreateData(payload, pos, match, blockGuid, objectTypeId))
                        return false;

                    std::unordered_map<uint32, uint32> values;
                    if (!ReplayASReadFieldMap(payload, pos, values))
                        return false;

                    if (FindReplayActorByGuid(match, blockGuid))
                        SendReplayASPlayerStatusFromValues(viewer, state, blockGuid, values);
                    else
                    {
                        NoteReplayPetOwner(state, blockGuid, values);
                        SendReplayASPetStatusFromValues(viewer, match, values);
                    }

                    break;
                }
                default:
                    return false;
            }
        }

        return true;
    }

    bool SendReplayASStatusFromPlaybackPacket(Player* viewer, WorldPacket const& packet, PlaybackState& state)
    {
        if (packet.GetOpcode() == SMSG_UPDATE_OBJECT)
        {
            std::vector<uint8> payload(packet.size());
            if (!payload.empty())
                std::memcpy(payload.data(), packet.contents(), payload.size());

            return SendReplayASStatusFromUpdatePayload(viewer, state, payload);
        }

        if (packet.GetOpcode() == SMSG_COMPRESSED_UPDATE_OBJECT)
        {
            if (packet.size() < 4)
                return false;

            std::vector<uint8> payload(packet.size());
            std::memcpy(payload.data(), packet.contents(), payload.size());

            uint32 uncompressedSize =
                uint32(payload[0]) |
                (uint32(payload[1]) << 8) |
                (uint32(payload[2]) << 16) |
                (uint32(payload[3]) << 24);

            if (!uncompressedSize || uncompressedSize > 16 * 1024 * 1024)
                return false;

            std::vector<uint8> decompressed(uncompressedSize);
            uLongf actualSize = uncompressedSize;

            int zResult = uncompress(decompressed.data(), &actualSize, payload.data() + 4, uLong(payload.size() - 4));
            if (zResult != Z_OK || actualSize != uncompressedSize)
                return false;

            return SendReplayASStatusFromUpdatePayload(viewer, state, decompressed);
        }

        return false;
    }

    bool ExtractReplayASSpell(WorldPacket const& packet, ObjectGuid& caster, uint32& spellId, int32& castTime)
    {
        // For the replay addon history, only emit the cast once.
        // SMSG_SPELL_START and SMSG_SPELL_GO both exist for the same cast, and some instant spells
        // can produce multiple GO-like packets. Sending both makes the addon history show duplicates.
        //
        // The actual replay client still receives SMSG_SPELL_GO normally; this only controls ASSUN UI feed.
        if (packet.GetOpcode() != SMSG_SPELL_START)
            return false;

        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        size_t pos = 0;
        ObjectGuid casterGuid;
        ObjectGuid casterUnit;
        if (!ReadPackedGuid(payload, pos, casterGuid))
            return false;
        if (!ReadPackedGuid(payload, pos, casterUnit))
            return false;

        uint8 castId = 0;
        uint32 castFlags = 0;
        uint32 castTimeRaw = 0;
        if (!ReadUInt8(payload, pos, castId))
            return false;
        if (!ReadUInt32(payload, pos, spellId))
            return false;
        if (!ReadUInt32(payload, pos, castFlags))
            return false;
        if (!ReadUInt32(payload, pos, castTimeRaw))
            return false;

        caster = casterUnit.IsPlayer() ? casterUnit : casterGuid;
        castTime = packet.GetOpcode() == SMSG_SPELL_START ? int32(castTimeRaw) : 0;
        return caster.IsPlayer() && spellId != 0;
    }

    bool ExtractReplayASAttackStart(WorldPacket const& packet, ObjectGuid& attacker, ObjectGuid& victim)
    {
        if (packet.GetOpcode() != SMSG_ATTACK_START || packet.size() < 16)
            return false;

        std::vector<uint8> payload(packet.size());
        std::memcpy(payload.data(), packet.contents(), payload.size());

        uint64 a = 0;
        uint64 v = 0;
        if (!ReadUInt64At(payload, 0, a) || !ReadUInt64At(payload, 8, v))
            return false;

        attacker = ObjectGuid(a);
        victim = ObjectGuid(v);
        return attacker.IsPlayer();
    }


    struct ReplayASAuraSlotState
    {
        uint32 SpellId = 0;
        uint8 IsDebuff = 0;
        uint8 Stack = 0;
        std::string Caster = "0";
    };

    std::unordered_map<uint64, ReplayASAuraSlotState> ReplayASAuraSlotCache;

    uint64 ReplayASAuraCacheKey(Player* viewer, ObjectGuid targetGuid, uint8 slot)
    {
        uint64 viewerPart = viewer ? uint64(viewer->GetGUID().GetCounter()) : 0;
        return (viewerPart << 40) ^ (targetGuid.GetRawValue() << 8) ^ uint64(slot);
    }

    bool ReplayASShouldShowAuraInDefaultFrame(uint32 spellId, uint8 flags, uint32 maxDurationMs, uint32 remainingMs)
    {
        constexpr uint32 REPLAY_SPELL_GHOST = 8326;
        constexpr uint8 REPLAY_AFLAG_EFFECT1  = 0x01;
        constexpr uint8 REPLAY_AFLAG_EFFECT2  = 0x02;
        constexpr uint8 REPLAY_AFLAG_EFFECT3  = 0x04;
        constexpr uint8 REPLAY_AFLAG_POSITIVE = 0x10;
        constexpr uint8 REPLAY_AFLAG_NEGATIVE = 0x80;

        if (spellId == REPLAY_SPELL_GHOST)
            return false;

        bool hasEffect = (flags & (REPLAY_AFLAG_EFFECT1 | REPLAY_AFLAG_EFFECT2 | REPLAY_AFLAG_EFFECT3)) != 0;
        bool hasDefaultFramePolarity = (flags & (REPLAY_AFLAG_POSITIVE | REPLAY_AFLAG_NEGATIVE)) != 0;

        if (!hasEffect || !hasDefaultFramePolarity)
            return false;

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo)
            return false;

        constexpr uint32 REPLAY_SPELL_ATTR0_PASSIVE = 0x00000040;
        constexpr uint32 REPLAY_SPELL_ATTR0_HIDDEN_CLIENTSIDE = 0x00000080;

        if (spellInfo->Attributes & (REPLAY_SPELL_ATTR0_PASSIVE | REPLAY_SPELL_ATTR0_HIDDEN_CLIENTSIDE))
            return false;

        return true;
    }

    void SendReplayASAuraCommand(Player* viewer, ObjectGuid targetGuid, uint8 remove, uint8 stack, uint32 remainingMs,
        uint32 maxDurationMs, uint32 spellId, uint8 dispelType, uint8 isDebuff, std::string const& caster)
    {
        std::ostringstream ss;
        ss << uint32(remove) << ","
           << uint32(stack) << ","
           << remainingMs << ","
           << maxDurationMs << ","
           << spellId << ","
           << uint32(dispelType) << ","
           << uint32(isDebuff) << ","
           << caster;

        SendReplayASCommand(viewer, targetGuid, "AUR", ss.str());
    }

    bool SendReplayASAurasFromPlaybackPacket(Player* viewer, WorldPacket const& packet, MatchRecord const& match)
    {
        // Aura packet layout in this branch:
        //   SMSG_AURA_UPDATE_ALL: packed target guid, then repeated AuraApplication::BuildUpdatePacket()
        //   SMSG_AURA_UPDATE:     packed target guid, then one AuraApplication::BuildUpdatePacket()
        //
        // BuildUpdatePacket:
        //   uint8 slot
        //   uint32 spellId
        //   if spellId == 0: remove
        //   uint8 flags
        //   uint8 casterLevel
        //   uint8 stackOrCharges
        //   if !(flags & AFLAG_CASTER): packed caster guid
        //   if flags & AFLAG_DURATION: uint32 maxDuration, uint32 durationRemaining
        if (packet.GetOpcode() != SMSG_AURA_UPDATE && packet.GetOpcode() != SMSG_AURA_UPDATE_ALL)
            return false;        constexpr uint8 REPLAY_AFLAG_EFFECT1  = 0x01;
        constexpr uint8 REPLAY_AFLAG_EFFECT2  = 0x02;
        constexpr uint8 REPLAY_AFLAG_EFFECT3  = 0x04;
        constexpr uint8 REPLAY_AFLAG_CASTER   = 0x08;
        constexpr uint8 REPLAY_AFLAG_POSITIVE = 0x10;
        constexpr uint8 REPLAY_AFLAG_DURATION = 0x20;
        constexpr uint8 REPLAY_AFLAG_NEGATIVE = 0x80;
std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        size_t pos = 0;
        ObjectGuid targetGuid;
        if (!ReadPackedGuid(payload, pos, targetGuid))
            return false;

        ReplayActor const* targetActor = FindReplayActorByGuid(match, targetGuid);
        if (!targetActor)
            return false;

        ObjectGuid uiGuid = targetActor->FakeGuid;

        bool sentAny = false;
        while (pos < payload.size())
        {
            uint8 slot = 0;
            if (!ReadUInt8(payload, pos, slot))
                return sentAny;

            uint32 spellId = 0;
            if (!ReadUInt32(payload, pos, spellId))
                return sentAny;

            uint64 cacheKey = ReplayASAuraCacheKey(viewer, uiGuid, slot);

            if (spellId == 0)
            {
                auto itr = ReplayASAuraSlotCache.find(cacheKey);
                if (itr != ReplayASAuraSlotCache.end() && itr->second.SpellId)
                {
                    SendReplayASAuraCommand(viewer, uiGuid, 1, itr->second.Stack, 0, 0, itr->second.SpellId, 0,
                        itr->second.IsDebuff, itr->second.Caster);
                    ReplayASAuraSlotCache.erase(itr);
                    sentAny = true;
                }

                continue;
            }

            uint8 flags = 0;
            uint8 casterLevel = 0;
            uint8 stackOrCharges = 0;

            if (!ReadUInt8(payload, pos, flags) || !ReadUInt8(payload, pos, casterLevel) || !ReadUInt8(payload, pos, stackOrCharges))
                return sentAny;

            ObjectGuid casterGuid;
            std::string casterString = "0";

            if (!(flags & REPLAY_AFLAG_CASTER))
            {
                if (!ReadPackedGuid(payload, pos, casterGuid))
                    return sentAny;

                if (ReplayActor const* casterActor = FindReplayActorByGuid(match, casterGuid))
                    casterString = ReplayASGuidString(casterActor->FakeGuid);
                else if (casterGuid)
                    casterString = ReplayASGuidString(casterGuid);
            }
            else
            {
                casterString = ReplayASGuidString(uiGuid);
            }

            uint32 maxDurationMs = 0;
            uint32 remainingMs = 0;

            if (flags & REPLAY_AFLAG_DURATION)
            {
                if (!ReadUInt32(payload, pos, maxDurationMs) || !ReadUInt32(payload, pos, remainingMs))
                    return sentAny;
            }            if (!ReplayASShouldShowAuraInDefaultFrame(spellId, flags, maxDurationMs, remainingMs))
            {
                auto itr = ReplayASAuraSlotCache.find(cacheKey);
                if (itr != ReplayASAuraSlotCache.end())
                {
                    SendReplayASAuraCommand(viewer, uiGuid, 1, itr->second.Stack, 0, 0, itr->second.SpellId, 0,
                        itr->second.IsDebuff, itr->second.Caster);
                    ReplayASAuraSlotCache.erase(itr);
                }

                continue;
            }

            uint8 isDebuff = (flags & REPLAY_AFLAG_NEGATIVE) ? 1 : 0;
            // The aura packet does not include the dispel type in this branch. The addon still shows a normal icon border.
            uint8 dispelType = 0;

            ReplayASAuraSlotState state;
            state.SpellId = spellId;
            state.IsDebuff = isDebuff;
            state.Stack = stackOrCharges;
            state.Caster = casterString;
            ReplayASAuraSlotCache[cacheKey] = state;

            SendReplayASAuraCommand(viewer, uiGuid, 0, stackOrCharges, remainingMs, maxDurationMs, spellId, dispelType, isDebuff, casterString);
            sentAny = true;

            (void)casterLevel;
            (void)REPLAY_AFLAG_POSITIVE;
        }

        return sentAny;
    }

    // The spectated player's casts, for the viewer's own cast bar
    // (CenturionReplaySpectate.lua drives CastingBarFrame from them; the start
    // is the SPE line every cast already sends):
    //   CSG=spell              SMSG_SPELL_GO - the cast went off
    //   CSF=spell,result       SMSG_SPELL_FAILURE / FAILED_OTHER - interrupted
    //   CSD=ms                 SMSG_SPELL_DELAYED - pushback
    //   CHS=spell,durationMs   MSG_CHANNEL_START
    //   CHU=remainingMs        MSG_CHANNEL_UPDATE (0 = the channel ended)
    void SendSpectateCastEvents(Player* viewer, WorldPacket const& packet, PlaybackState& state)
    {
        if (!state.SpectatedOriginal)
            return;

        uint16 const opcode = packet.GetOpcode();
        if (opcode != SMSG_SPELL_GO && opcode != SMSG_SPELL_FAILURE && opcode != SMSG_SPELL_FAILED_OTHER
            && opcode != SMSG_SPELL_DELAYED && opcode != MSG_CHANNEL_START && opcode != MSG_CHANNEL_UPDATE)
            return;

        ReplayActor const* actor = FindMutableReplayActorByOriginal(state.Match, state.SpectatedOriginal);
        if (!actor)
            return;

        std::vector<uint8> payload(packet.size());
        if (!payload.empty())
            std::memcpy(payload.data(), packet.contents(), payload.size());

        size_t pos = 0;
        ObjectGuid caster;
        if (!ReadPackedGuid(payload, pos, caster))
            return;

        if (opcode == SMSG_SPELL_GO)
        {
            // caster (an item for an item's spell), then the unit casting it
            ObjectGuid casterUnit;
            uint8 castId = 0;
            uint32 spell = 0;
            if (!ReadPackedGuid(payload, pos, casterUnit) || !ReadUInt8(payload, pos, castId) || !ReadUInt32(payload, pos, spell))
                return;
            if (casterUnit != actor->FakeGuid && caster != actor->FakeGuid)
                return;
            SendReplayASCommand(viewer, actor->FakeGuid, "CSG", spell);
            return;
        }

        if (caster != actor->FakeGuid)
            return;

        switch (opcode)
        {
            case SMSG_SPELL_FAILURE:
            case SMSG_SPELL_FAILED_OTHER:
            {
                uint8 castCount = 0;
                uint32 spell = 0;
                uint8 result = 0;
                if (!ReadUInt8(payload, pos, castCount) || !ReadUInt32(payload, pos, spell) || !ReadUInt8(payload, pos, result))
                    return;
                SendReplayASCommand(viewer, actor->FakeGuid, "CSF", std::to_string(spell) + "," + std::to_string(uint32(result)));
                return;
            }
            case SMSG_SPELL_DELAYED:
            {
                uint32 delay = 0;
                if (ReadUInt32(payload, pos, delay))
                    SendReplayASCommand(viewer, actor->FakeGuid, "CSD", delay);
                return;
            }
            case MSG_CHANNEL_START:
            {
                uint32 spell = 0;
                uint32 duration = 0;
                if (ReadUInt32(payload, pos, spell) && ReadUInt32(payload, pos, duration))
                    SendReplayASCommand(viewer, actor->FakeGuid, "CHS", std::to_string(spell) + "," + std::to_string(duration));
                return;
            }
            case MSG_CHANNEL_UPDATE:
            {
                uint32 remaining = 0;
                if (ReadUInt32(payload, pos, remaining))
                    SendReplayASCommand(viewer, actor->FakeGuid, "CHU", remaining);
                return;
            }
            default:
                return;
        }
    }

    void SendReplayASForPlaybackPacket(Player* viewer, WorldPacket const& packet, PlaybackState& state)
    {
        MatchRecord const& match = state.Match;

        SendSpectateCastEvents(viewer, packet, state);
        TrackReplayActorPosition(state, packet);
        TrackReplayScores(state, packet);

        // Feed real HP / max HP / power / max power / pet HP to the replay addon from the same
        // update-object packets that make replay actors move/render.
        SendReplayASStatusFromPlaybackPacket(viewer, packet, state);

        // Feed replay aura packets into WoW-style buff/debuff rows.
        SendReplayASAurasFromPlaybackPacket(viewer, packet, match);

        ObjectGuid caster;
        uint32 spellId = 0;
        int32 castTime = 0;
        if (ExtractReplayASSpell(packet, caster, spellId, castTime) && IsReplayActorGuid(match, caster))
        {
            SendReplayASCommand(viewer, caster, "SPE", std::to_string(spellId) + "," + std::to_string(castTime));
            return;
        }

        ObjectGuid attacker;
        ObjectGuid victim;
        if (ExtractReplayASAttackStart(packet, attacker, victim) && IsReplayActorGuid(match, attacker))
        {
            if (victim.IsPlayer())
            {
                if (ReplayActor const* victimActor = FindReplayActorByGuid(match, victim))
                    SendReplayASCommand(viewer, attacker, "TRG", ReplayASGuidString(victimActor->FakeGuid));
                else
                    SendReplayASCommand(viewer, attacker, "TRG", ReplayASGuidString(victim));
            }

            // 6603 = Attack. This gives the replay UI an icon/history tick for melee starts.
            SendReplayASCommand(viewer, attacker, "SPE", "6603,0");
            return;
        }
    }

    bool TrySendFakeNameQueryResponse(WorldSession* session, ObjectGuid guid)
    {
        if (!session || !session->GetPlayer())
            return false;

        uint32 viewerLowGuid = session->GetPlayer()->GetGUID().GetCounter();
        auto active = ActiveReplays.find(viewerLowGuid);
        if (active == ActiveReplays.end())
            return false;

        for (ReplayActor const& actor : active->second.Match.Actors)
        {
            if (actor.FakeGuid == guid)
            {
                SendReplayNameResponse(session, actor);
                return true;
            }
        }

        return false;
    }

    void FinishPlaybackForViewer(uint32 viewerLowGuid, PlaybackState& state)
    {
        state.Finished = true;

        Player* viewer = ObjectAccessor::FindPlayerByLowGUID(viewerLowGuid);
        if (!viewer || !viewer->GetSession())
            return;

        ChatHandler(viewer->GetSession()).PSendSysMessage("Replay finished. Staying in the replay instance so the final frame remains visible; teleport back to Gurubashi when you're done.");
    }

    std::string EscapeReplaySqlString(std::string value)
    {
        CharacterDatabase.EscapeString(value);
        return value;
    }

    // Who won, per actor. Not "the actor's team == the winning team": a Buffle
    // Shuffle moves people between the teams every round and is won on rounds,
    // a Four Corners match is won by one squad of the two that share a side.
    // Battleground::IsWinningParticipant answers both, given the team the
    // actor finished on (its last roster entry).
    std::unordered_set<uint64> ReplayWinningActors(Battleground const* bg, MatchRecord const& match, uint32 winner)
    {
        std::unordered_set<uint64> winners;
        for (ReplayActor const& actor : match.Actors)
        {
            uint64 const raw = actor.OriginalGuid.GetRawValue();
            uint32 team = actor.Team;
            if (auto itr = match.LastRoster.find(raw); itr != match.LastRoster.end())
                team = itr->second.Team;

            if (bg->IsWinningParticipant(actor.OriginalGuid, team, winner))
                winners.insert(raw);
        }
        return winners;
    }

    std::string JoinActorGuidList(MatchRecord const& match, std::unordered_set<uint64> const& winners, bool winningSide)
    {
        constexpr size_t kGuidColumnSize = 255;

        std::string out;
        for (ReplayActor const& actor : match.Actors)
        {
            if ((winners.count(actor.OriginalGuid.GetRawValue()) != 0) != winningSide)
                continue;
            if (match.UnlistedActorGuids.count(actor.OriginalGuid.GetRawValue()))
                continue;

            // A bot as "b<guid>.<class>.<name>": a bot copy's guid may later be
            // a real character's, so the replay list shows the class and name
            // kept here (ReplayPlayerList), and no character id matches it.
            std::string guid = std::to_string(actor.OriginalGuid.GetRawValue());
            if (match.BotActorGuids.count(actor.OriginalGuid.GetRawValue()))
            {
                std::string name = actor.Name;
                name.erase(std::remove_if(name.begin(), name.end(), [](char c)
                {
                    return c == ':' || c == '|' || c == ';' || c == ',' || c == '.' || c == '\'';
                }), name.end());
                guid = Trinity::StringFormat("b{}.{}.{}", guid, uint32(actor.Class), name);
            }
            std::string_view const separator = out.empty() ? "" : ", ";
            if (out.size() + separator.size() + guid.size() > kGuidColumnSize)
                break;

            out += separator;
            out += guid;
        }

        return out;
    }

    // A name carries the family name after a space ("Jahzir Frostmask"), so the
    // names are set apart by commas, and the list stops at the last whole name
    // that fits the varchar(255) team-name column of character_arena_replays.
    std::string JoinActorNameList(MatchRecord const& match, std::unordered_set<uint64> const& winners, bool winningSide)
    {
        constexpr size_t kTeamNameColumnSize = 255;

        std::string out;
        for (ReplayActor const& actor : match.Actors)
        {
            if ((winners.count(actor.OriginalGuid.GetRawValue()) != 0) != winningSide)
                continue;

            std::string_view const separator = out.empty() ? "" : ", ";
            if (out.size() + separator.size() + actor.Name.size() > kTeamNameColumnSize)
                break;

            out += separator;
            out += actor.Name;
        }

        return out.empty() ? "Unknown" : out;
    }

    uint32 NormalizeReplayWinnerTeam(MatchRecord const& match, uint32 winner)
    {
        if (winner == ALLIANCE || winner == HORDE)
            return winner;

        for (ReplayActor const& actor : match.Actors)
            if (actor.Team == ALLIANCE)
                return ALLIANCE;

        for (ReplayActor const& actor : match.Actors)
            if (actor.Team == HORDE)
                return HORDE;

        return ALLIANCE;
    }

    void GetReplayTeamInfo(Battleground* bg, MatchRecord const& match, uint32 team, std::unordered_set<uint64> const& winners,
        bool winningSide, std::string& teamName, uint32& rating, uint32& mmr)
    {
        teamName.clear();
        rating = 0;
        mmr = 0;

        if (bg && bg->isArena() && bg->isRated())
        {
            // A rated squad match has an arena team per squad: the winner's is
            // named, the losing side is several teams and goes by its players.
            uint32 arenaTeamId = 0;
            if (!bg->IsSquadMatch())
            {
                arenaTeamId = bg->GetArenaTeamIdForTeam(team);
                mmr = bg->GetArenaMatchmakerRating(team);
            }
            else if (winningSide && bg->GetWinnerSquad() != BATTLEGROUND_NO_SQUAD)
            {
                arenaTeamId = bg->GetSquadArenaTeamId(bg->GetWinnerSquad());
                mmr = bg->GetSquadMatchmakerRating(bg->GetWinnerSquad());
            }

            if (ArenaTeam* arenaTeam = arenaTeamId ? sArenaTeamMgr->GetArenaTeamById(arenaTeamId) : nullptr)
            {
                teamName = arenaTeam->GetName();
                rating = arenaTeam->GetRating();
            }
        }

        if (teamName.empty())
            teamName = JoinActorNameList(match, winners, winningSide);
    }

    uint32 GetNextArenaReplayIdForMessage()
    {
        QueryResult result = CharacterDatabase.Query("SELECT COALESCE(MAX(`id`), 0) FROM `character_arena_replays`");
        if (!result)
            return 0;

        return (*result)[0].GetUInt32() + 1;
    }

    bool ReplayExistsInAcTable(uint32 replayId)
    {
        QueryResult result = CharacterDatabase.PQuery("SELECT `id` FROM `character_arena_replays` WHERE `id` = {} LIMIT 1", replayId);
        return bool(result);
    }

    std::vector<uint32> LoadSavedReplayIds(uint32 characterId)
    {
        std::vector<uint32> replayIds;
        QueryResult result = CharacterDatabase.PQuery(
            "SELECT `replay_id` FROM `character_saved_replays` WHERE `character_id` = {} ORDER BY `id` DESC LIMIT 20", characterId);

        if (!result)
            return replayIds;

        do
        {
            replayIds.push_back((*result)[0].GetUInt32());
        }
        while (result->NextRow());

        return replayIds;
    }

    void FavoriteReplayForPlayer(Player* player, uint32 replayId)
    {
        if (!player || !player->GetSession())
            return;

        ChatHandler handler(player->GetSession());

        if (!ReplayExistsInAcTable(replayId))
        {
            (void)0; // replay system message removed
            return;
        }

        CharacterDatabase.Execute(
            "INSERT IGNORE INTO `character_saved_replays` (`character_id`, `replay_id`) VALUES ({}, {})",
            player->GetGUID().GetCounter(), replayId);

        (void)0; // replay system message removed
    }

    void DeleteOldArenaReplaysFromConfig()
    {
        int32 daysConfig = sConfigMgr->GetIntDefault("ArenaReplay.DeleteReplaysAfterDays", 30);
        uint32 days = daysConfig > 0 ? uint32(daysConfig) : 0;
        if (!days)
            return;

        bool deleteSaved = sConfigMgr->GetBoolDefault("ArenaReplay.DeleteSavedReplays", false);

        if (deleteSaved)
        {
            CharacterDatabase.Execute(
                "DELETE FROM `character_arena_replays` WHERE `timestamp` < (NOW() - INTERVAL {} DAY)", days);
            CharacterDatabase.Execute(
                "DELETE FROM `character_saved_replays` WHERE `replay_id` NOT IN (SELECT `id` FROM `character_arena_replays`)");
        }
        else
        {
            CharacterDatabase.Execute(
                "DELETE FROM `character_arena_replays` "
                "WHERE `timestamp` < (NOW() - INTERVAL {} DAY) "
                "AND `id` NOT IN (SELECT `replay_id` FROM `character_saved_replays`)", days);
        }
    }

    void SerializeMatchData(MatchRecord const& match, ByteBuffer& buffer)
    {
        buffer << uint32(ARENA_REPLAY_V2_MAGIC);
        buffer << uint32(ARENA_REPLAY_V3_VERSION);

        buffer << uint32(match.Actors.size());
        for (ReplayActor const& actor : match.Actors)
        {
            buffer << uint64(actor.OriginalGuid.GetRawValue());
            buffer << actor.Name;
            buffer << uint8(actor.Race);
            buffer << uint8(actor.Class);
            buffer << uint8(actor.Gender);
            buffer << uint32(actor.Team);
            buffer << uint8(actor.Squad);
        }

        buffer << uint32(match.Packets.size());
        for (PacketRecord const& frame : match.Packets)
        {
            buffer << uint32(frame.Packet.size());
            buffer << uint32(frame.TimestampMs);
            buffer << uint16(frame.Packet.GetOpcode());

            if (frame.Packet.size() > 0)
                buffer.append(frame.Packet.contents(), frame.Packet.size());
        }

        buffer << uint32(match.RosterEvents.size());
        for (ReplayRosterEvent const& event : match.RosterEvents)
        {
            buffer << uint32(event.TimestampMs);
            buffer << uint64(event.Guid);
            buffer << uint32(event.Team);
            buffer << uint8(event.Squad);
            buffer << uint8(event.Race);
            buffer << uint8(event.Class);
            buffer << uint8(event.Gender);
            buffer << event.Name;
        }

        buffer << uint32(match.BarSnapshots.size());
        for (ReplayBarSnapshot const& snapshot : match.BarSnapshots)
        {
            buffer << uint32(snapshot.TimestampMs);
            buffer << uint64(snapshot.Guid);
            buffer << uint16(snapshot.Buttons.size());
            for (ReplayBarButton const& button : snapshot.Buttons)
            {
                buffer << uint8(button.Slot);
                buffer << uint32(button.Packed);
                buffer << button.MacroName;
                buffer << button.MacroIcon;
                buffer << uint32(button.MacroSpell);
            }
        }

        buffer << uint32(match.CooldownEvents.size());
        for (ReplayCooldownEvent const& event : match.CooldownEvents)
        {
            buffer << uint32(event.TimestampMs);
            buffer << uint64(event.Guid);
            buffer << uint8(event.Kind);
            buffer << uint32(event.Id);
            buffer << uint32(event.RemainingMs);
        }
    }

    // The V3 timelines after the packets. A replay whose tail is cut short
    // keeps its packets and whatever timeline entries read whole.
    void DeserializeV3Timelines(MatchRecord& record, ByteBuffer& buffer)
    {
        try
        {
            uint32 rosterCount = 0;
            buffer >> rosterCount;
            for (uint32 i = 0; i < rosterCount; ++i)
            {
                ReplayRosterEvent event;
                buffer >> event.TimestampMs;
                buffer >> event.Guid;
                buffer >> event.Team;
                buffer >> event.Squad;
                buffer >> event.Race;
                buffer >> event.Class;
                buffer >> event.Gender;
                buffer >> event.Name;
                record.RosterEvents.push_back(std::move(event));
            }

            uint32 barCount = 0;
            buffer >> barCount;
            for (uint32 i = 0; i < barCount; ++i)
            {
                ReplayBarSnapshot snapshot;
                uint16 buttonCount = 0;
                buffer >> snapshot.TimestampMs;
                buffer >> snapshot.Guid;
                buffer >> buttonCount;
                for (uint16 b = 0; b < buttonCount; ++b)
                {
                    ReplayBarButton button;
                    buffer >> button.Slot;
                    buffer >> button.Packed;
                    buffer >> button.MacroName;
                    buffer >> button.MacroIcon;
                    buffer >> button.MacroSpell;
                    snapshot.Buttons.push_back(std::move(button));
                }
                record.BarSnapshots.push_back(std::move(snapshot));
            }

            uint32 cooldownCount = 0;
            buffer >> cooldownCount;
            for (uint32 i = 0; i < cooldownCount; ++i)
            {
                ReplayCooldownEvent event;
                buffer >> event.TimestampMs;
                buffer >> event.Guid;
                buffer >> event.Kind;
                buffer >> event.Id;
                buffer >> event.RemainingMs;
                record.CooldownEvents.push_back(event);
            }
        }
        catch (ByteBufferException const&)
        {
            TC_LOG_ERROR("arena.replay", "Replay V3 timelines cut short: roster={} bars={} cooldowns={}",
                uint32(record.RosterEvents.size()), uint32(record.BarSnapshots.size()), uint32(record.CooldownEvents.size()));
        }

        // Recorded in time order, but the playback cursors rely on it.
        auto byTime = [](auto const& left, auto const& right) { return left.TimestampMs < right.TimestampMs; };
        std::stable_sort(record.RosterEvents.begin(), record.RosterEvents.end(), byTime);
        std::stable_sort(record.BarSnapshots.begin(), record.BarSnapshots.end(), byTime);
        std::stable_sort(record.CooldownEvents.begin(), record.CooldownEvents.end(), byTime);
    }

    void DeserializeV1Frames(MatchRecord& record, ByteBuffer& buffer)
    {
        uint32 packetSize = 0;
        uint32 packetTimestamp = 0;
        uint16 opcode = 0;

        while (buffer.rpos() <= buffer.size() - 1)
        {
            if (buffer.size() - buffer.rpos() < 10)
                break;

            buffer >> packetSize;
            buffer >> packetTimestamp;
            buffer >> opcode;

            WorldPacket packet(opcode, packetSize);
            if (packetSize > 0)
            {
                if (buffer.size() - buffer.rpos() < packetSize)
                    break;

                std::vector<uint8> tmp(packetSize, 0);
                buffer.read(tmp.data(), packetSize);
                packet.append(tmp.data(), packetSize);
            }

            record.Packets.push_back({ packetTimestamp, packet });
        }
    }

    bool DeserializeMatchDataFromBytes(MatchRecord& record, uint32 arenaTypeId, uint32 typeId, uint32 mapId, std::vector<uint8> const& data)
    {
        record.ArenaTypeId = uint8(arenaTypeId);
        record.TypeId = BattlegroundTypeId(typeId);
        record.MapId = mapId;

        if (data.empty())
            return false;

        ByteBuffer buffer;
        buffer.append(data.data(), data.size());

        if (buffer.size() < 4)
            return false;

        uint32 magic = 0;
        buffer >> magic;

        if (magic != ARENA_REPLAY_V2_MAGIC)
        {
            buffer.rpos(0);
            record.FormatVersion = 1;
            DeserializeV1Frames(record, buffer);
            return !record.Packets.empty();
        }

        uint32 version = 0;
        buffer >> version;
        record.FormatVersion = version;

        if (version != ARENA_REPLAY_V2_VERSION && version != ARENA_REPLAY_V3_VERSION)
        {
            TC_LOG_ERROR("arena.replay", "Unsupported arena replay version {}", version);
            return false;
        }

        uint32 actorCount = 0;
        buffer >> actorCount;

        for (uint32 i = 0; i < actorCount; ++i)
        {
            uint64 originalRaw = 0;
            ReplayActor actor;

            buffer >> originalRaw;
            actor.OriginalGuid = ObjectGuid(originalRaw);
            buffer >> actor.Name;
            buffer >> actor.Race;
            buffer >> actor.Class;
            buffer >> actor.Gender;
            buffer >> actor.Team;
            if (version >= ARENA_REPLAY_V3_VERSION)
                buffer >> actor.Squad;

            record.Actors.push_back(actor);
        }

        uint32 packetCount = 0;
        buffer >> packetCount;

        bool packetsWhole = true;
        for (uint32 i = 0; i < packetCount; ++i)
        {
            if (buffer.size() - buffer.rpos() < 10)
            {
                packetsWhole = false;
                break;
            }

            uint32 packetSize = 0;
            uint32 packetTimestamp = 0;
            uint16 opcode = 0;

            buffer >> packetSize;
            buffer >> packetTimestamp;
            buffer >> opcode;

            WorldPacket packet(opcode, packetSize);
            if (packetSize > 0)
            {
                if (buffer.size() - buffer.rpos() < packetSize)
                {
                    packetsWhole = false;
                    break;
                }

                std::vector<uint8> tmp(packetSize, 0);
                buffer.read(tmp.data(), packetSize);
                packet.append(tmp.data(), packetSize);
            }

            record.Packets.push_back({ packetTimestamp, packet });
        }

        if (version >= ARENA_REPLAY_V3_VERSION && packetsWhole)
            DeserializeV3Timelines(record, buffer);

        return !record.Packets.empty();
    }

    bool DeserializeMatchDataFromAcBase32(MatchRecord& record, Field* fields)
    {
        std::string encoded = fields[4].GetString();
        Optional<std::vector<uint8>> decoded = Trinity::Encoding::Base32::Decode(encoded);
        if (!decoded)
            return false;

        uint32 contentSize = fields[3].GetUInt32();
        if (contentSize && decoded->size() != contentSize)
            TC_LOG_ERROR("arena.replay", "Replay contentSize mismatch id={} contentSize={} decodedSize={}",
                fields[0].GetUInt32(), contentSize, uint32(decoded->size()));

        return DeserializeMatchDataFromBytes(record, fields[1].GetUInt32(), fields[2].GetUInt32(), fields[5].GetUInt32(), *decoded);
    }

    std::vector<uint32> LoadLast10Replays()
    {
        std::vector<uint32> replayIds;

        QueryResult result = CharacterDatabase.Query("SELECT `id` FROM `character_arena_replays` ORDER BY `id` DESC LIMIT 10");
        if (!result)
            return replayIds;

        do
        {
            replayIds.push_back((*result)[0].GetUInt32());
        }
        while (result->NextRow());

        return replayIds;
    }

    bool LoadReplayDataForPlayer(Player* player, uint32 matchId, MatchRecord& record)
    {
        // AC-style table only.
        QueryResult result = CharacterDatabase.PQuery(
            "SELECT `id`, `arenaTypeId`, `typeId`, `contentSize`, `contents`, `mapId`, `timesWatched`, "
            "`winnerTeamName`, `loserTeamName`, `winnerPlayerGuids` "
            "FROM `character_arena_replays` WHERE `id` = {} LIMIT 1", matchId);

        if (!result)
        {
            (void)0; // replay system message removed
            return false;
        }

        Field* fields = result->Fetch();
        if (!fields || !DeserializeMatchDataFromAcBase32(record, fields))
        {
            (void)0; // replay system message removed
            return false;
        }

        CharacterDatabase.Execute("UPDATE `character_arena_replays` SET `timesWatched` = `timesWatched` + 1 WHERE `id` = {}", matchId);

        record.WinnerTeamName = fields[7].GetString();
        record.LoserTeamName = fields[8].GetString();
        for (std::string_view guid : Trinity::Tokenize(fields[9].GetStringView(), ',', false))
        {
            while (!guid.empty() && guid.front() == ' ')
                guid.remove_prefix(1);
            // A bot: "b<guid>.<class>.<name>" (JoinActorGuidList).
            if (!guid.empty() && guid.front() == 'b')
                guid = guid.substr(1, guid.find('.') == std::string_view::npos ? std::string_view::npos : guid.find('.') - 1);
            if (Optional<uint64> raw = Trinity::StringTo<uint64>(guid))
                record.WinnerGuids.insert(*raw);
        }

        if (record.Packets.empty())
        {
            (void)0; // replay system message removed
            return false;
        }

        if (record.Actors.empty())
            (void)0; // replay system message removed

        AssignFakeGuids(record, player->GetGUID().GetCounter());

        ReplayAudit const audit = BuildReplayAudit(record);

        (void)0; // replay system message removed

        if (!audit.AuraPackets)
            (void)0; // replay system message removed

        (void)0; // replay system message removed
        return true;
    }

    bool StartReplay(Player* player, uint32 replayId)
    {
        if (!player || !player->GetSession())
            return false;

        ChatHandler handler(player->GetSession());

        MatchRecord record;
        if (!LoadReplayDataForPlayer(player, replayId, record))
            return false;

        Battleground* bg = sBattlegroundMgr->CreateNewBattleground(record.TypeId, GetBattlegroundBracketByLevel(record.MapId, 60), record.ArenaTypeId, false);
        if (!bg)
        {
            (void)0; // replay system message removed
            handler.SetSentErrorMessage(true);
            return false;
        }

        uint32 viewerLowGuid = player->GetGUID().GetCounter();

        // Replay entry bypasses the normal battleground queue/join path.
        // Normal BG exit uses Player::GetBattlegroundEntryPoint(), so save the viewer's
        // current world location before teleporting them into the replay instance.
        // Without this, LeaveBattlefield() can return the player to a stale entry point
        // such as Orgrimmar from a previous queue/homebind path.
        player->SetBattlegroundEntryPoint();

        WorldLocation const& replayReturnPos = player->GetBattlegroundEntryPoint();
        TC_LOG_INFO("arena.replay", "Replay saved BG entry point viewer={} map={} x={} y={} z={} o={}",
            viewerLowGuid,
            replayReturnPos.GetMapId(),
            replayReturnPos.GetPositionX(),
            replayReturnPos.GetPositionY(),
            replayReturnPos.GetPositionZ(),
            replayReturnPos.GetOrientation());

        player->SetIsSpectator(true);
        bg->toggleReplay(player->GetGUID());
        player->SetPendingSpectatorForBG(bg->GetInstanceID());
        bg->StartBattleground();

        // Do NOT call SkipStartDelay() here.
        // On this core, SkipStartDelay() calls EndNow() if the battleground map is not created yet.
        // At this point the viewer has not zoned in, so FindBgMap() can still be null.
        // The WorldScript below skips the countdown only after the viewer is actually inside the replay map.

        BattlegroundTypeId bgTypeId = bg->GetTypeID();
        uint32 queueSlot = 0;
        TeamId teamId = TEAM_NEUTRAL;
        WorldPacket status;

        player->SetBattlegroundId(bg->GetInstanceID(), bgTypeId, queueSlot, true, false, TEAM_NEUTRAL);
        sBattlegroundMgr->SendToBattleground(player, bg->GetInstanceID(), bgTypeId);
        sBattlegroundMgr->BuildBattlegroundStatusPacket(&status, bg, queueSlot, STATUS_IN_PROGRESS, 0, 0, bg->GetArenaType(), teamId);
        player->GetSession()->SendPacket(&status);

        PlaybackState state;
        state.Match = std::move(record);
        state.InitialActors = state.Match.Actors;
        state.HasRecordedWorldStates = std::any_of(state.Match.Packets.begin(), state.Match.Packets.end(),
            [](PacketRecord const& frame) { return frame.Packet.GetOpcode() == SMSG_UPDATE_WORLD_STATE; });
        state.ViewerLowGuid = viewerLowGuid;
        state.BgInstanceId = bg->GetInstanceID();
        state.CreatedMs = getMSTime();

        ActiveReplays[viewerLowGuid] = std::move(state);

        if (auto activeReplay = ActiveReplays.find(viewerLowGuid); activeReplay != ActiveReplays.end())
        {
            for (ReplayActor const& actor : activeReplay->second.Match.Actors)
            {
                TC_LOG_ERROR("arena.replay",
                    "REPLAY_V112 actor roster viewer={} name='{}' originalGuid={} originalLow={} fakeGuid={} fakeLow={} race={} class={} gender={} team={}",
                    viewerLowGuid,
                    actor.Name,
                    actor.OriginalGuid.GetRawValue(),
                    actor.OriginalGuid.GetCounter(),
                    actor.FakeGuid.GetRawValue(),
                    actor.FakeGuid.GetCounter(),
                    uint32(actor.Race),
                    uint32(actor.Class),
                    uint32(actor.Gender),
                    actor.Team);
            }
        }

        (void)0; // replay system message removed
        return true;
    }

    void SaveReplay(Battleground* bg, uint32 winner)
    {
        if (!bg)
            return;

        std::lock_guard<std::recursive_mutex> lock(RecordsLock);
        uint32 const instanceId = bg->GetInstanceID();

        // Custom games are never persisted as arena replays. A match bots took
        // part in is dropped below (ContainsBotParticipant, sticky); the bot-
        // fill flag alone says nothing, the fill sets it on every skirmish.
        if (bg->IsCustomGame())
        {
            Records.erase(instanceId);
            return;
        }

        if (!sConfigMgr->GetBoolDefault("ArenaReplay.Enable", true))
        {
            Records.erase(instanceId);
            return;
        }

        if (!bg->isRated() && !sConfigMgr->GetBoolDefault("ArenaReplay.SaveUnratedArenas", true))
        {
            Records.erase(instanceId);
            return;
        }

        MatchRecord* found = FindRecord(bg);
        if (!found)
            return;

        MatchRecord& match = *found;
        RefreshActorsFromBattleground(bg, match);

        if (match.ContainsBotParticipant && !RecordsBotMatches())
        {
            TC_LOG_INFO("arena.replay", "Skipped arena replay containing bots instance={} map={} arenaType={}",
                instanceId, bg->GetMapId(), uint32(match.ArenaTypeId));
            Records.erase(instanceId);
            return;
        }

        if (match.Packets.empty())
        {
            Records.erase(instanceId);
            return;
        }

        uint32 durationMs = match.Packets.empty() ? 0 : match.Packets.back().TimestampMs;
        int32 validArenaSecondsConfig = sConfigMgr->GetIntDefault("ArenaReplay.ValidArenaDuration", 0);
        uint32 validArenaSeconds = validArenaSecondsConfig > 0 ? uint32(validArenaSecondsConfig) : 0;
        if (validArenaSeconds && durationMs < validArenaSeconds * IN_MILLISECONDS)
        {
            TC_LOG_INFO("arena.replay", "Skipped short arena replay instance={} durationMs={} minMs={}",
                instanceId, durationMs, validArenaSeconds * IN_MILLISECONDS);
            Records.erase(instanceId);
            return;
        }

        ByteBuffer buffer;
        SerializeMatchData(match, buffer);
        std::vector<uint8> rawReplay = buffer.contentsAsVector();
        std::string encodedReplay = Trinity::Encoding::Base32::Encode(rawReplay);

        uint32 winnerTeam = NormalizeReplayWinnerTeam(match, winner);
        uint32 loserTeam = bg->GetOtherTeam(winnerTeam);
        std::unordered_set<uint64> const winners = ReplayWinningActors(bg, match, winner);

        for (uint64 bot : match.BotActorGuids)
            if (!bg->IsPlayerInBattleground(ObjectGuid(bot)))
                match.UnlistedActorGuids.insert(bot);

        std::string winnerPlayerGuids = JoinActorGuidList(match, winners, true);
        std::string loserPlayerGuids = JoinActorGuidList(match, winners, false);

        std::string winnerTeamName;
        std::string loserTeamName;
        uint32 winnerTeamRating = 0;
        uint32 loserTeamRating = 0;
        uint32 winnerTeamMMR = 0;
        uint32 loserTeamMMR = 0;

        GetReplayTeamInfo(bg, match, winnerTeam, winners, true, winnerTeamName, winnerTeamRating, winnerTeamMMR);
        GetReplayTeamInfo(bg, match, loserTeam, winners, false, loserTeamName, loserTeamRating, loserTeamMMR);

        uint32 predictedReplayId = GetNextArenaReplayIdForMessage();

        CharacterDatabase.Execute(
            "INSERT INTO `character_arena_replays` "
            "(`arenaTypeId`, `typeId`, `contentSize`, `contents`, `mapId`, "
            "`winnerTeamName`, `winnerTeamRating`, `winnerTeamMMR`, "
            "`loserTeamName`, `loserTeamRating`, `loserTeamMMR`, "
            "`winnerPlayerGuids`, `loserPlayerGuids`) "
            "VALUES ({}, {}, {}, '{}', {}, '{}', {}, {}, '{}', {}, {}, '{}', '{}')",
            uint32(match.ArenaTypeId),
            uint32(match.TypeId),
            uint32(rawReplay.size()),
            encodedReplay,
            bg->GetMapId(),
            EscapeReplaySqlString(winnerTeamName),
            winnerTeamRating,
            winnerTeamMMR,
            EscapeReplaySqlString(loserTeamName),
            loserTeamRating,
            loserTeamMMR,
            EscapeReplaySqlString(winnerPlayerGuids),
            EscapeReplaySqlString(loserPlayerGuids));

        TC_LOG_INFO("arena.replay", "Saved arena replay AC-style instance={} predictedId={} map={} arenaType={} packets={} actors={} preStartPackets={} rosterEvents={} barSnapshots={} cooldownEvents={} rawBytes={} base32Bytes={} winner='{}' loser='{}'",
            instanceId, predictedReplayId, bg->GetMapId(), uint32(match.ArenaTypeId), uint32(match.Packets.size()),
            uint32(match.Actors.size()), match.PreStartPacketCount, uint32(match.RosterEvents.size()), uint32(match.BarSnapshots.size()),
            uint32(match.CooldownEvents.size()), uint32(rawReplay.size()), uint32(encodedReplay.size()), winnerTeamName, loserTeamName);

        // The record goes before the players are told: the chat packets pass
        // through OnPacketSend on this thread.
        Records.erase(instanceId);

        for (auto const& bgPlayer : bg->GetPlayers())
        {
            Player* player = bg->_GetPlayer(bgPlayer.first, bgPlayer.second.OfflineRemoveTime != 0, "arena replay save message");
            if (player && player->GetSession())
            {
                if (predictedReplayId)
                    ChatHandler(player->GetSession()).PSendSysMessage("Replay saved. Match ID: %u", predictedReplayId);
                else
                    ChatHandler(player->GetSession()).PSendSysMessage("Replay saved.");
            }
        }
    }
}


    bool RestartReplayForViewer(Player* viewer);

    bool TryHandleReplayRestartAddonMessage(WorldSession* session, WorldPacket const& packet)
    {
        if (!session || !session->GetPlayer())
            return false;

        if (packet.GetOpcode() != CMSG_MESSAGECHAT)
            return false;

        WorldPacket copy(packet);
        copy.rpos(0);

        uint32 type = 0;
        uint32 lang = 0;

        copy >> type;
        copy >> lang;

        if (type != CHAT_MSG_WHISPER || lang != LANG_ADDON)
            return false;

        std::string to;
        copy >> to;

        std::string msg = copy.ReadCString(false);

        // "ASSUN\tSPECTATE 0x<guid>" / "ASSUN\tSPECTATE OFF": queued for the
        // viewer's map thread (this runs on the network thread).
        std::string_view constexpr kSpectate = "ASSUN\tSPECTATE ";
        if (msg.rfind(kSpectate, 0) == 0)
        {
            std::string const argument = msg.substr(kSpectate.size());
            uint64 fake = 0;
            if (argument.size() == 18 && argument[0] == '0' && (argument[1] == 'x' || argument[1] == 'X'))
                fake = std::strtoull(argument.c_str() + 2, nullptr, 16);
            else if (argument == "OFF LAND")
                fake = SPECTATE_REQUEST_LAND;
            if (fake == SPECTATE_REQUEST_LAND && argument != "OFF LAND")
                fake = 0;

            std::lock_guard<std::mutex> lock(SpectateRequestLock);
            SpectateRequests[session->GetPlayer()->GetGUID().GetCounter()] = fake;
            return true;
        }

        if (msg != "ASSUN\tRESTART")
            return false;

        RestartReplayForViewer(session->GetPlayer());
        return true;
    }



    void TryHandleReplayProbeChatCommand(WorldSession* session, WorldPacket const& packet)
    {
        if (!session || !session->GetPlayer())
            return;

        if (packet.GetOpcode() != CMSG_MESSAGECHAT)
            return;

        WorldPacket copy(packet);
        copy.rpos(0);

        uint32 type = 0;
        uint32 lang = 0;
        copy >> type;
        copy >> lang;

        if (lang == LANG_ADDON)
            return;

        std::string text;
        if (type == CHAT_MSG_WHISPER)
        {
            std::string to;
            copy >> to;
            text = copy.ReadCString(false);
        }
        else
            text = copy.ReadCString(false);

        if (text.empty() || text[0] != '.')
            return;

        std::string lowered = text;
        std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) { return char(std::tolower(c)); });

        bool isCooldownMarker = lowered.find("cooldown") != std::string::npos;
        bool isReplayMark = lowered.find("replaymark") != std::string::npos || lowered.find("replay mark") != std::string::npos;
        bool isReplayProbe = lowered.find("replayprobe") != std::string::npos || lowered.find("replay probe") != std::string::npos;
        bool isReplayStep = lowered.find("replaystep") != std::string::npos || lowered.find("replay step") != std::string::npos;
        bool isReplayResume = lowered.find("replayresume") != std::string::npos || lowered.find("replay resume") != std::string::npos;
        bool isReplayPause = lowered.find("replaypause") != std::string::npos || lowered.find("replay pause") != std::string::npos;

        if (!isCooldownMarker && !isReplayMark && !isReplayProbe && !isReplayStep && !isReplayResume && !isReplayPause)
            return;

        Player* player = session->GetPlayer();
        LogReplayManualMarker(player, "chat-command", text);

        uint32 viewerLowGuid = player->GetGUID().GetCounter();
        auto activeItr = ActiveReplays.find(viewerLowGuid);
        if (activeItr == ActiveReplays.end())
            return;

        PlaybackState& state = activeItr->second;

        // .cooldown is intentionally marker-only. It has real GM-command side effects, so don't overload it
        // to alter replay playback. Use .replaymark/.replaystep/.replayresume for packet isolation.
        if (isReplayMark || isReplayProbe || isReplayPause)
        {
            state.ProbePaused = true;
            state.ProbeStepBudget = 0;

            TC_LOG_ERROR("arena.replay",
                "REPLAY_STEP_CONTROL wall={} unixMs={} action=pause viewer={} cursor={} total={} text='{}'",
                ReplayWallClockString(), ReplayUnixMilliseconds(), viewerLowGuid,
                uint32(state.Cursor), uint32(state.Match.Packets.size()), ReplaySanitizeLogText(text));
        }
        else if (isReplayStep)
        {
            state.ProbePaused = true;
            ++state.ProbeStepBudget;

            uint32 nextFrameTs = 0;
            uint32 nextOpcode = 0;
            uint32 nextSize = 0;
            if (state.Cursor < state.Match.Packets.size())
            {
                PacketRecord const& next = state.Match.Packets[state.Cursor];
                nextFrameTs = next.TimestampMs;
                nextOpcode = next.Packet.GetOpcode();
                nextSize = uint32(next.Packet.size());
            }

            TC_LOG_ERROR("arena.replay",
                "REPLAY_STEP_CONTROL wall={} unixMs={} action=step viewer={} cursor={} total={} stepBudget={} nextFrameTs={} nextOpcode={} nextSize={} text='{}'",
                ReplayWallClockString(), ReplayUnixMilliseconds(), viewerLowGuid,
                uint32(state.Cursor), uint32(state.Match.Packets.size()), state.ProbeStepBudget,
                nextFrameTs, nextOpcode, nextSize, ReplaySanitizeLogText(text));
        }
        else if (isReplayResume)
        {
            state.ProbePaused = false;
            state.ProbeStepBudget = 0;

            TC_LOG_ERROR("arena.replay",
                "REPLAY_STEP_CONTROL wall={} unixMs={} action=resume viewer={} cursor={} total={} text='{}'",
                ReplayWallClockString(), ReplayUnixMilliseconds(), viewerLowGuid,
                uint32(state.Cursor), uint32(state.Match.Packets.size()), ReplaySanitizeLogText(text));
        }
    }


    // The arena whose replay records this session's packets, or nullptr.
    // Not IsBotFillMatch: the battleground fill flags every skirmish it looks
    // at, bots or not (PlayerbotBgFillDriver FillMatch), so an all-human 2v2
    // was never recorded and nothing said so (owner 2026-10-30: "i just did an
    // all-human 2v2"). A bot that really takes a seat marks the record
    // (ContainsBotParticipant), which stops the recording and its save.
    Battleground* RecordedArenaFor(WorldSession* session)
    {
        Player* player = session ? session->GetPlayer() : nullptr;
        Battleground* bg = player ? player->GetBattleground() : nullptr;

        if (!bg || bg->IsReplay() || bg->IsCustomGame() || !bg->isArena())
            return nullptr;

        return bg;
    }

    void RecordArenaPacket(Battleground* bg, WorldPacket const& packet)
    {
        std::lock_guard<std::recursive_mutex> lock(RecordsLock);

        MatchRecord& record = GetOrCreateRecord(bg);
        // A bot has been in it: it will never be saved (SaveReplay), unless
        // ArenaReplay.RecordBotMatches keeps it.
        if (record.ContainsBotParticipant && !RecordsBotMatches())
            return;
        uint32 nowMs = getMSTime();

        if (IsDuplicateRecentPacket(record, packet, nowMs))
            return;

        // Pre-start visual packets are needed to create players client-side, but the viewer
        // should not wait through arena prep: ReplayRecordClock stamps them 0, played at replay start.
        if (bg->GetStatus() == STATUS_WAIT_JOIN)
            ++record.PreStartPacketCount;

        uint32 const timestamp = ReplayRecordClock(bg, record, nowMs);

        record.Packets.push_back({ timestamp, WorldPacket(packet) });

        TC_LOG_DEBUG("arena.replay", "REC instance={} status={} opcode={} t={} delta={} size={} packets={} preStart={}",
            bg->GetInstanceID(), uint32(bg->GetStatus()), packet.GetOpcode(), timestamp,
            record.Packets.size() > 1 ? timestamp - record.Packets[record.Packets.size() - 2].TimestampMs : 0,
            uint32(packet.size()), uint32(record.Packets.size()), record.PreStartPacketCount);
    }

class BGReplayServerScript : public ServerScript
{
public:
    BGReplayServerScript() : ServerScript("BGReplayServerScript") { }

    void OnPacketSend(WorldSession* session, WorldPacket& packet) override
    {
        Battleground* bg = RecordedArenaFor(session);
        if (!bg || !ShouldRecordPacket(bg, packet))
            return;

        if (!IsTeamRecorder(bg, session->GetPlayer()))
            return;

        RecordArenaPacket(bg, packet);
    }

    // The server leaves a mover out of its own movement broadcast, so a recorder's
    // movement reached the record only through the other team's recorder: never while
    // that team could not see them (Stealth, Vanish, Shadowmeld, invisibility), and the
    // replay showed them frozen where they vanished until they reappeared. Record every
    // participant's movement from the server's copy. Where a recorder received it too,
    // the copies are the same bytes in the same tick and the dedupe keeps one.
    void OnMovementRelay(WorldSession* session, WorldPacket const& packet) override
    {
        Battleground* bg = RecordedArenaFor(session);
        if (!bg || !ShouldRecordPacket(bg, packet))
            return;

        // A participant, not a spectator watching the match from inside it.
        if (!bg->IsPlayerInBattleground(session->GetPlayer()->GetGUID()))
            return;

        RecordArenaPacket(bg, packet);
    }

    void OnPacketReceive(WorldSession* session, WorldPacket& packet) override
    {
        if (!session || !session->GetPlayer())
            return;

        // The scoreboard, which a replay answers from its own tally; the
        // viewer's map thread sends it (UpdatePlaybackForViewer).
        if (packet.GetOpcode() == MSG_PVP_LOG_DATA)
        {
            if (session->GetPlayer()->IsSpectator())
            {
                std::lock_guard<std::mutex> lock(SpectateRequestLock);
                ScoreRequests.insert(session->GetPlayer()->GetGUID().GetCounter());
            }
            return;
        }

        if (packet.GetOpcode() == CMSG_MESSAGECHAT)
        {
            TryHandleReplayRestartAddonMessage(session, packet);
            TryHandleReplayProbeChatCommand(session, packet);
            return;
        }

        if (packet.GetOpcode() != CMSG_NAME_QUERY)
            return;

        WorldPacket copy(packet);
        copy.rpos(0);

        ObjectGuid guid;
        copy >> guid;

        // Cannot consume the packet here because ServerScript receives a copy.
        // Sending the known response early still prevents the fake replay actors from staying "Unknown" in practice.
        TrySendFakeNameQueryResponse(session, guid);
    }
};

    bool UpdatePlaybackForViewer(Player* viewer)
    {
        if (!viewer || !viewer->GetSession())
            return false;

        uint32 viewerLowGuid = viewer->GetGUID().GetCounter();
        auto activeItr = ActiveReplays.find(viewerLowGuid);
        if (activeItr == ActiveReplays.end())
            return false;

        PlaybackState& state = activeItr->second;
        uint32 nowMs = getMSTime();

        // Left the replay (Exit Replay, a teleport): the viewer's own bars and
        // spellbook back if they were spectating, and the playback ends.
        Battleground* currentBg = viewer->GetBattleground();
        bool const inReplay = currentBg && currentBg->IsReplay() && currentBg->GetInstanceID() == state.BgInstanceId;
        if (!inReplay && (state.Finished || state.PlaybackClockStarted))
        {
            StopSpectateBars(viewer, state);
            {
                std::lock_guard<std::mutex> lock(SpectateRequestLock);
                SpectateRequests.erase(viewerLowGuid);
                ScoreRequests.erase(viewerLowGuid);
            }
            ActiveReplays.erase(activeItr);
            return true;
        }

        if (state.Finished)
        {
            ApplyPendingSpectateRequest(viewer, state);
            ApplyPendingScoreRequest(viewer, state);
            return true;
        }

        if (!IsViewerReadyForReplay(viewer, state))
        {
            if (nowMs - state.CreatedMs > ARENA_REPLAY_LOAD_GRACE_MS)
            {
                (void)0; // replay system message removed
                StopSpectateBars(viewer, state);
                ActiveReplays.erase(activeItr);
                return true;
            }

            return true;
        }

        ApplyPendingSpectateRequest(viewer, state);
        ApplyPendingScoreRequest(viewer, state);

        if (!state.PlaybackClockStarted)
        {
            bool skippedCountdown = TrySkipReplayCountdown(viewer, state);

            state.PlaybackStartMs = nowMs + ARENA_REPLAY_START_DELAY_MS;
            state.PlaybackClockStarted = true;

            TC_LOG_INFO("arena.replay", "Replay playback armed viewer={} bg={} map={} packets={} actors={} startDelay={} skippedCountdown={}",
                viewerLowGuid, state.BgInstanceId, state.Match.MapId,
                uint32(state.Match.Packets.size()), uint32(state.Match.Actors.size()), ARENA_REPLAY_START_DELAY_MS, skippedCountdown ? 1u : 0u);

            (void)0; // replay system message removed

            SendDestroyOriginalActorObjects(viewer, state, "playback armed duplicate cleanup", true);
            SendReplayActorChannelClearUpdates(viewer, state, "playback armed initial channel visual cleanup");
        }

        if (!state.SentInitialNameResponses)
            SendInitialReplayNameResponses(viewer, state);

        if (!state.SentReplayASInitial)
            SendReplayASInitial(viewer, state);

        if (nowMs < state.PlaybackStartMs)
            return true;

        uint32 elapsedMs = nowMs - state.PlaybackStartMs;

        if (state.ProbePaused && state.ProbeStepBudget == 0)
            return true;

        uint32 sendCap = state.ProbePaused ? state.ProbeStepBudget : ARENA_REPLAY_SEND_CAP_PER_UPDATE;
        uint32 sentThisUpdate = 0;

        while (state.Cursor < state.Match.Packets.size()
            && state.Match.Packets[state.Cursor].TimestampMs <= elapsedMs
            && sentThisUpdate < sendCap)
        {
            PacketRecord const& frame = state.Match.Packets[state.Cursor];

            // Who everybody is as of this packet (a round's new teams, a new
            // All-Star life) before the packet itself, whose name colours and
            // frame updates read the actor rows.
            ApplyReplayTimelinesUpTo(viewer, state, frame.TimestampMs);

            if (IsReleasedReplayActorMovement(frame, state.ReleasedActors))
            {
                ++state.Cursor;
                ++sentThisUpdate;
                continue;
            }

            WorldPacket out;
            if (!BuildPlaybackPacket(frame, state.Match, out, &state.ReleasedActors))
            {
                TC_LOG_ERROR("arena.replay",
                    "REPLAY_PROBE_V102 skipped_build wall={} unixMs={} viewer={} bg={} cursor={} total={} frameTs={} opcode={} rawSize={}",
                    ReplayWallClockString(),
                    ReplayUnixMilliseconds(),
                    viewerLowGuid,
                    state.BgInstanceId,
                    uint32(state.Cursor),
                    uint32(state.Match.Packets.size()),
                    frame.TimestampMs,
                    frame.Packet.GetOpcode(),
                    uint32(frame.Packet.size()));

                ++state.Cursor;
                ++sentThisUpdate;
                continue;
            }

            LogReplayPacketProbe(viewer, state, frame, out, state.Cursor, elapsedMs);
            viewer->GetSession()->SendPacket(&out);
            SendReplayASForPlaybackPacket(viewer, out, state);

            ++state.Cursor;
            ++sentThisUpdate;
        }

        if (state.ProbePaused && sentThisUpdate > 0)
        {
            if (state.ProbeStepBudget > sentThisUpdate)
                state.ProbeStepBudget -= sentThisUpdate;
            else
                state.ProbeStepBudget = 0;

            TC_LOG_ERROR("arena.replay",
                "REPLAY_STEP_CONTROL wall={} unixMs={} action=after_send viewer={} cursor={} total={} sentThisUpdate={} remainingStepBudget={}",
                ReplayWallClockString(), ReplayUnixMilliseconds(), viewerLowGuid,
                uint32(state.Cursor), uint32(state.Match.Packets.size()), sentThisUpdate, state.ProbeStepBudget);
        }

        // V90: do not repeatedly destroy original actor GUIDs during playback.
        // If an original GUID leaked into client target/object state, repeatedly sending SMSG_DESTROY_OBJECT for that
        // original GUID can turn a bad stale reference into a native client crash. The real fix is to prevent original
        // actor target GUIDs from leaking by rewriting UNIT_FIELD_TARGET globally above.
        if (state.Cursor > 0)
        {
            MaybeSendReplayGreenNameUpdates(viewer, state, nowMs);
            MaybeSendReplayActorChannelClearUpdates(viewer, state, nowMs);
        }

        if (sentThisUpdate > 0 && (state.Cursor == sentThisUpdate || (state.Cursor % 100) < sentThisUpdate))
        {
            (void)0; // replay system message removed
        }

        if (sentThisUpdate >= ARENA_REPLAY_SEND_CAP_PER_UPDATE)
        {
            TC_LOG_DEBUG("arena.replay", "PLAY throttle viewer={} elapsed={} cursor={}/{}",
                viewerLowGuid, elapsedMs, uint32(state.Cursor), uint32(state.Match.Packets.size()));
        }

        // Timeline entries between packets go out on the clock too; while the
        // packet feed is held (probe pause, the send cap) they wait with it.
        if (!state.ProbePaused && sentThisUpdate < sendCap)
            ApplyReplayTimelinesUpTo(viewer, state, elapsedMs);

        UpdateLegacyReplayWorldStates(viewer, state);
        UpdateReplayRounds(viewer, state);

        if (state.Cursor >= state.Match.Packets.size())
        {
            ApplyReplayTimelinesUpTo(viewer, state, std::numeric_limits<uint32>::max());
            FinishPlaybackForViewer(viewerLowGuid, state);
        }

        return true;
    }


    void SendDestroyFakeReplayActorObjects(Player* viewer, PlaybackState& state, char const* reason)
    {
        if (!viewer || !viewer->GetSession())
            return;

        uint32 sent = 0;
        for (ReplayActor const& actor : state.Match.Actors)
        {
            SendDestroyObjectToReplayViewer(viewer, actor.FakeGuid, reason);
            ++sent;
        }

        if (sent)
            TC_LOG_DEBUG("arena.replay", "Replay restart destroyed fake actors viewer={} sent={} reason={}",
                viewer->GetGUID().GetCounter(), sent, reason ? reason : "");
    }

    bool RestartReplayForViewer(Player* viewer)
    {
        if (!viewer || !viewer->GetSession())
            return false;

        uint32 viewerLowGuid = viewer->GetGUID().GetCounter();
        auto activeItr = ActiveReplays.find(viewerLowGuid);
        if (activeItr == ActiveReplays.end())
            return false;

        PlaybackState& state = activeItr->second;

        Battleground* bg = viewer->GetBattleground();
        if (!bg || !bg->IsReplay() || bg->GetInstanceID() != state.BgInstanceId)
            return false;

        // Hide/reset the addon first, then destroy fake replay actors so the replayed CREATE_OBJECT packets
        // at the beginning can recreate clean objects from frame zero.
        SendReplayASRaw(viewer, "DISABLE");
        SendDestroyFakeReplayActorObjects(viewer, state, "replay restart");
        SendDestroyOriginalActorObjects(viewer, state, "replay restart duplicate cleanup", true);

        state.Cursor = 0;
        state.CreatedMs = getMSTime();
        state.PlaybackStartMs = 0;
        state.PlaybackClockStarted = false;
        state.SentInitialNameResponses = false;
        state.SentReplayASInitial = false;
        state.Finished = false;
        state.LastOriginalActorDestroyMs = 0;
        state.LastNameColorUpdateMs = 0;
        state.NameColorUpdateBursts = 0;
        state.LastChannelClearMs = 0;
        state.ChannelClearBursts = 0;
        state.ReleasedActors.clear();
        state.ProbePaused = false;
        state.ProbeStepBudget = 0;

        // Back to the roster the replay began with (the same fake guids), and
        // the timelines from their start.
        if (!state.InitialActors.empty())
            state.Match.Actors = state.InitialActors;
        state.RosterCursor = 0;
        state.BarCursor = 0;
        state.CooldownCursor = 0;
        state.SentPowerType.clear();
        state.SentClass.clear();
        state.SentForm.clear();

        // The viewer's own bars back; the addon asks again once the replay runs.
        StopSpectateBars(viewer, state);
        state.LatestBars.clear();
        state.ActorCooldownEnds.clear();
        state.ActorPositions.clear();
        state.ActorAlive.clear();
        state.SentWorldStates.clear();
        state.Scores.clear();
        state.LastDamager.clear();
        state.PetOwners.clear();
        state.RoundWins.clear();
        state.SentRoundWins.clear();
        state.RoundDecided = false;
        state.RoundRedealt = false;
        state.SawRedeal = false;

        TC_LOG_DEBUG("arena.replay", "Replay restarted viewer={} bg={} packets={}",
            viewerLowGuid, state.BgInstanceId, uint32(state.Match.Packets.size()));

        return true;
    }


class BGReplayPlayerScript : public PlayerScript
{
public:
    BGReplayPlayerScript() : PlayerScript("BGReplayPlayerScript") { }

    void OnUpdate(Player* player, uint32 /*diff*/) override
    {
        UpdatePlaybackForViewer(player);
    }

    void OnMapChanged(Player* player) override
    {
        if (UpdatePlaybackForViewer(player))
            if (player && player->GetSession())
                (void)0; // replay system message removed
    }

    void OnLogout(Player* player) override
    {
        if (!player)
            return;

        ActiveReplays.erase(player->GetGUID().GetCounter());
        {
            std::lock_guard<std::mutex> lock(SpectateRequestLock);
            SpectateRequests.erase(player->GetGUID().GetCounter());
            ScoreRequests.erase(player->GetGUID().GetCounter());
        }
        // A client that logs out spectating has nothing borrowed any more; the
        // next login sends the real bars.
        BorrowedActionBars::SetBorrowed(player->GetGUID(), false);
    }
};

class BGReplayWorldScript : public WorldScript
{
public:
    BGReplayWorldScript() : WorldScript("BGReplayWorldScript") { }

    void OnConfigLoad(bool /*reload*/) override
    {
        DeleteOldArenaReplaysFromConfig();
    }

    void OnUpdate(uint32 /*diff*/) override
    {
        // V6+ intentionally uses PlayerScript::OnUpdate for playback. WorldScript is left registered for
        // cleanup-on-config-load and so existing script registration stays harmless if another patch expects this name.
    }
};

class BGReplayBGScript : public BattlegroundScript
{
public:
    BGReplayBGScript() : BattlegroundScript("BGReplayBGScript") { }

    void OnBattlegroundEnd(Battleground* bg, uint32 winner) override
    {
        if (!bg || !bg->isArena() || bg->IsCustomGame())
            return;

        if (!bg->IsReplay())
            SaveReplay(bg, winner);
    }

    void OnBattlegroundUpdate(Battleground* bg, uint32 /*diff*/) override
    {
        if (!bg || !bg->isArena())
            return;

        // A match being recorded: who everybody is, their bars and cooldowns.
        if (!bg->IsReplay())
        {
            ScanRecordingParticipants(bg);
            return;
        }

        // Playback is intentionally not done here anymore.
        // Do not erase ActiveReplays from this hook. During replay creation the viewer can still be zoning/loading
        // while bg->GetPlayers() is temporarily empty, and erasing here makes the replay start with no packets visible.

        // Do not call SkipStartDelay() here. On replay creation this hook can run before the viewer has
        // finished zoning into the map; calling SkipStartDelay() that early can call EndNow() and kick the viewer.
    }
};

enum ReplayGossipActions : uint32
{
    REPLAY_GOSSIP_MATCH_ID = 900000001,
    REPLAY_GOSSIP_FAVORITE_MATCH_ID = 900000002,
    REPLAY_GOSSIP_MY_FAVORITES = 900000003,
    REPLAY_GOSSIP_BACK = 900000004
};

namespace
{
    // ------------------------------------------- the Arena Master's replays
    // CENTURION_ArenaMaster's Replays page asks here what the replay NPC's
    // gossip offered (owner 2026-10-29: "in thee same arena battlemaster, have
    // arena replay functionality"):
    //   REPLAYS:LIST:RECENT|FAV, REPLAYS:WATCH:<id>, REPLAYS:FAV:<id>:<0|1>
    // answered with RPL:... lines (scratchpad arenamaster/PROTOCOL.md).
    void SendReplayLine(Player* player, std::string const& body)
    {
        WorldSession* session = player ? player->GetSession() : nullptr;
        if (!session || session->IsVirtualSession())
            return;

        std::string const message = "CCGAME\tRPL:" + body;
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player->GetGUID(), player->GetGUID(),
            message, 0, player->GetName(), player->GetName());
        player->SendDirectMessage(&data);
    }

    // Free text in a line loses the separators the lines use.
    std::string CleanReplayText(std::string text)
    {
        text.erase(std::remove_if(text.begin(), text.end(), [](char c)
        {
            return c == ':' || c == '|' || c == ';' || c == ',';
        }), text.end());
        return text;
    }

    // A stored guid list ("100249, 100448") as "<class>.<name>,...", from the
    // character cache; a character since deleted is left out.
    std::string ReplayPlayerList(std::string const& guids)
    {
        std::string out;
        for (std::string_view token : Trinity::Tokenize(guids, ',', false))
        {
            while (!token.empty() && token.front() == ' ')
                token.remove_prefix(1);

            // A bot, with the class and name it played under (JoinActorGuidList).
            if (!token.empty() && token.front() == 'b')
            {
                std::size_t const classAt = token.find('.');
                std::size_t const nameAt = classAt == std::string_view::npos ? classAt : token.find('.', classAt + 1);
                if (nameAt == std::string_view::npos)
                    continue;
                Optional<uint32> const playerClass = Trinity::StringTo<uint32>(token.substr(classAt + 1, nameAt - classAt - 1));
                std::string_view const name = token.substr(nameAt + 1);
                if (!playerClass || name.empty())
                    continue;
                if (!out.empty())
                    out += ',';
                out += Trinity::StringFormat("{}.{}", *playerClass, CleanReplayText(std::string(name)));
                continue;
            }

            Optional<uint64> const raw = Trinity::StringTo<uint64>(token);
            if (!raw)
                continue;
            CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(
                ObjectGuid::Create<HighGuid::Player>(ObjectGuid::LowType(*raw)));
            if (!entry)
                continue;
            if (!out.empty())
                out += ',';
            out += Trinity::StringFormat("{}.{}", uint32(entry->Class), CleanReplayText(entry->Name));
        }
        return out;
    }

    void SendReplayList(Player* player, bool favorites)
    {
        uint32 const characterId = player->GetGUID().GetCounter();
        std::vector<uint32> const ids = favorites ? LoadSavedReplayIds(characterId) : LoadLast10Replays();
        std::vector<uint32> const saved = favorites ? ids : LoadSavedReplayIds(characterId);
        std::unordered_set<uint32> const starred(saved.begin(), saved.end());
        char const* const list = favorites ? "FAV" : "RECENT";

        // Whether this realm saves matches bots played in, for the window's
        // note (CENTURION_ArenaMaster).
        SendReplayLine(player, Trinity::StringFormat("BOTS:{}", RecordsBotMatches() ? 1 : 0));
        SendReplayLine(player, Trinity::StringFormat("BEGIN:{}", list));
        uint32 sent = 0;
        if (!ids.empty())
        {
            std::string idList;
            for (uint32 id : ids)
                idList += (idList.empty() ? "" : ",") + std::to_string(id);

            //                                                0     1           2       3      4               5
            QueryResult result = CharacterDatabase.PQuery("SELECT `id`, `arenaTypeId`, `typeId`, `mapId`, `winnerTeamName`, `winnerTeamRating`, "
            //   6               7              8                 9              10                   11
                "`winnerTeamMMR`, `loserTeamName`, `loserTeamRating`, `loserTeamMMR`, `winnerPlayerGuids`, `loserPlayerGuids`, "
            //   12              13
                "`timesWatched`, CAST(UNIX_TIMESTAMP(`timestamp`) AS SIGNED) "
                "FROM `character_arena_replays` WHERE `id` IN ({})", idList);

            std::unordered_map<uint32, std::vector<std::string>> lines;
            if (result)
            {
                int64 const now = int64(GameTime::GetGameTime());
                do
                {
                    Field* f = result->Fetch();
                    uint32 const id = uint32(f[0].GetInt32());
                    // Rated when a matchmaking rating was kept: a rated team can sit at 0.
                    bool const rated = f[6].GetInt32() > 0 || f[9].GetInt32() > 0;
                    int64 const age = std::max<int64>(0, now - f[13].GetInt64());
                    std::vector<std::string>& out = lines[id];
                    out.push_back(Trinity::StringFormat("R:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}", id, f[1].GetInt32(), f[2].GetInt32(),
                        f[3].GetInt32(), age, f[12].GetInt32(), starred.count(id) ? 1 : 0, rated ? 1 : 0,
                        std::max(0, f[5].GetInt32()), std::max(0, f[8].GetInt32())));
                    out.push_back(Trinity::StringFormat("T:{}:W:{}", id, rated ? CleanReplayText(f[4].GetString()) : ""));
                    out.push_back(Trinity::StringFormat("T:{}:L:{}", id, rated ? CleanReplayText(f[7].GetString()) : ""));
                    out.push_back(Trinity::StringFormat("P:{}:W:{}", id, ReplayPlayerList(f[10].GetString())));
                    out.push_back(Trinity::StringFormat("P:{}:L:{}", id, ReplayPlayerList(f[11].GetString())));
                } while (result->NextRow());
            }

            // In the order asked for: newest first, favorites as saved.
            for (uint32 id : ids)
            {
                auto const itr = lines.find(id);
                if (itr == lines.end())
                    continue;
                for (std::string const& line : itr->second)
                    SendReplayLine(player, line);
                ++sent;
            }
        }
        SendReplayLine(player, Trinity::StringFormat("END:{}:{}", list, sent));
    }

    void WatchReplayFromMaster(Player* player, uint32 replayId)
    {
        // As the replay NPC was: the Arena Master is the one to ask.
        if (!player->GetNPCIfCanInteractWith(player->GetSession()->GetArenaMasterGuid(), UNIT_NPC_FLAG_BATTLEMASTER))
        {
            SendReplayLine(player, "ERR:Speak to an Arena Master first.");
            return;
        }
        if (player->InBattleground())
        {
            SendReplayLine(player, "ERR:You cannot watch a replay from a battleground.");
            return;
        }
        if (!ReplayExistsInAcTable(replayId))
        {
            SendReplayLine(player, Trinity::StringFormat("ERR:There is no replay {}.", replayId));
            return;
        }
        if (!StartReplay(player, replayId))
            SendReplayLine(player, Trinity::StringFormat("ERR:Replay {} could not be started.", replayId));
    }

    void SetReplayFavorite(Player* player, uint32 replayId, bool on)
    {
        uint32 const characterId = player->GetGUID().GetCounter();
        if (on)
        {
            if (!ReplayExistsInAcTable(replayId))
            {
                SendReplayLine(player, Trinity::StringFormat("ERR:There is no replay {}.", replayId));
                return;
            }
            // Direct, so the list asked for next already has it.
            CharacterDatabase.DirectExecute(Trinity::StringFormat(
                "INSERT IGNORE INTO `character_saved_replays` (`character_id`, `replay_id`) VALUES ({}, {})",
                characterId, replayId).c_str());
        }
        else
            CharacterDatabase.DirectExecute(Trinity::StringFormat(
                "DELETE FROM `character_saved_replays` WHERE `character_id` = {} AND `replay_id` = {}",
                characterId, replayId).c_str());

        SendReplayLine(player, Trinity::StringFormat("FAV:{}:{}", replayId, on ? 1 : 0));
    }

    void HandleReplaysRequest(Player* player, std::string_view argument)
    {
        if (!player || !player->GetSession())
            return;

        std::vector<std::string_view> const parts = Trinity::Tokenize(argument, ':', true);
        if (parts.size() == 2 && parts[0] == "LIST")
        {
            SendReplayList(player, parts[1] == "FAV");
            return;
        }

        Optional<uint32> const replayId = parts.size() >= 2 ? Trinity::StringTo<uint32>(parts[1]) : Optional<uint32>();
        if (!replayId || !*replayId)
            return;

        if (parts.size() == 2 && parts[0] == "WATCH")
            WatchReplayFromMaster(player, *replayId);
        else if (parts.size() == 3 && parts[0] == "FAV")
            SetReplayFavorite(player, *replayId, parts[2] == "1");
    }
}

class ReplayGossip : public CreatureScript
{
public:
    ReplayGossip() : CreatureScript("ReplayGossip") { }

    struct replayAI : public ScriptedAI
    {
        replayAI(Creature* creature) : ScriptedAI(creature) { }

        void ShowMainMenu(Player* player)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Replay a Match ID", GOSSIP_SENDER_MAIN, REPLAY_GOSSIP_MATCH_ID, "Enter replay match ID", 0, true);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Favorite a Match ID", GOSSIP_SENDER_MAIN, REPLAY_GOSSIP_FAVORITE_MATCH_ID, "Enter replay match ID to favorite", 0, true);
            AddGossipItemFor(player, GOSSIP_ICON_TAXI, "My favorite matches", GOSSIP_SENDER_MAIN, REPLAY_GOSSIP_MY_FAVORITES);

            std::vector<uint32> matchIds = LoadLast10Replays();
            if (matchIds.empty())
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "No replays found.", GOSSIP_SENDER_MAIN, REPLAY_GOSSIP_BACK);
            else
            {
                for (uint32 matchId : matchIds)
                    AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Replay match " + std::to_string(matchId), GOSSIP_SENDER_MAIN, matchId);
            }

            SendGossipMenuFor(player, 1775757, me->GetGUID());
        }

        bool OnGossipHello(Player* player) override
        {
            ShowMainMenu(player);
            return true;
        }

        bool OnGossipSelect(Player* player, uint32 /*menuId*/, uint32 gossipListId) override
        {
            uint32 action = GetGossipActionFor(player, gossipListId);
            player->PlayerTalkClass->ClearMenus();

            if (action == REPLAY_GOSSIP_MY_FAVORITES)
            {
                std::vector<uint32> matchIds = LoadSavedReplayIds(player->GetGUID().GetCounter());
                if (matchIds.empty())
                    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "No favorite replays found.", GOSSIP_SENDER_MAIN, REPLAY_GOSSIP_BACK);
                else
                    for (uint32 matchId : matchIds)
                        AddGossipItemFor(player, GOSSIP_ICON_BATTLE, "Replay favorite match " + std::to_string(matchId), GOSSIP_SENDER_MAIN, matchId);

                AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Back", GOSSIP_SENDER_MAIN, REPLAY_GOSSIP_BACK);
                SendGossipMenuFor(player, 1775757, me->GetGUID());
                return true;
            }

            if (action == REPLAY_GOSSIP_BACK)
            {
                ShowMainMenu(player);
                return true;
            }

            StartReplay(player, action);
            CloseGossipMenuFor(player);
            return true;
        }

        bool OnGossipSelectCode(Player* player, uint32 /*menuId*/, uint32 gossipListId, char const* code) override
        {
            uint32 action = GetGossipActionFor(player, gossipListId);
            player->PlayerTalkClass->ClearMenus();

            if (!code || !*code)
            {
                CloseGossipMenuFor(player);
                return false;
            }

            uint32 replayId = 0;
            try
            {
                replayId = uint32(std::stoul(code));
            }
            catch (...)
            {
                (void)0; // replay system message removed
                CloseGossipMenuFor(player);
                return false;
            }

            if (action == REPLAY_GOSSIP_MATCH_ID)
            {
                StartReplay(player, replayId);
                CloseGossipMenuFor(player);
                return true;
            }

            if (action == REPLAY_GOSSIP_FAVORITE_MATCH_ID)
            {
                FavoriteReplayForPlayer(player, replayId);
                CloseGossipMenuFor(player);
                return true;
            }

            CloseGossipMenuFor(player);
            return false;
        }
    };

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new replayAI(creature);
    }
};



namespace
{
    // For the screen over the Gurubashi Arena (custom_arena_film.cpp). Any thread.
    bool ReadTape(std::string const& contents, ArenaTape::Tape& tape)
    {
        Optional<std::vector<uint8>> const data = Trinity::Encoding::Base32::Decode(contents);
        MatchRecord record;
        if (!data || !DeserializeMatchDataFromBytes(record, 0, 0, 0, *data))
            return false;

        for (ReplayActor const& actor : record.Actors)
            tape.People.push_back({ 0, actor.OriginalGuid, actor.Name, actor.Race, actor.Class, actor.Gender, actor.Team });
        for (ReplayRosterEvent const& event : record.RosterEvents)
            tape.Changes.push_back({ event.TimestampMs, ObjectGuid(event.Guid), event.Name, event.Race, event.Class, event.Gender, event.Team });
        for (PacketRecord& frame : record.Packets)
            tape.Frames.push_back({ frame.TimestampMs, std::move(frame.Packet) });
        return true;
    }
}

void AddBGReplayScripts()
{
    ArenaTape::Read = &ReadTape;
    new BGReplayServerScript();
    new BGReplayWorldScript();
    new BGReplayPlayerScript();
    new BGReplayBGScript();
    new ReplayGossip();

    AddonRequestRoutes::Register("REPLAYS", &HandleReplaysRequest);
}
