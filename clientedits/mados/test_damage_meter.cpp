// The counting behind the Mados damage meter (centurion-mados WoW/Source/Ui/DamageMeterCore.cpp),
// without the client. From an x64 MSVC shell:
//   cl /nologo /EHsc /std:c++17 /I"<Mados source root>" test_damage_meter.cpp
// then run test_damage_meter.exe. On the Forever-parity machine compile it under the queue lock:
//   pwsh -NoProfile -File D:\mados-forever\mf-lock.ps1 -Locks Queue -Command '<the cl line>'
#include "WoW/Source/Ui/DamageMeterCore.cpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace DamageMeter;

static int failures = 0;
static int checks = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; std::printf("FAILED %s:%d: %s\n", __FUNCTION__, __LINE__, #condition); } } while (0)
#define NEAR(a, b) (std::fabs((a) - (b)) < 1e-6)

static const uint32_t ME = FlagMine | FlagFriendly | FlagControlPlayer | FlagTypePlayer;
static const uint32_t PARTY = FlagParty | FlagFriendly | FlagControlPlayer | FlagTypePlayer;
static const uint32_t MOB = FlagOutsider | FlagHostile | FlagControlNpc | FlagTypeNpc;
static const uint32_t MYPET = FlagMine | FlagFriendly | FlagControlPlayer | FlagTypePet;
static const uint32_t ENEMY = FlagOutsider | FlagHostile | FlagControlPlayer | FlagTypePlayer;

static Unit Me() {
    Unit unit;
    unit.guid = 1;
    unit.name = "Madosprobe";
    unit.flags = ME;
    unit.classId = 1;
    unit.faction = 1;
    unit.isLocalPlayer = true;
    return unit;
}

static Unit Friend() {
    Unit unit;
    unit.guid = 2;
    unit.name = "Healer";
    unit.flags = PARTY;
    unit.classId = 5;
    unit.faction = 1;
    return unit;
}

static Unit Mob(uint32_t entry = 100, const char* name = "Target Dummy", uint64_t spawn = 1) {
    Unit unit;
    unit.guid = 0xF130000000000000ull | (static_cast<uint64_t>(entry) << 24) | spawn;
    unit.creatureId = entry;
    unit.name = name;
    unit.flags = MOB;
    return unit;
}

// My pet, as the client hands it over: credited to me.
static Unit MyPet() {
    Unit unit = Me();
    unit.flags = MYPET;
    unit.petGuid = 0xF140000000000007ull;
    unit.petCreatureId = 416;
    unit.petName = "Wolf";
    return unit;
}

static Unit EnemyPlayer() {
    Unit unit;
    unit.guid = 9;
    unit.name = "Grunt";
    unit.flags = ENEMY;
    unit.classId = 4;
    unit.faction = 2;
    return unit;
}

static Event Hit(double time, const Unit& source, const Unit& dest, int32_t spell, int64_t amount, int64_t overkill = 0) {
    Event event;
    event.kind = Kind::Damage;
    event.time = time;
    event.source = source;
    event.dest = dest;
    event.spellId = spell;
    event.amount = amount;
    event.overkill = overkill;
    return event;
}

static Event Heal(double time, const Unit& source, const Unit& dest, int32_t spell, int64_t amount, int64_t overheal) {
    Event event;
    event.kind = Kind::Heal;
    event.time = time;
    event.source = source;
    event.dest = dest;
    event.spellId = spell;
    event.amount = amount;
    event.overheal = overheal;
    return event;
}

static Event Simple(Kind kind, double time, const Unit& source, const Unit& dest, int32_t spell, int64_t amount = 0) {
    Event event;
    event.kind = kind;
    event.time = time;
    event.source = source;
    event.dest = dest;
    event.spellId = spell;
    event.amount = amount;
    return event;
}

static CombatSession Now(const Meter& meter, int32_t type, double now) {
    CombatSession session;
    meter.GetSessionFromType(SessionType::Current, type, now, session);
    return session;
}

static CombatSession Total(const Meter& meter, int32_t type, double now) {
    CombatSession session;
    meter.GetSessionFromType(SessionType::Overall, type, now, session);
    return session;
}

static const CombatSource* Find(const CombatSession& session, const char* name) {
    for (const CombatSource& source : session.sources) {
        if (source.name == name) {
            return &source;
        }
    }
    return nullptr;
}

static void DamageAndDuration() {
    Meter meter;
    CombatSession none;
    CHECK(!meter.GetSessionFromType(SessionType::Current, DamageDone, 0, none));
    CHECK(meter.GetSessionFromType(SessionType::Overall, DamageDone, 0, none));
    CHECK(none.sources.empty());
    double seconds = 0;
    CHECK(!meter.GetSessionDuration(SessionType::Current, 0, seconds));

    meter.OnEvent(Hit(10, Me(), Mob(), 6603, 100));
    CHECK(meter.OpenSessionId() == 1);
    const Changes first = meter.TakeChanges();
    CHECK(first.currentChanged);
    CHECK(first.sessionId == 1);
    CHECK(first.types & (1u << DamageDone));
    CHECK(first.types & (1u << Dps));
    CHECK(first.types & (1u << EnemyDamageTaken));
    CHECK(!(first.types & (1u << HealingDone)));
    CHECK(meter.TakeChanges().types == 0);

    // overkill is not damage done
    meter.OnEvent(Hit(12, Me(), Mob(), 78, 50, 20));

    CombatSession running = Now(meter, DamageDone, 13);
    CHECK(running.sources.size() == 1);
    CHECK(NEAR(running.totalAmount, 130));
    CHECK(NEAR(running.maxAmount, 130));
    CHECK(NEAR(running.durationSeconds, 3));
    CHECK(running.sources[0].isLocalPlayer);
    CHECK(running.sources[0].guid == 1);
    CHECK(running.sources[0].creatureId == 0);
    CHECK(running.sources[0].classId == 1);
    CHECK(running.sources[0].displayType == DisplayAlly);
    CHECK(NEAR(running.sources[0].amountPerSecond, 130.0 / 3));

    // not flagged in combat: the fight is over two seconds after its last hit, and ends at that hit
    meter.Tick(13);
    CHECK(meter.OpenSessionId() == 1);
    meter.Tick(14.5);
    CHECK(meter.OpenSessionId() == 0);
    CHECK(meter.CurrentSessionId() == 1);
    const Changes closed = meter.TakeChanges();
    CHECK(closed.sessionId == 1);
    CHECK(closed.types == (1u << NumTypes) - 1);

    CombatSession done = Now(meter, Dps, 100);
    CHECK(NEAR(done.durationSeconds, 2));
    CHECK(NEAR(done.sources[0].amountPerSecond, 65));
    CHECK(NEAR(done.sources[0].totalAmount, 130));
    CombatSession overall = Total(meter, DamageDone, 100);
    CHECK(NEAR(overall.durationSeconds, 2));
    CHECK(NEAR(overall.totalAmount, 130));
    CHECK(meter.GetSessionDuration(SessionType::Overall, 100, seconds) && NEAR(seconds, 2));

    // the per-spell breakdown, biggest first, with the overkill kept apart
    CombatSessionSource spells;
    CHECK(meter.GetSourceFromType(SessionType::Current, DamageDone, 1, 0, 100, spells));
    CHECK(spells.spells.size() == 2);
    CHECK(spells.spells[0].spellId == 6603 && NEAR(spells.spells[0].totalAmount, 100));
    CHECK(spells.spells[1].spellId == 78 && NEAR(spells.spells[1].totalAmount, 30));
    CHECK(NEAR(spells.spells[1].overkillAmount, 20));
    CHECK(NEAR(spells.spells[0].amountPerSecond, 50));
    CHECK(NEAR(spells.totalAmount, 130) && NEAR(spells.maxAmount, 100));
    CHECK(meter.GetSourceFromId(1, DamageDone, 1, 0, 100, spells) && spells.spells.size() == 2);
    CHECK(!meter.GetSourceFromId(7, DamageDone, 1, 0, 100, spells));
    CHECK(meter.GetSourceFromType(SessionType::Current, DamageDone, 55, 0, 100, spells) && spells.spells.empty());
}

static void PetsAndEnemies() {
    Meter meter;
    meter.OnEvent(Hit(1, Me(), Mob(), 6603, 100));
    meter.OnEvent(Hit(2, MyPet(), Mob(), 17253, 40));
    meter.OnEvent(Hit(3, Friend(), Mob(), 585, 60));
    meter.OnEvent(Hit(3, Friend(), Mob(200, "Bandit"), 585, 10));

    // the pet's damage is mine, on a line of its own that names it
    CombatSession done = Now(meter, DamageDone, 4);
    CHECK(done.sources.size() == 2);
    CHECK(done.sources[0].name == "Madosprobe" && NEAR(done.sources[0].totalAmount, 140));
    CHECK(done.sources[1].name == "Healer" && NEAR(done.sources[1].totalAmount, 70));
    CHECK(NEAR(done.maxAmount, 140) && NEAR(done.totalAmount, 210));
    CombatSessionSource mine;
    meter.GetSourceFromType(SessionType::Current, DamageDone, 1, 0, 4, mine);
    CHECK(mine.spells.size() == 2);
    CHECK(mine.spells[0].creatureName.empty());
    CHECK(mine.spells[1].spellId == 17253 && mine.spells[1].creatureName == "Wolf");

    // who hurt each enemy: creatures are known by their entry
    CombatSession taken = Now(meter, EnemyDamageTaken, 4);
    CHECK(taken.sources.size() == 2);
    CHECK(taken.sources[0].name == "Target Dummy" && NEAR(taken.sources[0].totalAmount, 200));
    CHECK(taken.sources[0].guid == 0 && taken.sources[0].creatureId == 100);
    CHECK(taken.sources[0].displayType == DisplayEnemy);
    CHECK(taken.sources[1].creatureId == 200 && NEAR(taken.sources[1].totalAmount, 10));
    CombatSessionSource dummy;
    meter.GetSourceFromType(SessionType::Current, EnemyDamageTaken, 0, 100, 4, dummy);
    CHECK(dummy.spells.size() == 2);
    CHECK(dummy.spells[0].unitName == "Madosprobe" && NEAR(dummy.spells[0].totalAmount, 140) && dummy.spells[0].unitClassId == 1);
    CHECK(dummy.spells[1].unitName == "Healer" && NEAR(dummy.spells[1].totalAmount, 60) && dummy.spells[1].unitClassId == 5);

    // hits on my own side are not damage done, and a stranger's fight is not listed
    meter.OnEvent(Hit(4, Me(), Friend(), 100, 500));
    Unit stranger = EnemyPlayer();
    meter.OnEvent(Hit(4, stranger, Mob(), 100, 900));
    done = Now(meter, DamageDone, 5);
    CHECK(done.sources.size() == 2 && NEAR(done.totalAmount, 210));

    // damage taken: by attacker and spell; a pet's wounds are not its owner's
    Unit elite = Mob(300, "Ogre");
    elite.classification = 1;
    meter.OnEvent(Hit(5, elite, Me(), 0, 30));
    meter.OnEvent(Hit(5, elite, Me(), 0, 20));
    meter.OnEvent(Hit(5, elite, MyPet(), 0, 999));
    meter.OnEvent(Hit(5, Mob(), Me(), 9, 5));
    taken = Now(meter, DamageTaken, 6);
    // the 500 above was my hit on Healer: damage Healer took
    const CombatSource* me = Find(taken, "Madosprobe");
    const CombatSource* healer = Find(taken, "Healer");
    CHECK(me && NEAR(me->totalAmount, 55));
    CHECK(healer && NEAR(healer->totalAmount, 500));
    CombatSessionSource hits;
    meter.GetSourceFromType(SessionType::Current, DamageTaken, 1, 0, 6, hits);
    CHECK(hits.spells.size() == 2);
    CHECK(hits.spells[0].unitName == "Ogre" && NEAR(hits.spells[0].totalAmount, 50));
    CHECK(hits.spells[0].isMob && !hits.spells[0].isPet && hits.spells[0].unitClassification == 1);
    CHECK(hits.spells[1].unitName == "Target Dummy" && hits.spells[1].spellId == 9);

    // nothing is ever avoidable here
    CHECK(Now(meter, AvoidableDamageTaken, 6).sources.empty());
}

static void HealingAbsorbsAndCounts() {
    Meter meter;
    meter.OnEvent(Hit(1, Mob(), Me(), 0, 10));
    meter.OnEvent(Heal(2, Friend(), Me(), 2050, 100, 30));
    meter.OnEvent(Heal(2, Friend(), Me(), 2050, 50, 50));       // all overheal: not a line
    meter.OnEvent(Heal(2, Mob(), Mob(), 1, 1000, 0));           // not ours
    meter.OnEvent(Simple(Kind::Absorb, 3, Friend(), Me(), 17, 40));

    CombatSession healing = Now(meter, HealingDone, 5);
    CHECK(healing.sources.size() == 1);
    CHECK(healing.sources[0].name == "Healer" && NEAR(healing.sources[0].totalAmount, 110));
    CHECK(NEAR(Now(meter, Hps, 5).sources[0].amountPerSecond, 110.0 / 4));
    CombatSession absorbs = Now(meter, Absorbs, 5);
    CHECK(absorbs.sources.size() == 1 && NEAR(absorbs.sources[0].totalAmount, 40));
    CombatSessionSource spells;
    meter.GetSourceFromType(SessionType::Current, HealingDone, 2, 0, 5, spells);
    CHECK(spells.spells.size() == 2);
    CHECK(spells.spells[0].spellId == 2050 && NEAR(spells.spells[0].totalAmount, 70));
    CHECK(spells.spells[1].spellId == 17 && NEAR(spells.spells[1].totalAmount, 40));

    meter.OnEvent(Simple(Kind::Interrupt, 4, Me(), Mob(), 6552));
    meter.OnEvent(Simple(Kind::Interrupt, 4, Me(), Mob(), 6552));
    meter.OnEvent(Simple(Kind::Interrupt, 4, Mob(), Me(), 6552));
    meter.OnEvent(Simple(Kind::Dispel, 4, Friend(), Me(), 527));
    CombatSession interrupts = Now(meter, Interrupts, 5);
    CHECK(interrupts.sources.size() == 1 && NEAR(interrupts.sources[0].totalAmount, 2));
    CombatSession dispels = Now(meter, Dispels, 5);
    CHECK(dispels.sources.size() == 1 && dispels.sources[0].name == "Healer" && NEAR(dispels.sources[0].totalAmount, 1));

    const Changes changes = meter.TakeChanges();
    CHECK(changes.types & (1u << Hps));
    CHECK(changes.types & (1u << Absorbs));
    CHECK(changes.types & (1u << Interrupts));
    CHECK(changes.types & (1u << Dispels));
    CHECK(changes.types & (1u << DamageTaken));
}

static void DeathsAndRecap() {
    Meter meter;
    meter.OnEvent(Hit(10, Me(), Mob(), 6603, 1));
    for (int i = 1; i <= 7; i++) {
        Event hit = Hit(10 + i, Mob(300, "Ogre"), Me(), i == 7 ? 500 : 0, 100 * i, i == 7 ? 60 : 0);
        hit.line = i == 7 ? DamageLine::Spell : DamageLine::Swing;
        hit.destHealth = 1000 - 100 * i;
        hit.destMaxHealth = 5000;
        hit.absorbed = i;
        meter.OnEvent(hit);
    }
    meter.OnEvent(Simple(Kind::Death, 17.5, Unit(), Me(), 0));
    // a creature dying is nobody's death
    meter.OnEvent(Simple(Kind::Death, 18, Unit(), Mob(), 0));
    // nor is my pet's
    meter.OnEvent(Simple(Kind::Death, 18, Unit(), MyPet(), 0));

    CombatSession deaths = Now(meter, Deaths, 20);
    CHECK(deaths.sources.size() == 1);
    CHECK(deaths.sources[0].name == "Madosprobe" && deaths.sources[0].isLocalPlayer);
    CHECK(NEAR(deaths.sources[0].deathTimeSeconds, 7.5));
    CHECK(NEAR(deaths.totalAmount, 1) && NEAR(deaths.maxAmount, 1));
    const Recap* recap = meter.GetRecap(deaths.sources[0].deathRecapId);
    CHECK(recap != nullptr);
    CHECK(recap && recap->maxHealth == 5000);
    CHECK(recap && recap->events.size() == Meter::kRecapEvents);
    if (recap && recap->events.size() == 5) {
        // the killing blow first
        CHECK(recap->events[0].amount == 700 && recap->events[0].overkill == 60 && recap->events[0].spellId == 500);
        CHECK(recap->events[0].line == DamageLine::Spell && recap->events[0].sourceName == "Ogre");
        CHECK(recap->events[0].currentHealth == 300 && recap->events[0].absorbed == 7);
        CHECK(recap->events[4].amount == 300 && recap->events[4].line == DamageLine::Swing);
    }
    CHECK(meter.GetRecap(999) == nullptr);
    // Overall lists the death without a time
    CombatSession overall = Total(meter, Deaths, 20);
    CHECK(overall.sources.size() == 1 && overall.sources[0].deathTimeSeconds < 0);
    CHECK(meter.TakeChanges().types & (1u << Deaths));

    // a second death starts from a clean slate
    meter.OnEvent(Hit(30, Mob(300, "Ogre"), Me(), 0, 50));
    meter.OnEvent(Simple(Kind::Death, 31, Unit(), Me(), 0));
    deaths = Now(meter, Deaths, 32);
    CHECK(deaths.sources.size() == 2);
    const Recap* second = meter.GetRecap(deaths.sources[1].deathRecapId);
    CHECK(second && second->events.size() == 1 && second->id != recap->id);
}

static void SessionsSplit() {
    Meter meter;
    // flagged in combat and nothing happened: no session is kept
    meter.SetGroupInCombat(true, 0);
    CHECK(meter.OpenSessionId() == 1);
    meter.Tick(3);
    meter.SetGroupInCombat(false, 5);
    meter.Tick(6);
    CHECK(meter.OpenSessionId() == 1);
    meter.Tick(8);
    CHECK(meter.OpenSessionId() == 0 && meter.CurrentSessionId() == 0);
    CHECK(meter.GetAvailableSessions(8).empty());
    CHECK(NEAR(Total(meter, DamageDone, 8).durationSeconds, 0));
    const Changes dropped = meter.TakeChanges();
    CHECK(dropped.currentChanged && dropped.sessionId == 0);

    // fight one lasts as long as the group is flagged
    meter.SetGroupInCombat(true, 10);
    meter.OnEvent(Hit(11, Me(), Mob(), 6603, 100));
    meter.Tick(30);
    meter.SetGroupInCombat(false, 40);
    meter.Tick(41);
    CHECK(meter.OpenSessionId() == 1);
    meter.Tick(42.5);
    CHECK(meter.OpenSessionId() == 0);
    CHECK(NEAR(Now(meter, DamageDone, 50).durationSeconds, 30));

    // fight two, opened by a hit before the flag arrives
    meter.OnEvent(Hit(60, Mob(200, "Bandit"), Me(), 0, 5));
    CHECK(meter.OpenSessionId() == 2);
    meter.OnEvent(Hit(61, Me(), Mob(200, "Bandit"), 6603, 300));
    meter.Tick(70);

    const std::vector<AvailableSession> sessions = meter.GetAvailableSessions(70);
    CHECK(sessions.size() == 2);
    CHECK(sessions[0].sessionId == 1 && NEAR(sessions[0].durationSeconds, 30) && sessions[0].name.empty());
    CHECK(sessions[1].sessionId == 2 && NEAR(sessions[1].durationSeconds, 1));
    CHECK(meter.CurrentSessionId() == 2);

    CombatSession first;
    CHECK(meter.GetSessionFromId(1, DamageDone, 70, first));
    CHECK(NEAR(first.totalAmount, 100));
    CHECK(NEAR(Now(meter, DamageDone, 70).totalAmount, 300));
    CombatSession overall = Total(meter, DamageDone, 70);
    CHECK(NEAR(overall.totalAmount, 400) && NEAR(overall.durationSeconds, 31));
    CHECK(NEAR(overall.sources[0].amountPerSecond, 400.0 / 31));
    CombatSession missing;
    CHECK(!meter.GetSessionFromId(3, DamageDone, 70, missing) && missing.sources.empty());
    CHECK(!meter.GetSessionFromType(SessionType::Expired, DamageDone, 70, missing));

    // only the newest sessions stay in the menu; Overall keeps everything
    for (int i = 0; i < 40; i++) {
        const double start = 100 + i * 10;
        meter.OnEvent(Hit(start, Me(), Mob(), 6603, 1));
        meter.Tick(start + 5);
    }
    const std::vector<AvailableSession> capped = meter.GetAvailableSessions(1000);
    CHECK(capped.size() == Meter::kMaxSessions);
    CHECK(capped.back().sessionId == 42 && capped.front().sessionId == 13);
    CHECK(NEAR(Total(meter, DamageDone, 1000).totalAmount, 440));
}

// The client asks "in combat?" and ticks ten times a second, in and out of combat: a fight still
// ends 2 seconds after combat does, and its length stops where combat stopped.
static void PolledLikeTheClient() {
    Meter meter;
    auto poll = [&](double from, double to, bool inCombat) {
        for (int i = 0; from + i * 0.1 < to - 1e-9; i++) {
            meter.SetGroupInCombat(inCombat, from + i * 0.1);
            meter.Tick(from + i * 0.1);
        }
    };
    auto length = [&](int32_t id, double now) {
        CombatSession session;
        return meter.GetSessionFromId(id, DamageDone, now, session) ? session.durationSeconds : -1.0;
    };
    poll(0, 1, false);
    CHECK(meter.OpenSessionId() == 0);
    poll(1, 2, true);
    meter.OnEvent(Hit(2, Me(), Mob(), 6603, 7));
    poll(2, 6, true);
    poll(6, 7.5, false);
    CHECK(meter.OpenSessionId() == 1);  // still within the 2 seconds
    poll(7.5, 10, false);
    CHECK(meter.OpenSessionId() == 0);
    CHECK(NEAR(length(1, 10), 5));

    // the next pull is a fight of its own
    poll(10, 11, true);
    meter.OnEvent(Hit(11, Me(), Mob(), 6603, 3));
    poll(11, 12, true);
    poll(12, 20, false);
    CHECK(meter.CurrentSessionId() == 2);
    CHECK(meter.OpenSessionId() == 0);
    CHECK(NEAR(length(1, 20), 5));
    CHECK(NEAR(length(2, 20), 2));

    // back in combat within the 2 seconds: the same fight goes on
    poll(20, 22, true);
    meter.OnEvent(Hit(22, Me(), Mob(), 6603, 3));
    poll(22, 23.5, false);
    poll(23.5, 25, true);
    CHECK(meter.CurrentSessionId() == 3);
    poll(25, 30, false);
    CHECK(meter.CurrentSessionId() == 3 && meter.OpenSessionId() == 0);
}

static void TrainingDummies() {
    // 1 health, never dies: the server's overkill is damage done all the same
    Meter meter;
    Event hit = Hit(1, Me(), Mob(32666, "Expert's Training Dummy"), 6603, 71, 70);
    hit.destHealth = hit.destMaxHealth = 1;
    meter.OnEvent(hit);
    CHECK(NEAR(Now(meter, DamageDone, 2).totalAmount, 71));
    CHECK(NEAR(Now(meter, EnemyDamageTaken, 2).totalAmount, 71));
    hit = Hit(2, Me(), Mob(4952, "Theramore Combat Dummy"), 6603, 100, 58);
    hit.destHealth = hit.destMaxHealth = 42;
    meter.OnEvent(hit);
    CHECK(NEAR(Now(meter, DamageDone, 3).totalAmount, 171));
    // anything else with little health dies of it
    hit = Hit(3, Me(), Mob(721, "Rabbit"), 6603, 100, 92);
    hit.destHealth = hit.destMaxHealth = 8;
    meter.OnEvent(hit);
    CHECK(NEAR(Now(meter, DamageDone, 4).totalAmount, 179));
}

static void BossNames() {
    Meter meter;
    Unit boss = Mob(11583, "Nefarian");
    boss.classification = 3;
    boss.isBoss = true;
    meter.OnEvent(Hit(1, Me(), Mob(), 6603, 10));
    CHECK(meter.GetAvailableSessions(1)[0].name.empty());
    meter.OnEvent(Hit(2, boss, Me(), 0, 10));
    CHECK(meter.GetAvailableSessions(2)[0].name == "Nefarian");
    // the first boss keeps the name
    Unit other = Mob(11584, "Other");
    other.isBoss = true;
    meter.OnEvent(Hit(3, Me(), other, 6603, 10));
    CHECK(meter.GetAvailableSessions(3)[0].name == "Nefarian");
    meter.Tick(10);

    // the encounter frame can name a pull shortly before it starts
    meter.NoteBoss("Onyxia", 20);
    meter.OnEvent(Hit(25, Me(), Mob(), 6603, 10));
    CHECK(meter.GetAvailableSessions(25)[1].name == "Onyxia");
    meter.Tick(40);
    meter.NoteBoss("Stale", 50);
    meter.OnEvent(Hit(70, Me(), Mob(), 6603, 10));
    CHECK(meter.GetAvailableSessions(70)[2].name.empty());
}

static void Matches() {
    Meter meter;
    meter.OnEvent(Hit(1, Me(), Mob(), 6603, 10));
    // walking into a battleground ends the fight outside
    meter.SetMatch(5, "Warsong Gulch", true, 2);
    CHECK(meter.OpenSessionId() == 0 && meter.CurrentSessionId() == 1);

    meter.OnEvent(Hit(10, Me(), EnemyPlayer(), 6603, 100));
    CHECK(meter.OpenSessionId() == 2);
    meter.OnEvent(Hit(11, EnemyPlayer(), Me(), 53, 70));
    meter.Tick(20);
    CHECK(meter.OpenSessionId() == 0);
    // the next fight of the match goes on in the same session
    meter.OnEvent(Hit(100, Me(), EnemyPlayer(), 6603, 50));
    CHECK(meter.OpenSessionId() == 2);
    meter.OnEvent(Simple(Kind::Death, 101, Unit(), EnemyPlayer(), 0));
    meter.Tick(110);

    const std::vector<AvailableSession> sessions = meter.GetAvailableSessions(110);
    CHECK(sessions.size() == 2);
    // 10-11 and a single hit at 100: the two stretches add up
    CHECK(sessions[1].name == "Warsong Gulch" && NEAR(sessions[1].durationSeconds, 1));

    // the other team's players are listed, as enemies
    CombatSession done = Now(meter, DamageDone, 110);
    CHECK(done.sources.size() == 2);
    CHECK(done.sources[0].name == "Madosprobe" && NEAR(done.sources[0].totalAmount, 150) && done.sources[0].displayType == DisplayAlly);
    CHECK(done.sources[1].name == "Grunt" && NEAR(done.sources[1].totalAmount, 70) && done.sources[1].displayType == DisplayEnemy);
    CHECK(done.sources[1].faction == 2 && done.sources[1].classId == 4);
    CombatSession deaths = Now(meter, Deaths, 110);
    CHECK(deaths.sources.size() == 1 && deaths.sources[0].displayType == DisplayEnemy);

    // a boss does not rename a match, and an empty stretch does not drop it
    Unit boss = Mob(1, "Drek'Thar");
    boss.isBoss = true;
    meter.OnEvent(Hit(120, Me(), boss, 6603, 5));
    CHECK(meter.GetAvailableSessions(120)[1].name == "Warsong Gulch");
    meter.Tick(130);
    meter.SetGroupInCombat(true, 200);
    meter.SetGroupInCombat(false, 201);
    meter.Tick(210);
    CHECK(meter.GetAvailableSessions(210).size() == 2);

    // leaving: enemy players are strangers again, and the next match is its own session
    meter.SetMatch(0, "", false, 300);
    meter.OnEvent(Hit(310, EnemyPlayer(), Me(), 53, 70));
    CHECK(meter.OpenSessionId() == 3);
    CHECK(Now(meter, DamageDone, 311).sources.empty());
    meter.SetMatch(6, "Warsong Gulch", true, 320);
    meter.OnEvent(Hit(330, Me(), EnemyPlayer(), 6603, 1));
    CHECK(meter.OpenSessionId() == 4);
    CHECK(meter.GetAvailableSessions(330).back().name == "Warsong Gulch");
}

static void ResetAndOrder() {
    Meter meter;
    // ties keep the order they were first seen in
    meter.OnEvent(Hit(1, Friend(), Mob(), 585, 50));
    meter.OnEvent(Hit(1, Me(), Mob(), 6603, 50));
    CombatSession done = Now(meter, DamageDone, 2);
    CHECK(done.sources[0].name == "Healer" && done.sources[1].name == "Madosprobe");
    meter.OnEvent(Hit(2, Me(), Mob(), 6603, 1));
    done = Now(meter, DamageDone, 2);
    CHECK(done.sources[0].name == "Madosprobe");

    // a name that arrives late replaces the empty one
    Unit unnamed = Friend();
    unnamed.guid = 77;
    unnamed.name.clear();
    meter.OnEvent(Hit(2, unnamed, Mob(), 585, 5));
    unnamed.name = "Latecomer";
    meter.OnEvent(Hit(2, unnamed, Mob(), 585, 5));
    done = Now(meter, DamageDone, 3);
    CHECK(done.sources.size() == 3 && done.sources[2].name == "Latecomer" && NEAR(done.sources[2].totalAmount, 10));

    meter.TakeChanges();
    meter.Reset();
    const Changes changes = meter.TakeChanges();
    CHECK(changes.reset && changes.types == 0);
    CHECK(meter.GetAvailableSessions(3).empty());
    CHECK(Total(meter, DamageDone, 3).sources.empty());
    CHECK(NEAR(Total(meter, DamageDone, 3).durationSeconds, 0));
    CHECK(meter.CurrentSessionId() == 0);
    // the fight goes on: it is session 1 again
    meter.OnEvent(Hit(4, Me(), Mob(), 6603, 9));
    CHECK(meter.OpenSessionId() == 1);
    CHECK(NEAR(Total(meter, DamageDone, 5).totalAmount, 9));
}

static void Shields() {
    ShieldTracker shields;
    Unit caster;
    int32_t spell = 0;
    CHECK(!shields.Credit(1, 0, caster, spell));

    shields.Applied(1, Friend(), 17, 0);
    shields.Applied(1, Me(), 11426, 1);
    // the oldest shield still up takes the hit
    CHECK(shields.Credit(1, 2, caster, spell) && spell == 17 && caster.name == "Healer");
    // the one that just broke took it
    shields.Removed(1, 1, 11426, 3);
    CHECK(shields.Credit(1, 3.1, caster, spell) && spell == 11426 && caster.name == "Madosprobe");
    // and is forgotten after a moment
    CHECK(shields.Credit(1, 5, caster, spell) && spell == 17);
    shields.Removed(1, 0, 17, 6);
    CHECK(shields.Credit(1, 6.5, caster, spell) && spell == 17);
    CHECK(!shields.Credit(1, 8, caster, spell));
    // cast again before it expired: still one shield
    shields.Applied(2, Friend(), 17, 0);
    shields.Applied(2, Friend(), 17, 5);
    shields.Removed(2, 2, 17, 6);
    CHECK(shields.Credit(2, 6, caster, spell));
    CHECK(!shields.Credit(2, 9, caster, spell));
    shields.Applied(3, Friend(), 17, 0);
    shields.Clear();
    CHECK(!shields.Credit(3, 0, caster, spell));
}

// Falling, drowning, lava: nobody did it, so the line is named after what did.
static void Environment() {
    Meter meter;
    meter.SetGroupInCombat(true, 1);
    meter.OnEvent(Hit(2, Me(), Mob(), 6603, 100));
    Event fall = Hit(3, Unit(), Me(), 0, 300);
    fall.environmentalType = "FALLING";
    meter.OnEvent(fall);

    const CombatSession taken = Now(meter, DamageTaken, 4);
    const CombatSource* me = Find(taken, "Madosprobe");
    CHECK(me && NEAR(me->totalAmount, 300));
    CombatSessionSource hits;
    meter.GetSourceFromType(SessionType::Current, DamageTaken, 1, 0, 4, hits);
    CHECK(hits.spells.size() == 1);
    CHECK(hits.spells[0].unitName == "FALLING" && hits.spells[0].spellId == 0);
    CHECK(NEAR(hits.spells[0].totalAmount, 300));

    // the fall is nobody's damage done
    const CombatSession done = Now(meter, DamageDone, 4);
    CHECK(done.sources.size() == 1 && NEAR(done.totalAmount, 100));
}

int main() {
    Environment();
    DamageAndDuration();
    PetsAndEnemies();
    HealingAbsorbsAndCounts();
    DeathsAndRecap();
    SessionsSplit();
    PolledLikeTheClient();
    TrainingDummies();
    BossNames();
    Matches();
    ResetAndOrder();
    Shields();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
