/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

// The scenes of the time slip, included by custom_timeslip.cpp. What a scene is:
//
//   a row in Scenes()    where, under which sky, with whom and with what around them
//   Play                 what happens, in seconds from when the past is there: Say, March,
//                        Approach, Face, Gesture, Ask; it finishes with Over
//   After                optional: what is left in the present
//
// Its people and things are rows of their own (tools/timeslip/world.sql): creatures with
// AIName empty and ScriptName npc_timeslip. A new scene touches nothing else.
//
// {name} and {weapon} are the person's. Nobody in the past calls them he or she: they
// have trouble enough telling what they are looking at.

// ------------------------------------------------------------------------ Hillsbrad
//
// The road between Southshore and Tarren Mill, in the years after the Second War. The
// orcs who lost it sit in camps, there is a king in Lordaeron, and Captain Skarloc is
// taking prisoners to Durnholde, where some have met him since. Nobody there has any
// idea. One of them is from Tarren Mill.

namespace Hillsbrad
{
    enum Who : uint8 { CAPTAIN = 1, PELL, TOBIN, ORC_A, ORC_B, FORTY_ONE, GUARD_A, GUARD_B, GUARD_C, GUARD_D, CAMP_A, CAMP_B, CAGED_A, CAGED_B, CAGED_C, NOW };

    // Whether the house past the well was spoken of.
    constexpr uint8 TOLD = 0x01;

    bool IsBeast(Player const* person)
    {
        switch (person->GetShapeshiftForm())
        {
            case FORM_CAT: case FORM_TRAVEL: case FORM_AQUA: case FORM_BEAR: case FORM_DIREBEAR: case FORM_GHOSTWOLF:
            case FORM_FLIGHT: case FORM_FLIGHT_EPIC:
                return true;
            default:
                return false;
        }
    }

    // What they make of whoever is standing there.
    void Regard(Slip& slip, float at, Player const* person)
    {
        auto two = [&slip, at](uint8 first, char const* one, uint8 second, char const* other)
        {
            Say(slip, at, first, one);
            Say(slip, at + 3.6f, second, other);
        };
        if (IsBeast(person))
            return two(PELL, "It's an animal, sir. Hale halted a column for an animal.", CAPTAIN, "It is standing very politely for an animal, Sergeant.");
        switch (person->GetRace())
        {
            case RACE_ORC:
                return two(PELL, "One of ours has got out, sir.", CAPTAIN, "Out, and dressed, and armed. Whose watch was that, Sergeant?");
            case RACE_UNDEAD_PLAYER:
                return two(TOBIN, "Sir, that one's not well.", CAPTAIN, "Keep back from it, Private. It may be catching.");
            case RACE_TAUREN:
                return two(TOBIN, "There's a cow on the road, sir.", PELL, "It's armed, sir.");
            case RACE_TROLL:
                return two(PELL, "Troll, sir. Wrong color.", CAPTAIN, "They come in colors, Sergeant?");
            case RACE_BLOODELF:
                return two(CAPTAIN, "You are a long way from Quel'Thalas, elf.", TOBIN, "Sir. What's the matter with its eyes?");
            case RACE_DRAENEI:
                return two(TOBIN, "Sir, it's got hooves.", CAPTAIN, "I can see that it has hooves, Private.");
            case RACE_NIGHTELF:
                return two(PELL, "Elf, sir. A large one.", CAPTAIN, "They do not make them in purple, Sergeant.");
            case RACE_GNOME:
                return two(TOBIN, "Is that a child, sir?", PELL, "That's a gnome, Hale. Don't say it again. They write it down.");
            case RACE_DWARF:
                return two(PELL, "Ironforge, sir, by the beard.", CAPTAIN, "Ironforge sends a letter before it sends a dwarf.");
            default:
                return two(PELL, "One of ours, sir. I think.", CAPTAIN, "Whose colors are those? I know every house in Lordaeron, and I do not know those.");
        }
    }

    // What they say to whatever they were told. Returns when that is over.
    float Heard(Slip& slip, std::string said)
    {
        while (!said.empty() && (said.back() == '.' || said.back() == ' ' || said.back() == ','))
            said.pop_back();
        if (said.size() > 70)
            said = said.substr(0, said.find_last_of(' ', 70)) + "...";
        Player const* person = Lead(slip);
        if (person && IsBeast(person))
        {
            Say(slip, 1.8f, CAPTAIN, "Sergeant. Did that just say \"" + said + "\"?");
            Say(slip, 5.8f, PELL, "No, sir. I've decided it didn't.");
            return 9.5f;
        }
        Say(slip, 2.2f, CAPTAIN, "\"" + said + (said.empty() || std::ispunct(uint8(said.back())) ? "\"" : ".\"") + " Is that near Stromgarde, Private?");
        Say(slip, 6.6f, TOBIN, "I don't think so, sir.");
        Say(slip, 9.2f, CAPTAIN, "Write it down all the same.");
        return 12.5f;
    }

    float Saw(Slip& slip, uint32 emote)
    {
        switch (emote)
        {
            case TEXT_EMOTE_SALUTE:
                Gesture(slip, 1.2f, PELL, EMOTE_ONESHOT_SALUTE);
                Say(slip, 3.0f, PELL, "Well. Somebody taught it that.");
                return 6.5f;
            case TEXT_EMOTE_WAVE:
            case TEXT_EMOTE_HELLO:
                Gesture(slip, 1.0f, TOBIN, EMOTE_ONESHOT_WAVE);
                Say(slip, 3.0f, CAPTAIN, "Do not wave back, Private.");
                return 6.5f;
            case TEXT_EMOTE_DANCE:
                Say(slip, 4.0f, CAPTAIN, "Private. Make a note that it dances.");
                return 7.5f;
            case TEXT_EMOTE_BOW:
            case TEXT_EMOTE_KNEEL:
            case TEXT_EMOTE_CURTSEY:
                Say(slip, 2.5f, CAPTAIN, "It has manners, at least. That is more than I can say for the last three.");
                Say(slip, 6.5f, TOBIN, "The last three, sir?");
                return 9.5f;
            default:
                Say(slip, 2.5f, CAPTAIN, "What does that mean, where you are from?");
                Say(slip, 6.0f, PELL, "Nothing good, sir.");
                return 9.0f;
        }
    }

    float HeardNothing(Slip& slip)
    {
        Say(slip, 0.3f, CAPTAIN, "Write that down, Private.");
        Say(slip, 3.4f, TOBIN, "It didn't say anything, sir.");
        Say(slip, 6.2f, CAPTAIN, "Then it will not take you long.");
        return 9.5f;
    }

    // From here it is the old orc's, and then Tobin's.
    void Parting(Slip& slip, float at)
    {
        Player const* person = Lead(slip);
        uint8 const race = person ? person->GetRace() : slip.LeadRace;
        Face(slip, at, FORTY_ONE);
        if (race == RACE_ORC)
        {
            Say(slip, at + 0.8f, FORTY_ONE, "They let you carry it.");
            Say(slip, at + 4.8f, FORTY_ONE, "So it ends, then.");
            at += 4.0f;
        }
        else
            Say(slip, at + 0.8f, FORTY_ONE, "That one smells of rain that has not fallen yet.");
        Say(slip, at + 4.8f, PELL, "Eyes on the road, Forty-One.");

        Say(slip, at + 8.8f, CAPTAIN, race == RACE_UNDEAD_PLAYER ? "Whoever you are, go home. Lie down. Burn the clothes." :
            "Whoever you are, go home. And change your clothes, before somebody takes you for something.");
        Say(slip, at + 13.0f, PELL, "Column! March!", true);
        for (uint8 const who : { CAPTAIN, PELL, ORC_A, ORC_B, FORTY_ONE, GUARD_A, GUARD_B, GUARD_C, GUARD_D })
            March(slip, at + (who == CAPTAIN ? 13.4f : who == PELL ? 14.2f : 15.0f), who, 62.0f);

        // And one of them stays a moment.
        Approach(slip, at + 14.6f, TOBIN, 3.0f);
        Say(slip, at + 17.4f, TOBIN, "Don't mind the captain. He's like that with everybody.");
        Say(slip, at + 21.6f, TOBIN, "I'm Tobin. I'm from Tarren Mill, up the road. Third house past the well.");
        At(slip, at + 21.6f, [](Slip& s) { s.Flags |= TOLD; });
        Say(slip, at + 26.4f, TOBIN, "I'll be home by winter. You could come by. My mother always makes too much cake.");
        Say(slip, at + 31.4f, TOBIN, "They're never going to believe me about you.");
        Say(slip, at + 36.0f, TOBIN, "Is it getting dark to you? It's only\xE2\x80\x94");
        Over(slip, at + 37.6f);
    }

    void Play(Slip& slip)
    {
        for (Role const& role : slip.What->Cast)
            if (role.OnRoad)
                March(slip, 0.2f, role.Id, 24.0f);
        for (uint8 const who : { CAMP_A, CAMP_B })
            Gesture(slip, 6.0f, who, EMOTE_ONESHOT_TALK);

        Say(slip, 1.6f, PELL, "Left. Left. Left. The other left, Hale.");
        Say(slip, 6.0f, TOBIN, "Sergeant? There's somebody on the road.");
        Say(slip, 8.8f, PELL, "Column! Halt!", true);
        Approach(slip, 10.2f, CAPTAIN, 6.5f);
        Approach(slip, 10.8f, PELL, 5.0f, 0.75f);
        Approach(slip, 11.4f, TOBIN, 5.0f, -0.75f);
        for (uint8 const who : { GUARD_A, GUARD_B, GUARD_C, GUARD_D, ORC_A, ORC_B })
            Face(slip, 12.0f, who);
        Say(slip, 13.6f, CAPTAIN, "In the name of King Terenas, stand where you are.");

        At(slip, 17.8f, [](Slip& s)
        {
            Player const* person = Lead(s);
            if (!person)
                return;
            s.Base = Now();
            Regard(s, 0.0f, person);
            float at = 8.0f;
            if (person->IsMounted())
            {
                Say(s, at, PELL, "And what do you call that you're sitting on?");
                at += 4.0f;
            }
            Face(s, at - 0.2f, TOBIN);
            Say(s, at, TOBIN, IsBeast(person) ? "Hello. Are you lost?" : "Why are you dressed like that?");
            Ask(s, at + 0.5f, 14,
                [](Slip& slip, std::string const& words) { Parting(slip, Heard(slip, words)); },
                [](Slip& slip, uint32 emote) { Parting(slip, Saw(slip, emote)); },
                [](Slip& slip) { Parting(slip, HeardNothing(slip)); });
        });
    }

    // The same place, the same evening as before. He has been standing on that spot for a while.
    void After(Slip& slip)
    {
        Player* person = Lead(slip);
        if (!person || !slip.Mark.IsPositionValid() || person->GetExactDist2d(&slip.Mark) > 35.0f)
            return;
        bool const struck = !slip.Struck.empty();
        bool const undead = slip.LeadRace == RACE_UNDEAD_PLAYER;

        At(slip, struck ? 3.0f : 1.6f, [](Slip& s)
        {
            Player* who = Lead(s);
            if (!who)
                return;
            TempSummon* tobin = who->SummonCreature(927006, s.Mark, TEMPSUMMON_TIMED_DESPAWN, Seconds(75));
            if (!tobin)
                return;
            tobin->SetPhaseMask(PHASEMASK_NORMAL, true);
            tobin->SetFacingToObject(who);
            s.Cast[NOW] = tobin->GetGUID();
        });
        Say(slip, 5.0f, NOW, "There you are.");
        Say(slip, 9.0f, NOW, "Same clothes, even. I told them. All these years, I told them.");
        float at = 15.0f;
        if (struck)
        {
            if (slip.Struck == "Tobin Hale")
                Say(slip, at, NOW, "You hit me, you know. It's all right. I've had worse since.");
            else
                Say(slip, at, NOW, "You hit " + slip.Struck + ". People were still telling that one after they'd died.");
            at += 6.0f;
        }
        else
        {
            if (undead)
                Say(slip, at, NOW, "The captain said to keep back from you. He thought it might be catching.");
            else
                Say(slip, at, NOW, "They said I'd been at the cider.");
            at += 5.5f;
            if (undead)
            {
                Say(slip, at, NOW, "Well.");
                at += 4.0f;
            }
        }
        if (slip.Flags & TOLD)
        {
            Say(slip, at, NOW, "You never did come by the house.");
            Say(slip, at + 5.5f, NOW, "It's all right. Neither did I.");
            at += 5.5f;
        }
        At(slip, at + 4.5f, [](Slip& s)
        {
            // Up the road, where the smoke used to be.
            if (Creature* tobin = Actor(s, NOW))
                WalkPath(s, tobin, { { -408, -670 }, { -403, -684 }, { -396, -700 }, { -390, -716 }, { -384, -732 } });
        });
        At(slip, at + 17.0f, [](Slip& s)
        {
            if (Creature* tobin = Actor(s, NOW))
                Atmosphere::Wear(tobin, Atmosphere::LOOK_NEARLY_GONE, 30);
        });
        At(slip, at + 20.0f, [](Slip& s)
        {
            if (Creature* tobin = Actor(s, NOW))
                tobin->DespawnOrUnsummon();
        });
    }

    char const* Click(uint8 role)
    {
        switch (role)
        {
            case GUARD_A: case GUARD_B: case GUARD_C: case GUARD_D: return "The captain does the talking.";
            case CAMP_A: return "Supper's for the camp. You're not the camp.";
            case CAMP_B: return "Hands away from the cage. They don't bite, but they look at you.";
            case ORC_A: case ORC_B: return "...";
            case CAGED_A: return "Is it still day?";
            case CAGED_B: case CAGED_C: return "...";
            case FORTY_ONE: return "I had a name. Ask me for it some other year.";
            default: return nullptr;
        }
    }

    Scene Write()
    {
        Scene scene;
        scene.Key = "hillsbrad";
        scene.MapId = 0;
        scene.ZoneId = 267;
        scene.Middle = { -410.0f, -664.0f };
        scene.Near = 42.0f;
        scene.Reach = 75.0f;
        scene.Sky.Light = 455;              // a low, warm, brown evening
        scene.Sky.Music = 10770;            // what Old Hillsbrad sounds like
        scene.Sky.Sound = 6594;             // a bell, somewhere
        scene.Sky.InMs = 3600;
        scene.Sky.OutMs = 350;
        scene.SnapSound = 13006;
        scene.Seconds = 135;
        scene.Stays = TOBIN;
        scene.Road = { { -384, -732 }, { -390, -716 }, { -396, -700 }, { -403, -684 }, { -408, -670 }, { -413, -656 }, { -418, -642 },
            { -423, -626 }, { -429, -606 }, { -433, -590 } };
        scene.Props =
        {
            { 927000, -378.0f, -640.0f, 3.4f },         // the large tent
            { 927001, -384.0f, -622.0f, 3.6f },
            { 927001, -393.0f, -609.0f, 3.9f },
            { 927002, -388.0f, -654.0f, 3.5f },         // the cage
            { 927003, -398.0f, -628.0f, 1.9f },         // the wagon
            { 927004, -391.0f, -637.0f, 0.0f },         // their fire
            { 927005, -401.0f, -671.0f, 3.5f },         // and the banners of a kingdom that was there
            { 927005, -414.0f, -633.0f, 3.5f },
        };
        scene.Cast =
        {
            { CAPTAIN,   927000, 47.0f, 0.0f, 0.0f, true, 2404 },
            { PELL,      927001, 42.0f, 2.2f, 0.0f, true },
            { GUARD_A,   927003, 38.0f, 1.3f, 0.0f, true },
            { GUARD_B,   927003, 38.0f, -1.3f, 0.0f, true },
            { ORC_A,     927004, 34.0f, 0.9f, 0.0f, true },
            { ORC_B,     927004, 31.0f, -0.9f, 0.0f, true },
            { FORTY_ONE, 927005, 28.0f, 0.5f, 0.0f, true },
            { GUARD_C,   927003, 24.0f, 1.3f, 0.0f, true },
            { GUARD_D,   927003, 24.0f, -1.3f, 0.0f, true },
            { TOBIN,     927002, 20.0f, 0.4f, 0.0f, true },
            { CAMP_A,    927007, -393.5f, -635.5f, 5.6f },
            { CAMP_B,    927007, -394.0f, -657.0f, 0.5f },
            { CAGED_A,   927004, -388.6f, -653.4f, 3.5f, false, 0, UNIT_STAND_STATE_SIT },
            { CAGED_B,   927004, -387.2f, -655.2f, 2.0f, false, 0, UNIT_STAND_STATE_SIT },
            { CAGED_C,   927004, -387.0f, -652.8f, 5.0f, false, 0, UNIT_STAND_STATE_SLEEP },
        };
        scene.Play = Play;
        scene.After = After;
        scene.Click = Click;
        return scene;
    }
}

// ------------------------------------------------------------------------ all of them

std::vector<Scene> const& Scenes()
{
    static std::vector<Scene> const scenes =
    {
        Hillsbrad::Write(),
    };
    return scenes;
}
