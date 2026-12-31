// What a bot casts in a fight on a realm that runs Forever's classes
// (EternityRules::ForeverClasses). Included by PlayerbotPvpCore.cpp, inside its
// anonymous namespace, because it builds on that file's target pickers and
// castability check. Nothing here runs with the switch off:
// SelectClassicClassSpell branches here only while playerbot::Forever::Active().
//
// Spells are named by the id of their first rank throughout. The rank is
// resolved where a spell is checked and cast, and the retry loop that drops a
// failed pick goes by the id named here, so one ability has to keep one id.

    using ForeverTargetMode = playerbot::PvpClassSpellContext::TargetMode;

    // The options of one decision pass. The guards every option shares sit
    // here: the bot knows the spell, it is off cooldown, and there is somebody
    // to cast it on. Range, power, stance and target rules are
    // IsDecisionImmediatelyCastable's.
    class ForeverPicker
    {
    public:
        ForeverPicker(Player const* player, Unit const* enemy)
            : _player(player), _enemy(HasHostileTarget(player, enemy) ? enemy : nullptr)
        {
            _candidates.reserve(32);
        }

        bool Knows(uint32 spellId) const { return playerbot::Forever::KnownRank(_player, spellId) != 0; }
        bool Ready(uint32 spellId) const { return IsSpellReady(_player, spellId); }

        void Enemy(bool condition, float priority, char const* name, char const* reason, uint32 spellId, Unit const* target = nullptr, int32 maxCastTimeMs = -1)
        {
            if (!target)
                target = _enemy;
            if (condition && target && Ready(spellId) && Possible(spellId, target))
                Add(priority, { name, reason, spellId, ForeverTargetMode::Enemy, target->GetGUID() }, maxCastTimeMs);
        }

        void Self(bool condition, float priority, char const* name, char const* reason, uint32 spellId, int32 maxCastTimeMs = -1)
        {
            if (condition && Ready(spellId) && Possible(spellId, nullptr))
                Add(priority, { name, reason, spellId, ForeverTargetMode::Self, _player->GetGUID() }, maxCastTimeMs);
        }

        // An ally, which may be the bot itself.
        void Ally(Unit const* target, float priority, char const* name, char const* reason, uint32 spellId, int32 maxCastTimeMs = -1)
        {
            if (target && Ready(spellId))
                Add(priority, { name, reason, spellId, target == _player ? ForeverTargetMode::Self : ForeverTargetMode::Ally, target->GetGUID() }, maxCastTimeMs);
        }

        // A spell of the bot's own that lands on its pet.
        void Pet(bool condition, float priority, char const* name, char const* reason, uint32 spellId)
        {
            if (condition && _player->GetPet() && Ready(spellId))
                Add(priority, { name, reason, spellId, ForeverTargetMode::Pet, _player->GetPet()->GetGUID() });
        }

        // A spell the pet casts.
        void ByPet(Unit const* target, float priority, char const* name, char const* reason, uint32 spellId, ForeverTargetMode mode)
        {
            if (target && IsPetSpellReady(_player, spellId))
                Add(priority, { name, reason, spellId, mode, target->GetGUID() });
        }

        void Item(bool condition, float priority, char const* name, char const* reason, uint32 itemEntry)
        {
            if (condition && itemEntry && IsOnUseItemReady(_player, itemEntry))
                Add(priority, { name, reason, 0, ForeverTargetMode::Self, _player->GetGUID(), itemEntry });
        }

        void Wand(bool condition, float priority)
        {
            if (condition && _enemy && IsWandShootReadyForDecision(_player))
                Add(priority, { "shoot wand", "wand while mana is short or nothing better is ready", kWandShootSpellId, ForeverTargetMode::Enemy, _enemy->GetGUID() });
        }

        template <class Predicate>
        void Drop(Predicate&& unwanted)
        {
            _candidates.erase(std::remove_if(_candidates.begin(), _candidates.end(),
                [&unwanted](PrioritizedSpellDecision const& candidate) { return unwanted(candidate.decision.spellId); }), _candidates.end());
        }

        SpellDecision Pick(Unit const* ally = nullptr)
        {
            return SelectHighestPriorityCastableDecision(_candidates, _player, _enemy, ally);
        }

    private:
        // Not now, however close the bot gets: the strike after a dodge, parry or
        // kill that has not happened, a spell for undead only, the wrong weapon.
        // With nothing castable the best option is tried anyway, because it leads
        // the bot into reach, and none of these would.
        bool Possible(uint32 spellId, Unit const* target) const
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(playerbot::Forever::KnownRank(_player, spellId));
            if (!spellInfo)
                return true;
            spellInfo = playerbot::Forever::EffectiveSpell(_player, spellInfo);
            return (!spellInfo->CasterAuraState || _player->HasAuraState(AuraStateType(spellInfo->CasterAuraState), spellInfo, _player)) &&
                (!target || spellInfo->CheckTargetCreatureType(target)) &&
                (!spellInfo->NeedsComboPoints() || _player->GetComboPoints(spellInfo->NeedsExplicitUnitTarget() ? target : nullptr)) &&
                (spellInfo->EquippedItemClass < 0 || _player->HasItemFitToSpellRequirements(spellInfo));
        }

        void Add(float priority, SpellDecision decision, int32 maxCastTimeMs = -1)
        {
            // Reject before ranking. Even an uncastable first choice can be
            // returned as the movement fallback when every candidate fails.
            if (maxCastTimeMs >= 0)
            {
                SpellInfo const* rank = sSpellMgr->GetSpellInfo(playerbot::Forever::KnownRank(_player, decision.spellId));
                if (!rank || !playerbot::Forever::MeetsCastTimeLimit(_player, playerbot::Forever::CastTimeMs(_player, rank), maxCastTimeMs))
                    return;
                decision.maxCastTimeMs = maxCastTimeMs;
            }
            AddDecisionCandidate(_candidates, true, priority, decision);
        }

        Player const* _player;
        Unit const* _enemy;
        std::vector<PrioritizedSpellDecision> _candidates;
    };

    // Concentration Aura's effects past the third (spell_linked_spell). It counts
    // as a paladin aura itself, and only one may be on, so it is the one that stays.
    constexpr uint32 kForeverConcentrationAuraHelper = 1410038;

    template <class Visitor>
    void ForeverVisitGroup(Player const* player, float distance, Visitor&& visit)
    {
        visit(player);
        if (Group const* group = player->GetGroup())
            for (GroupReference const* itr = group->GetFirstMember(); itr; itr = itr->next())
                if (Player const* member = itr->GetSource())
                    if (member != player && member->IsAlive() && member->IsInMap(player) && player->IsWithinDistInMap(member, distance))
                        visit(member);
    }

    // Creatures count once they fight the bot or its group.
    template <class Predicate>
    uint32 ForeverCountAttackers(Player const* player, Predicate&& matches)
    {
        std::vector<Unit const*> creatures;
        ForeverVisitGroup(player, 60.0f, [&](Player const* member)
        {
            for (Unit const* attacker : member->getAttackers())
                if (attacker->GetTypeId() == TYPEID_UNIT && attacker->IsAlive() && matches(attacker) &&
                    std::find(creatures.begin(), creatures.end(), attacker) == creatures.end())
                    creatures.push_back(attacker);
        });
        return uint32(creatures.size());
    }

    uint32 ForeverEnemyCount(Player const* player, float distance)
    {
        return CountNearbyEnemies(player, distance) + ForeverCountAttackers(player, [&](Unit const* attacker)
        {
            return player->IsWithinDistInMap(attacker, distance);
        });
    }

    // Ground spells land at the selected enemy. A crowd spread across the
    // caster's entire range can still leave only one enemy in the blast.
    uint32 ForeverEnemyCountAtTarget(Player const* player, Unit const* target, float radius)
    {
        if (!player->FindMap() || radius <= 0.0f)
            return 0;

        bool wouldBreakControl = false;
        auto inArea = [&](Unit const* enemy)
        {
            if (!enemy || target->GetExactDistSq(enemy) > radius * radius ||
                !HasHostileTarget(player, enemy) || (enemy != target && !target->IsWithinLOSInMap(enemy)))
                return false;
            if (HasBreakableCrowdControl(player, enemy))
            {
                wouldBreakControl = true;
                return false;
            }
            return !IsTargetEffectivelyImmune(player, enemy);
        };

        uint32 count = ForeverCountAttackers(player, inArea);
        Map::PlayerList const& players = player->FindMap()->GetPlayers();
        for (auto itr = players.begin(); itr != players.end(); ++itr)
            if (inArea(itr->GetSource()))
                ++count;
        return wouldBreakControl ? 0 : count;
    }

    bool ForeverGroundCluster(Player const* player, Unit const* target, uint32 spellId, uint32 minimum)
    {
        if (!IsSpellReady(player, spellId))
            return false;
        SpellInfo const* rank = sSpellMgr->GetSpellInfo(playerbot::Forever::KnownRank(player, spellId));
        return rank && ForeverEnemyCountAtTarget(player, target, rank->GetEffect(EFFECT_0).CalcRadius()) >= minimum;
    }

    // Another enemy in the same fight than the kill target.
    Unit const* ForeverOtherEnemy(Player const* player, Unit const* target, float distance)
    {
        Unit const* other = nullptr;
        ForeverVisitGroup(player, 60.0f, [&](Player const* member)
        {
            for (Unit const* attacker : member->getAttackers())
                if (!other && attacker != target && HasHostileTarget(player, attacker) && player->IsWithinDistInMap(attacker, distance) &&
                    player->IsWithinLOSInMap(attacker) && !HasBreakableCrowdControl(player, attacker))
                    other = attacker;
        });
        return other;
    }

    // Who a tank should pull back: a creature hitting somebody else in the group.
    Unit const* ForeverLooseAttacker(Player const* player, Unit const* target, float distance)
    {
        auto loose = [&](Unit const* attacker)
        {
            Unit const* victim = attacker ? attacker->GetVictim() : nullptr;
            return victim && victim != player && attacker->GetTypeId() == TYPEID_UNIT && HasHostileTarget(player, attacker) &&
                IsFriendlySupportTarget(player, victim) && player->IsWithinDistInMap(attacker, distance);
        };

        if (loose(target))
            return target;

        Unit const* found = nullptr;
        if (player->GetGroup())
            ForeverVisitGroup(player, 40.0f, [&](Player const* member)
            {
                for (Unit const* attacker : member->getAttackers())
                    if (!found && loose(attacker))
                        found = attacker;
            });
        return found;
    }

    uint32 ForeverHurtGroupMembers(Player const* player, float distance, float healthPct)
    {
        uint32 hurt = 0;
        ForeverVisitGroup(player, distance, [&](Player const* member)
        {
            if (member->GetHealthPct() < healthPct)
                ++hurt;
        });
        return hurt;
    }

    bool ForeverIsPlayer(Unit const* unit)
    {
        return unit && unit->GetTypeId() == TYPEID_PLAYER;
    }

    // Worth a cooldown or a damage-over-time spell that needs time to pay off.
    bool ForeverLastsAWhile(Player const* player, Unit const* target)
    {
        return target && (ForeverIsPlayer(target) ? target->GetHealthPct() > 30.0f :
            target->GetHealth() > uint64(player->GetMaxHealth()) / 2 && target->GetHealthPct() > 35.0f);
    }

    // The bot's own aura of this ability is missing or about to run out.
    bool ForeverNeedsAura(Unit const* unit, uint32 spellId, ObjectGuid casterGuid, int32 refreshMs = 0)
    {
        if (!unit)
            return false;

        bool found = false;
        int32 longest = 0;
        playerbot::Forever::FindRank(spellId, [&](uint32 rank)
        {
            if (Aura const* aura = unit->GetAura(rank, casterGuid))
            {
                found = true;
                longest = aura->IsPermanent() ? std::numeric_limits<int32>::max() : std::max(longest, aura->GetDuration());
            }
            return false;
        });
        return !found || longest < refreshMs;
    }

    uint32 ForeverAuraStacks(Unit const* unit, uint32 spellId)
    {
        Aura const* aura = unit ? GetAuraFromSpellChain(unit, spellId) : nullptr;
        return aura ? aura->GetStackAmount() : 0;
    }

    bool ForeverHoldsDagger(Player const* player, WeaponAttackType attackType)
    {
        Item const* weapon = player->GetWeaponForAttack(attackType, true);
        return weapon && weapon->GetTemplate() && weapon->GetTemplate()->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER;
    }

    // Taking hits from something, or a player in melee reach of the bot.
    bool ForeverUnderMeleePressure(Player const* player)
    {
        for (Unit const* attacker : player->getAttackers())
            if (attacker->IsAlive() && attacker->IsWithinMeleeRange(player))
                return true;
        return CountNearbyMeleeThreats(player, 8.0f) != 0;
    }

    SpellDecision SelectWarriorSpellForever(Player const* player, Unit const* target)
    {
        if (!HasHostileTarget(player, target))
        {
            SetWarriorGapCloserDiagnostic(player, "early_exit=no_hostile_target forever=yes");
            return {};
        }

        Unit const* enemy = SelectWarriorPriorityTarget(player, target, 25.0f);
        if (!HasHostileTarget(player, enemy))
            enemy = target;

        // Charge and Intercept move the warrior; decide again once it lands.
        if (HasActiveMovementEffectSpline(player))
        {
            SetWarriorGapCloserDiagnostic(player, "early_exit=movement_effect_spline forever=yes");
            return {};
        }

        ForeverPicker pick(player, enemy);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const fury = tree == 1;
        bool const protection = tree == 2;
        bool const battle = player->HasAura(2457);
        bool const defensive = player->HasAura(71);
        bool const berserker = player->HasAura(2458);
        bool const shield = HasShieldEquipped(player);
        uint32 const rage = player->GetPower(POWER_RAGE);
        bool const inMelee = player->IsWithinMeleeRange(enemy);
        uint32 const homeStance = protection && pick.Knows(71) ? 71 : (fury && pick.Knows(2458) ? 2458 : 2457);

        // Vanguard makes Charge castable from Defensive Stance too.
        uint32 const chargeRank = playerbot::Forever::KnownRank(player, 100);
        SpellInfo const* chargeInfo = chargeRank ? sSpellMgr->GetSpellInfo(chargeRank) : nullptr;
        bool const chargeFromDefensive = chargeInfo && playerbot::Forever::EffectiveSpell(player, chargeInfo) != chargeInfo;
        bool const chargePathRefused = playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, kPlayerbotChargePathRefusedToken);
        bool const gapToClose = !chargePathRefused && !player->IsWithinMeleeRange(target) && !player->IsWithinDistInMap(target, 8.0f);
        bool const charge = gapToClose && !player->IsInCombat() && pick.Ready(100);
        bool const wantsIntercept = gapToClose && player->IsInCombat() && player->IsWithinDistInMap(target, 25.0f) && pick.Ready(20252) &&
            (!protection || ForeverIsPlayer(target));
        bool const intercept = wantsIntercept && berserker && CanAffordSpellPowerCost(player, 20252);

        {
            std::ostringstream diagnostic;
            diagnostic << "forever=yes tree=" << uint32(tree) << " target=" << target->GetName() << " dist=" << player->GetDistance(target)
                << " in_melee=" << (inMelee ? "yes" : "no") << " combat=" << (player->IsInCombat() ? "yes" : "no")
                << " charge=" << (charge ? "yes" : "no") << " wants_icept=" << (wantsIntercept ? "yes" : "no")
                << " path_refused=" << (chargePathRefused ? "yes" : "no") << " rage=" << rage / 10;
            SetWarriorGapCloserDiagnostic(player, diagnostic.str());
        }

        Unit const* castingTarget = SelectEnemyCastingTarget(player, 8.0f, enemy);
        Unit const* meleeThreat = SelectNearbyMeleeTarget(player, enemy, 8.0f);
        Unit const* looseTarget = protection ? ForeverLooseAttacker(player, enemy, 15.0f) : nullptr;
        uint32 const enemies = ForeverEnemyCount(player, 8.0f);
        bool const lasts = ForeverLastsAWhile(player, enemy);
        ObjectGuid const self = player->GetGUID();

        // Survival and control.
        pick.Self(player->HealthBelowPct(25), 61.0f, "warrior last stand", "emergency health below 25 percent", 12975);
        pick.Self(player->HealthBelowPct(30) && defensive && shield, 60.8f, "warrior shield wall", "emergency damage reduction", 871);
        pick.Self(player->HasAuraWithMechanic(1 << MECHANIC_FEAR) && berserker, 60.5f, "warrior berserker rage", "break fear", 18499);
        pick.Enemy(castingTarget && shield && (battle || defensive), 60.0f, "warrior shield bash", "interrupt a nearby cast", 72, castingTarget);
        pick.Enemy(castingTarget && berserker, 59.8f, "warrior pummel", "interrupt a nearby cast", 6552, castingTarget);
        pick.Self(castingTarget && !shield && !berserker && rage >= 100 && pick.Ready(6552), 59.6f,
            "warrior berserker stance", "swap to pummel a cast", 2458);
        pick.Self(battle && !protection && enemies >= 2 && player->HealthBelowPct(60), 58.5f, "warrior retaliation", "strike back at several attackers", 20230);
        pick.Enemy(defensive && meleeThreat && player->IsWithinMeleeRange(meleeThreat) && meleeThreat->CanUseAttackType(BASE_ATTACK), 58.0f,
            "warrior disarm", "disarm a melee attacker", 676, meleeThreat);
        pick.Self(looseTarget && !defensive && !charge && !wantsIntercept && pick.Ready(355), 57.2f, "warrior defensive stance", "swap to taunt", 71);
        pick.Enemy(looseTarget && defensive, 56.8f, "warrior taunt", "pull an attacker off an ally", 355, looseTarget);
        pick.Self(CountNearbyUnsNaredEnemies(player, 10.0f) >= 2, 56.0f, "warrior piercing howl", "slow several enemies", 12323);
        pick.Enemy(CountNearbyEnemies(player, 10.0f) >= 2 && player->HealthBelowPct(60), 55.5f,
            "warrior intimidating shout", "fear the enemies around when outnumbered", 5246);

        // Getting there.
        bool const interceptAffordable = rage >= 100 || pick.Ready(2687);
        pick.Self(charge && !battle && !(defensive && chargeFromDefensive), 52.5f, "warrior battle stance", "swap to charge", 2457);
        pick.Enemy(charge, 52.0f, "warrior charge", "open the fight", 100, target);
        pick.Self(wantsIntercept && !berserker && interceptAffordable, 51.5f, "warrior berserker stance", "swap to intercept", 2458);
        pick.Self(wantsIntercept && berserker && !intercept, 51.25f, "warrior bloodrage", "rage for intercept", 2687);
        pick.Enemy(intercept, 51.0f, "warrior intercept", "close the gap in combat", 20252, target);
        // A stance change keeps 25 rage at most, so go home once little is lost.
        pick.Self(!charge && !wantsIntercept && !castingTarget && !player->HasAura(homeStance) && rage <= 250, 50.5f,
            homeStance == 71 ? "warrior defensive stance" : (homeStance == 2458 ? "warrior berserker stance" : "warrior battle stance"),
            "return to the stance the build fights in", homeStance);

        // Shared strikes. Below the talents these are the whole rotation.
        bool const closing = charge || wantsIntercept;
        pick.Self(!closing && player->IsInCombat() && inMelee && rage < 150 && !player->HealthBelowPct(40), 54.0f,
            "warrior bloodrage", "start the rage engine", 2687);
        pick.Enemy(inMelee && enemy->HealthBelowPct(20) && !defensive, 50.0f, "warrior execute", "finish a wounded enemy", 5308);
        pick.Enemy(inMelee, 49.8f, "warrior victory rush", "free strike and heal after a kill", 402927);
        // Bloodthrill also enables Overpower. After switching to Pummel,
        // return to Battle Stance before the opening expires.
        pick.Self(tree == 0 && berserker && inMelee && !castingTarget && player->GetComboPoints(enemy) && pick.Ready(7384),
            50.6f, "warrior battle stance", "use an overpower opening", 2457);
        pick.Enemy(inMelee && battle, 49.0f, "warrior overpower", "punish a dodge", 7384);
        pick.Enemy(inMelee && !defensive && ForeverIsPlayer(enemy) && ForeverNeedsAura(enemy, 1715, ObjectGuid::Empty, 2000) &&
            !enemy->HasAuraWithMechanic(1 << MECHANIC_SNARE), 48.5f, "warrior hamstring", "keep a player in reach", 1715);
        pick.Self(!closing && !HasAuraFromSpellChain(player, 6673), 48.0f, "warrior battle shout", "maintain attack power", 6673);

        if (protection)
        {
            pick.Self(defensive && shield && inMelee && enemy->GetVictim() == player, 49.0f, "warrior shield block", "block and unlock revenge", 2565);
            pick.Enemy(inMelee && defensive, 48.8f, "warrior revenge", "counterattack after a block, dodge or parry", 6572);
            pick.Enemy(inMelee && shield, 48.6f, "warrior shield slam", "threat and damage", 23922);
            Unit const* stunTarget = ForeverIsPlayer(enemy) ? SelectUnstunDREnemyTarget(player, enemy, 5.0f, 12809) : enemy;
            pick.Enemy(stunTarget && player->IsWithinMeleeRange(stunTarget), stunTarget == castingTarget ? 59.7f : 47.5f, "warrior concussion blow", "stun the target", 12809, stunTarget);
            pick.Enemy(inMelee && ForeverAuraStacks(enemy, 7386) < 5, 46.0f, "warrior sunder armor", "stack threat and armor reduction", 7386);
            pick.Enemy(inMelee && ForeverNeedsAura(enemy, 7386, ObjectGuid::Empty, 8000), 47.2f, "warrior sunder armor", "keep sunder armor up", 7386);
            pick.Self(inMelee && !ForeverIsPlayer(enemy) && !HasAuraFromSpellChain(enemy, 1160), 45.0f, "warrior demoralizing shout", "weaken the attackers", 1160);
        }
        else if (fury)
        {
            pick.Self(inMelee && lasts, 49.5f, "warrior death wish", "burst in melee", 12328);
            pick.Self(inMelee && berserker && lasts && ForeverIsPlayer(enemy), 49.4f, "warrior recklessness", "burst against a player", 1719);
            pick.Self(inMelee && lasts && rage < 700 && !player->HasAura(1329555), 49.2f, "warrior reckless swings", "more rage from the next swings", 1329555);
            pick.Enemy(inMelee, enemies >= 2 ? 46.0f : 47.8f, "warrior bloodthirst", "primary strike", 23881);
        }
        else
        {
            pick.Self(inMelee && battle && enemies >= 2, 47.5f, "warrior sweeping strikes", "cleave the next attacks", 12292);
            pick.Enemy(inMelee, 46.5f, "warrior spearing strike", "free strike that builds rage", 1310222);
            bool const needsWounds = ForeverIsPlayer(enemy) && ForeverNeedsAura(enemy, 12294, self, 2000);
            pick.Enemy(inMelee, needsWounds ? 47.9f : 46.0f, "warrior mortal strike", "keep healing reduced", 12294);
        }

        // Rend for arms, and for everybody until the build's own strike comes at 40.
        bool const hasMainStrike = pick.Knows(12294) || pick.Knows(23881) || pick.Knows(23922);
        pick.Enemy(inMelee && !berserker && lasts && (!hasMainStrike || !(fury || protection)) && ForeverNeedsAura(enemy, 772, self), 47.0f,
            "warrior rend", "bleed the target", 772);
        pick.Enemy(inMelee && !protection && (!fury || !pick.Knows(23881)), 45.0f, "warrior slam", "heavy strike between swings",
            1240193, nullptr, ForeverIsPlayer(enemy) && (player->isMoving() || enemy->isMoving()) ? 0 : -1);
        pick.Enemy(inMelee && berserker, enemies >= 2 ? 46.8f : 45.5f, "warrior whirlwind", "strike everything around", 1680);
        pick.Self(!berserker && inMelee && (enemies >= 3 || (protection && !HasAuraFromSpellChain(enemy, 6343))), enemies >= 3 ? 46.8f : 46.9f,
            "warrior thunder clap", "damage and slow the attackers", 6343);

        // Heroic Strike and Cleave take the next swing: spend on them only what
        // the strikes above will not need.
        uint32 const spareRage = hasMainStrike ? 500 : 250;
        pick.Enemy(inMelee && enemies >= 2 && rage >= spareRage, 13.0f, "warrior cleave", "spend surplus rage on two enemies", 845);
        pick.Enemy(inMelee && rage >= (hasMainStrike ? 500u : 150u), 12.0f, "warrior heroic strike", "spend surplus rage on the next swing", 78);

        return pick.Pick();
    }

    SpellDecision SelectPaladinSpellForever(Player const* player, Unit const* target)
    {
        bool const hostile = HasHostileTarget(player, target);
        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const holy = tree == 0;
        bool const protection = tree == 1;
        bool const combat = player->IsInCombat();
        bool const inMelee = hostile && player->IsWithinMeleeRange(target);
        bool const shield = HasShieldEquipped(player);
        bool const forbearance = player->HasAura(25771);
        float const mana = player->GetPowerPct(POWER_MANA);
        uint32 const enemies = ForeverEnemyCount(player, 8.0f);
        ObjectGuid const self = player->GetGUID();
        bool const quickHealKnown = pick.Knows(19750);
        uint32 const quickHeal = quickHealKnown ? 19750 : 635; // Flash of Light 20, Holy Light 1
        char const* const quickHealName = quickHealKnown ? "paladin flash of light" : "paladin holy light";

        // Staying alive. The tank keeps its shield for places with no healer.
        bool const mayBubble = !forbearance && (!protection || !player->GetGroup() || player->InBattleground());
        pick.Self(player->HealthBelowPct(20) && mayBubble, 63.0f, "paladin divine shield", "immunity below 20 percent health", 642);
        pick.Self(player->HealthBelowPct(20) && mayBubble && !pick.Knows(642), 63.0f, "paladin divine protection", "immunity below 20 percent health", 498);
        pick.Self(player->HealthBelowPct(45) && combat && !forbearance, 62.8f, "paladin templar's bulwark", "absorb shield under pressure", 1311015);
        pick.Self(player->HealthBelowPct(15) && combat, 62.6f, "paladin lay on hands", "full heal at the last moment", 633);
        // Behind the bubble there is time for the long heal.
        pick.Self((player->HasAura(642) || HasAuraFromSpellChain(player, 498)) && player->HealthBelowPct(80), 62.4f,
            "paladin holy light", "heal behind the shield", 635);

        if (holy || tree == playerbot::Forever::NO_TREE || !hostile || (protection && player->InBattleground()))
        {
            float const range = GetConfiguredHealRange();
            Unit const* dying = combat ? SelectFriendlyHealthTarget(player, range, 15.0f) : nullptr;
            Unit const* critical = SelectFriendlyHealthTarget(player, range, 45.0f);
            Unit const* wounded = SelectFriendlyHealthTarget(player, range, 70.0f);
            Unit const* hurt = SelectFriendlyHealthTarget(player, range, 85.0f);
            Unit const* shockable = pick.Ready(1311606) ? SelectFriendlyHealthTarget(player, 20.0f, 70.0f) : nullptr;

            pick.Ally(dying, 62.0f, "paladin lay on hands", "full heal on a dying ally", 633);
            pick.Self(combat && critical && !player->HasAura(20216), 58.5f, "paladin divine favor", "make the next heal critical", 20216);
            // The three Vigil auras are separate from the cast ranks. Finish
            // the combination on the marked ally even if triage has shifted.
            auto hasVigil = [self](Unit const* unit)
            {
                return unit->HasAura(1310909, self) || unit->HasAura(1311593, self) || unit->HasAura(1311597, self);
            };
            Unit const* vigil = shockable && hasVigil(shockable) ? shockable : nullptr;
            if (!vigil && combat && pick.Knows(1310911) && pick.Ready(1311606))
                ForeverVisitGroup(player, 20.0f, [&](Player const* member)
                {
                    if (!vigil && hasVigil(member) && player->IsWithinLOSInMap(member))
                        vigil = member;
                });
            pick.Ally(combat ? shockable : nullptr, shockable && shockable->HealthBelowPct(35) ? 58.2f : 57.0f,
                "paladin holy shock", "instant heal", 1311606);
            pick.Ally(vigil, 58.0f, "paladin holy shock", "set off light's vigil for the party", 1311606);
            pick.Ally(combat && !vigil && shockable && !shockable->HealthBelowPct(35) ? shockable : nullptr,
                57.5f, "paladin light's vigil", "prepare the party heal", 1310911);
            pick.Self(combat && critical && CountNearbyEnemies(player, 30.0f) >= 1, 56.5f, "paladin voice of truth", "heal without being interrupted", 1310897);
            pick.Ally(critical && player->HasAura(437063) ? critical : nullptr, 56.2f, "paladin holy light", "fast big heal after infusion of light", 635, 1500);
            pick.Ally(critical, 56.0f, quickHealName, "heal an ally in danger", quickHeal);
            // Nobody in danger: the big heal is the cheaper one for its size.
            pick.Ally(wounded && mana > 30.0f && !ForeverUnderMeleePressure(player) ? wounded : nullptr, 50.0f, "paladin holy light", "large heal", 635);
            pick.Ally(hurt, 48.0f, quickHealName, "keep injured allies up", quickHeal);

            // Oath of Light: one ally at a time, the sturdiest in the group.
            if (holy && pick.Ready(1328548))
            {
                Unit const* sworn = nullptr;
                Unit const* sturdiest = player;
                ForeverVisitGroup(player, 40.0f, [&](Player const* member)
                {
                    if (member->HasAura(1328548, self))
                        sworn = member;
                    if (member->GetMaxHealth() > sturdiest->GetMaxHealth())
                        sturdiest = member;
                });
                pick.Ally(sworn ? nullptr : sturdiest, 47.5f, "paladin oath of light", "swear to the ally who takes the hits", 1328548);
            }
        }
        else
        {
            // Retribution and a tanking protection paladin: only in need.
            bool const canStandAndCast = !ForeverUnderMeleePressure(player);
            pick.Self(player->HealthBelowPct(canStandAndCast ? 60 : 30), 58.5f, quickHealName, "self-heal", quickHeal);
            Unit const* dyingAlly = player->InBattleground() && mana > 40.0f ? SelectFriendlyHealthTarget(player, 30.0f, 30.0f) : nullptr;
            pick.Ally(dyingAlly && dyingAlly != player ? dyingAlly : nullptr, 53.8f, quickHealName, "save a dying ally", quickHeal);
        }

        // Helping others.
        uint32 const cleanse = pick.Knows(4987) ? 4987 : 1152; // Cleanse 42, Purify 8
        if (pick.Ready(cleanse) && mana > 20.0f)
        {
            Unit const* cleanseTarget = SelectFriendlyDispelTarget(player, DISPEL_POISON, 30.0f);
            if (!cleanseTarget)
                cleanseTarget = SelectFriendlyDispelTarget(player, DISPEL_DISEASE, 30.0f);
            if (!cleanseTarget && cleanse == 4987)
                cleanseTarget = SelectFriendlyDispelTarget(player, DISPEL_MAGIC, 30.0f);
            pick.Ally(cleanseTarget, 55.0f, cleanse == 4987 ? "paladin cleanse" : "paladin purify", "clean an ally", cleanse);
        }
        if (pick.Ready(1044))
            pick.Ally(SelectFriendlySnaredTarget(player, 30.0f), 54.0f, "paladin blessing of freedom", "free a snared or rooted ally", 1044);
        if (pick.Ready(1022))
        {
            Unit const* protectionTarget = SelectFriendlyMeleePressureTarget(player, 30.0f, 40.0f);
            bool const allowed = protectionTarget && protectionTarget != player && !protectionTarget->HasAura(25771) &&
                !IsMeleeClass(protectionTarget) && !playerbot::PvpCore::IsBattlegroundFlagCarrier(protectionTarget->ToPlayer());
            pick.Ally(allowed ? protectionTarget : nullptr, 53.5f, "paladin blessing of protection", "stop melee attacks on a low ally", 1022);
        }
        if (player->GetGroup() && player->GetHealthPct() > 60.0f && !HasAuraFromSpellChain(player, 6940) &&
            !playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, kPlayerbotHandOfSacrificeCooldownToken) && pick.Ready(6940))
        {
            Unit const* sacrificeTarget = SelectFriendlyHealthTarget(player, 30.0f, 60.0f);
            bool const allowed = combat && sacrificeTarget && sacrificeTarget != player && !HasAuraFromSpellChain(sacrificeTarget, 6940) &&
                !HasAuraFromSpellChain(sacrificeTarget, 1022) && !HasAuraFromSpellChain(sacrificeTarget, 1044);
            pick.Ally(allowed ? sacrificeTarget : nullptr, 53.0f, "paladin blessing of sacrifice", "share an ally's damage", 6940);
        }

        // The fight itself.
        if (hostile)
        {
            Unit const* castingTarget = SelectEnemyCastingTarget(player, 10.0f, target);
            Unit const* distantCaster = pick.Ready(20066) ? SelectEnemyCastingTarget(player, 20.0f, target) : nullptr;
            pick.Enemy(castingTarget, 55.5f, "paladin hammer of justice", "stun a nearby caster", 853, castingTarget);
            pick.Enemy(ForeverIsPlayer(target) && target->HealthBelowPct(50) && !holy, 55.2f, "paladin hammer of justice", "stun the kill target", 853);
            pick.Enemy(distantCaster && distantCaster != target, 52.5f, "paladin repentance", "stop another caster", 20066, distantCaster);

            // Judgement leaves the seal on. Unsealed Wrath replays up to
            // three stored swings only after a hit with a different seal.
            uint32 seal = 20154; // Righteousness 1
            if (protection && shield && pick.Knows(1311649))
                seal = 1311649;  // Fury 10
            else if (holy && pick.Knows(20166))
                seal = 20166;    // Wisdom
            else if (!holy && !protection && pick.Knows(20375))
            {
                seal = 20375;
                if (player->HasAura(1310735) && pick.Knows(20154) && mana > 20.0f)
                {
                    // Stay switched until the swing actually consumes the echo.
                    uint32 const command = ForeverAuraStacks(player, 1311703);
                    uint32 const righteousness = ForeverAuraStacks(player, 1311704);
                    if (command >= 3 || (righteousness && righteousness < 3))
                        seal = 20154;
                }
            }
            pick.Self(!HasAuraFromSpellChain(player, seal), holy ? 46.8f : 57.0f,
                seal == 1311649 ? "paladin seal of fury" : (seal == 20166 ? "paladin seal of wisdom" : (seal == 20375 ? "paladin seal of command" : "paladin seal of righteousness")),
                "keep the seal up", seal);

            bool const breakable = HasBreakableCrowdControl(player, target);
            float const strikes = holy ? 10.0f : 0.0f; // a healer strikes only when nobody needs it
            pick.Enemy(!breakable && target->HealthBelowPct(20), 54.5f - strikes, "paladin hammer of wrath", "finish a wounded enemy", 24275);
            pick.Enemy(!breakable, 52.4f - strikes, "paladin judgement", "release the seal", 20271);
            pick.Enemy(!breakable && !pick.Ready(20271), 52.3f - strikes, "paladin swift judgement", "a second judgement", 1310994);
            pick.Enemy(!breakable, 51.0f - strikes, "paladin exorcism", "holy damage at range", 879);

            if (protection)
            {
                pick.Self(!HasAuraFromSpellChain(player, 25780), 57.5f, "paladin righteous fury", "hold attackers as the tank", 25780);
                pick.Self(shield && inMelee && !HasAuraFromSpellChain(player, 20925), 52.2f, "paladin holy shield", "block and strike back", 20925);
            }
            // The hammer and Holy Strike share their cooldown.
            // Shieldsworn grants spell block through Holy Strike. Hammer
            // shares its cooldown and cannot activate that effect.
            bool const shieldsworn = shield && player->HasAura(1328544) && pick.Knows(679);
            bool const hammer = pick.Knows(407632) && (shieldsworn ? enemies >= 3 && player->HasAura(1328551) :
                (protection || enemies >= 2));
            pick.Enemy(!breakable && hammer, 51.8f - strikes, "paladin hammer of the righteous", "strike the target and those around it", 407632);
            pick.Enemy(!breakable && !hammer, 51.8f - strikes, "paladin holy strike", "main strike", 679);
            pick.Self(!holy && mana > (enemies >= 2 ? 25.0f : 60.0f) && (enemies >= 2 || (protection && inMelee)), 51.5f,
                "paladin consecration", "burn the ground under the attackers", 26573);
            pick.Enemy(holy && !breakable && mana > 60.0f && player->IsWithinDistInMap(target, 20.0f), 40.5f, "paladin holy shock", "damage with nobody to heal", 1311606);
        }

        uint32 aura = holy ? 19746 : (protection || tree == playerbot::Forever::NO_TREE ? 465 : 7294); // Concentration, Devotion, Retribution
        if (!pick.Knows(aura))
            aura = 465;
        pick.Self(!HasAuraFromSpellChain(player, aura) && !(aura == 19746 && player->HasAura(kForeverConcentrationAuraHelper)), 20.0f,
            aura == 19746 ? "paladin concentration aura" : (aura == 465 ? "paladin devotion aura" : "paladin retribution aura"), "maintain an aura", aura);

        return pick.Pick();
    }

    SpellDecision SelectHunterSpellForever(Player const* player, Unit const* target, bool inMelee)
    {
        if (!HasHostileTarget(player, target))
            return {};

        UpdateHunterCombatMode(player, target);

        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const survival = tree == 2;
        ObjectGuid const self = player->GetGUID();
        float const mana = player->GetPowerPct(POWER_MANA);
        bool const lasts = ForeverLastsAWhile(player, target);

        HunterPetDecisionState const petState = GetHunterPetDecisionState(player);
        bool const deadPet = petState.hasDeadPet || petState.shouldRevivePet;
        Pet const* pet = player->GetPet();
        bool const petFights = pet && pet->IsAlive() && pet->GetVictim();

        Unit const* onTop = SelectNearbyEnemyTarget(player, target, 5.0f);
        if (!HasHostileTarget(player, onTop))
            onTop = nullptr;
        Unit const* meleeTarget = player->IsWithinMeleeRange(target) ? target :
            (onTop && player->IsWithinMeleeRange(onTop) ? onTop : nullptr);
        if (meleeTarget && HasBreakableCrowdControl(player, meleeTarget))
            meleeTarget = nullptr;
        // Between melee reach and 8 yards neither kind of attack works; the
        // movement layer steps back.
        bool const deadZone = SelectHunterDeadZoneEnemy(player, target) != nullptr;
        bool const breakable = HasBreakableCrowdControl(player, target);
        bool const canShoot = !deadZone && !breakable && !inMelee;
        bool const freeCast = canShoot && IsHunterInRangedMode(player) && !player->IsWithinDistInMap(target, GetConfiguredCloseRange()) &&
            !ForeverUnderMeleePressure(player);
        bool const targetHeld = target->HasAuraType(SPELL_AURA_MOD_DECREASE_SPEED) ||
            target->HasAuraWithMechanic((1 << MECHANIC_ROOT) | (1 << MECHANIC_STUN));

        // Feign death to lay a trap: only against a player, a creature would walk home.
        Unit const* trapTarget = SelectNearbyEnemyTarget(player, onTop ? onTop : target, 8.0f);
        bool const trapFor = ForeverIsPlayer(trapTarget) && HasHostileTarget(player, trapTarget);
        uint32 trap = trapTarget && HasDotAura(trapTarget) ? 13809 : 1499; // Frost Trap for a bleeding enemy, else Freezing
        if (!pick.Knows(trap))
            trap = trap == 1499 ? 13809 : 1499;
        pick.Self(trapFor && player->IsInCombat() && !HasAuraFromSpellChain(player, 5384) && pick.Ready(trap), 36.0f,
            "hunter feign death", "drop combat to lay a trap", 5384);
        pick.Self(trapFor && !player->IsInCombat(), 35.75f, trap == 1499 ? "hunter freezing trap" : "hunter frost trap", "trap after feigning", trap);

        pick.Self(player->HealthBelowPct(35) && ForeverUnderMeleePressure(player), 35.0f, "hunter deterrence", "dodge and parry under melee pressure", 19263);
        bool const petAttacking = petFights && !HasBreakableCrowdControl(player, pet->GetVictim());
        pick.Pet(tree == 0 && petAttacking && ForeverLastsAWhile(player, pet->GetVictim()), 34.8f, "hunter bestial wrath", "enrage the pet", 19574);

        // Melee strikes.
        pick.Enemy(meleeTarget, 34.5f, "hunter counterattack", "root after a parry", 19306, meleeTarget);
        pick.Enemy(meleeTarget, survival && player->HasAura(1310726) ? 34.7f : 34.0f,
            "hunter mongoose bite", "use a dodge or expose prey opening", 1495, meleeTarget);
        pick.Enemy(meleeTarget, 27.0f, "hunter strider kick", "kick and move faster", 1317257, meleeTarget);
        pick.Enemy(meleeTarget && ForeverLastsAWhile(player, meleeTarget) && ForeverNeedsAura(meleeTarget, 24118, self), survival ? 26.5f : 20.4f,
            "hunter lacerate", "bleed in melee", 24118, meleeTarget);
        pick.Enemy(meleeTarget && !HasAuraFromSpellChain(meleeTarget, 2974) && (ForeverIsPlayer(meleeTarget) || meleeTarget->GetVictim() == player), 21.0f,
            "hunter wing clip", "slow an enemy in melee", 2974, meleeTarget);
        pick.Enemy(meleeTarget, 20.5f, "hunter raptor strike", "melee attack", 2973, meleeTarget);

        // Aspects: Viper once mana runs dry, until half is back.
        bool const viper = pick.Knows(415423) && (mana < 15.0f || (HasAuraFromSpellChain(player, 415423) && mana < 50.0f));
        uint32 const aspect = viper ? 415423 : (pick.Knows(469145) ? 469145 : (pick.Knows(13165) ? 13165 : 409580));
        pick.Self(!HasAuraFromSpellChain(player, aspect), 29.0f, viper ? "hunter aspect of the viper" :
            (aspect == 469145 ? "hunter aspect of the falcon" : (aspect == 13165 ? "hunter aspect of the hawk" : "hunter heart of the lion")),
            viper ? "recover mana" : "maintain an aspect", aspect);
        pick.Enemy(!breakable && (survival || lasts || target->GetClass() == CLASS_ROGUE) && !HasAuraFromSpellChain(target, 1130),
            survival ? 30.0f : 28.8f, "hunter mark", "mark the kill target for expose prey", 1130);
        pick.Pet(petAttacking && !pet->GetVictim()->HasAuraWithMechanic(1 << MECHANIC_STUN),
            28.5f, "hunter intimidation", "stun through the pet", 19577);
        pick.Self(!HasAuraFromSpellChain(player, 1299346), 27.5f, "hunter trueshot aura", "maintain the aura", 1299346);

        pick.Self(!petState.hasLivingPet && !deadPet && petState.canCallPet &&
            !playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, kHunterCallPetSpellId), 26.0f,
            "hunter call pet", "bring the pet out", kHunterCallPetSpellId);
        pick.Self(deadPet && !ForeverUnderMeleePressure(player) && !playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, kHunterRevivePetSpellId), 25.0f,
            "hunter revive pet", "revive the pet", kHunterRevivePetSpellId);

        // Control.
        Unit const* caster = pick.Ready(19503) ? SelectEnemyCastingTarget(player, 15.0f, target) : nullptr;
        pick.Enemy(caster && !HasBreakableCrowdControl(player, caster), 24.0f, "hunter scatter shot", "interrupt a nearby caster", 19503, caster);
        pick.Enemy(onTop && ForeverIsPlayer(onTop) && !HasBreakableCrowdControl(player, onTop), 23.0f, "hunter scatter shot", "peel a player in melee", 19503, onTop);
        pick.Enemy(canShoot && !targetHeld && (ForeverIsPlayer(target) || target->GetVictim() == player), 20.0f,
            "hunter concussive shot", "slow the target", 5116);

        // Shots.
        pick.Enemy(freeCast && ForeverGroundCluster(player, target, 1510, 5), 22.0f, "hunter volley", "fire on a large group", 1510);
        pick.Self(freeCast && lasts, 19.9f, "hunter rapid fire", "shoot faster while free to", 3045);
        bool const stung = HasHunterDamagingStingFromCaster(target, self);
        pick.Enemy(canShoot && !stung && lasts && ForeverIsPlayer(target) && target->GetPowerType() == POWER_MANA && target->GetPowerPct(POWER_MANA) > 20.0f, 19.8f,
            "hunter viper sting", "drain a caster's mana", 3034);
        pick.Enemy(canShoot && !stung && lasts, 19.75f, "hunter serpent sting", "damage over time", 1978);
        pick.Enemy(canShoot && lasts && ForeverNeedsAura(target, 3674, self), 19.6f, "hunter black arrow", "slow and damage over time", 3674);
        // Four seconds is too long to plant while an unimpeded player
        // closes the gap. Aimed Shot and the instant shots stay available.
        pick.Enemy(freeCast && lasts && (!ForeverIsPlayer(target) || targetHeld || !target->isMoving()),
            18.5f, "hunter sniper shot", "long shot on a held or stationary target", 1310687);
        // Aimed Shot and Multi-Shot share a cooldown: aim when free to, else fire at once.
        // Spell::SearchChainTargets gives Multi-Shot a 7.5 yard jump.
        pick.Enemy(freeCast && ForeverEnemyCountAtTarget(player, target, 7.5f) < 3, 18.0f, "hunter aimed shot", "aim at an isolated target", 19434);
        pick.Enemy(canShoot, 17.8f, "hunter multi-shot", "instant shot at several enemies", 2643);
        // Summon Hawk and Arcane Shot share a cooldown as well.
        pick.Enemy(canShoot, 17.6f, "hunter summon hawk", "send a hawk", 1293241);
        pick.Enemy(canShoot && !pick.Knows(1293241) && mana > 20.0f, 17.5f, "hunter arcane shot", "instant shot", 3044);

        return pick.Pick();
    }

    SpellDecision SelectRogueSpellForever(Player const* player, Unit const* target)
    {
        if (!HasHostileTarget(player, target))
            return {};

        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const combatRogue = tree == 1;
        ObjectGuid const self = player->GetGUID();
        uint8 const combo = player->GetComboPoints(target->GetGUID());
        uint32 const energy = player->GetPower(POWER_ENERGY);
        bool const inMelee = player->IsWithinMeleeRange(target);
        bool const isPlayer = ForeverIsPlayer(target);
        bool const lasts = ForeverLastsAWhile(player, target);
        bool const dagger = ForeverHoldsDagger(player, BASE_ATTACK);
        bool const offHand = player->GetWeaponForAttack(OFF_ATTACK, true) != nullptr;
        uint32 const enemies = ForeverEnemyCount(player, 8.0f);

        Unit const* castingTarget = pick.Ready(1766) ? SelectEnemyCastingTarget(player, 5.0f, target) : nullptr;
        Unit const* blindTarget = pick.Ready(2094) ? SelectRogueBlindTarget(player, target, 10.0f) : nullptr;

        // Stealth and the opener. No range gate on the opener: out of reach it is
        // the pick that walks the rogue in.
        uint32 const opener = SelectRogueStealthOpenerSpellId(player);
        bool const holdForOpener = player->HasStealthAura() && opener != 0;
        pick.Self(!player->IsInCombat() && !HasAuraFromSpellChain(player, 1784), 50.0f, "rogue stealth", "stealth before the fight", 1784);
        pick.Enemy(holdForOpener && combo <= 3 && player->IsWithinDistInMap(target, 20.0f), 49.5f, "rogue premeditation", "combo points before the opener", 14183);
        pick.Enemy(holdForOpener, 49.0f, opener == 8676 ? "rogue ambush" : (opener == 703 ? "rogue garrote" : "rogue cheap shot"), "stealth opener", opener);

        // Control and survival.
        pick.Enemy(castingTarget, 48.0f, "rogue kick", "interrupt a cast", 1766, castingTarget);
        pick.Self(player->HealthBelowPct(45) && ForeverUnderMeleePressure(player), 47.0f, "rogue evasion", "dodge under melee pressure", 5277);
        pick.Self(player->HealthBelowPct(20) && player->IsInCombat() && CountNearbyEnemies(player, 20.0f) >= 1, 46.9f, "rogue vanish", "get away from players at low health", 1856);
        pick.Self(player->HealthBelowPct(50) && player->IsInCombat() && !pick.Ready(5277) && !pick.Ready(1856), 46.8f,
            "rogue preparation", "bring evasion and vanish back", 14185);
        pick.Self((isPlayer || IsRootedOrSnared(player)) && !inMelee && player->IsWithinDistInMap(target, 30.0f) && !player->IsWithinDistInMap(target, 8.0f), 46.0f,
            "rogue sprint", "catch the target", 2983);
        pick.Enemy(blindTarget, 45.0f, "rogue blind", "take a second enemy out", 2094, blindTarget);

        // Cooldowns.
        pick.Self(inMelee && lasts && energy < 60, 45.7f, "rogue adrenaline rush", "burst in melee", 13750);
        pick.Self(inMelee && (enemies >= 2 || (isPlayer && lasts)), 45.6f, "rogue blade flurry", "attack faster and cleave", 13877);
        // Kidney Shot, Slice and Dice and Rupture spend the points without
        // using Cold Blood. Pair it with Eviscerate before another builder.
        bool const burst = inMelee && combo >= 4 && pick.Ready(2098) && CanAffordSpellPowerCost(player, 2098);
        bool const coldBlood = player->HasAura(14177);
        pick.Self(burst && !coldBlood && (combo == 5 || target->HealthBelowPct(35)), 44.9f,
            "rogue cold blood", "guarantee a critical eviscerate", 14177);
        pick.Enemy(burst && coldBlood, 44.85f, "rogue eviscerate", "spend cold blood on the finisher", 2098);

        // Finishers.
        pick.Enemy(inMelee, 44.8f, "rogue riposte", "strike and disarm after a parry", 14251);
        pick.Enemy(isPlayer && combo >= 4 && inMelee && !target->HasAuraWithMechanic(1 << MECHANIC_STUN), 44.0f, "rogue kidney shot", "stun a player", 408);
        bool const marked = HasAuraFromSpellChain(target, 1316709, self);
        pick.Enemy(combo >= 4 && lasts && !marked, 43.7f, "rogue death mark", "store the damage of the next strikes", 1316709);
        pick.Enemy(combo >= 2 && lasts && inMelee && ForeverNeedsAura(player, 5171, ObjectGuid::Empty, 2000), 43.5f,
            "rogue slice and dice", "keep attacking faster", 5171);
        pick.Enemy(!combatRogue && combo >= (marked ? 2 : 4) && lasts && ForeverNeedsAura(target, 1943, self, 2000),
            marked ? 43.8f : 43.3f, "rogue rupture", "bleeds count twice toward death mark", 1943);
        pick.Enemy(combo >= 5, 43.0f, "rogue eviscerate", "combo finisher", 2098);
        pick.Enemy(combo >= 3 && target->HealthBelowPct(35), 42.9f, "rogue eviscerate", "finish a wounded target", 2098);

        // Ghostly Strike grants seven seconds for a damaging opener without
        // stealth. It does not enable Cheap Shot or Premeditation. Let the
        // ordinary position, weapon and energy checks choose between the two.
        bool const ghostly = !holdForOpener && inMelee && combo < 5 && player->HasAura(1329326) &&
            !HasBreakableCrowdControl(player, target);
        bool const ambush = ghostly && dagger && pick.Ready(8676);
        bool const garrote = ghostly && pick.Ready(703) && ForeverNeedsAura(target, 703, self);
        pick.Enemy(ambush, 42.8f, "rogue ambush", "use ghostly strike with a dagger", 8676);
        pick.Enemy(garrote, 42.7f, "rogue garrote", "bleed from ghostly strike", 703);

        // Shank can still supply energy while waiting for an opener.
        pick.Enemy(inMelee && offHand && (energy < 75 || (pick.Knows(1329328) && !player->HasAura(1310703))), 42.5f, "rogue shank", "off-hand strike that restores energy", 1329283);
        pick.Enemy(inMelee && target->GetVictim() == player, 21.5f, "rogue ghostly strike", "strike and dodge", 14278);
        pick.Enemy(dagger && ForeverHoldsDagger(player, OFF_ATTACK), 21.0f, "rogue mutilate", "strike with both daggers", 399956);

        bool const behind = !target->HasInArc(static_cast<float>(M_PI), player);
        bool const betterBuilder = pick.Knows(399956) || pick.Knows(16511);
        // Sinister Strike is cheaper and would take the energy the two-dagger
        // builders are waiting for.
        bool const bothDaggers = dagger && ForeverHoldsDagger(player, OFF_ATTACK) && pick.Knows(399956);
        bool const savesForBackstab = dagger && !betterBuilder && behind && pick.Knows(53);
        // From the front, walk for the back (ShouldHoldFrontalBuilderForFlank).
        bool const flank = !ambush && !garrote && dagger && !betterBuilder && !holdForOpener &&
            ShouldHoldFrontalBuilderForFlank(player, target, pick.Ready(53));
        pick.Enemy(true, 20.6f, "rogue hemorrhage", "subtlety builder", 16511);
        pick.Enemy(dagger && ((behind && inMelee) || flank), 20.5f, "rogue backstab", flank ? "walk behind the target" : "strike from behind", 53);
        pick.Enemy(true, 20.0f, "rogue sinister strike", "builder every rogue has", 1752);

        // Avoid spending 35 energy on Hemorrhage before reaching the 50/60
        // needed for the proc. From the front use the existing bounded flank
        // attempt, then resume normal builders if the enemy keeps turning.
        if ((ambush || garrote) && (behind || ShouldHoldFrontalBuilderForFlank(player, target, true)))
            pick.Drop([](uint32 id) { return id == 1752 || id == 16511 || id == 53 || id == 399956; });
        else if (inMelee && (flank || bothDaggers || savesForBackstab))
            pick.Drop([](uint32 spellId) { return spellId == 1752; });
        // Every other strike breaks stealth, so while the opener is on offer
        // nothing else is.
        if (holdForOpener)
            pick.Drop([opener](uint32 spellId) { return spellId != opener && spellId != 2983 && spellId != 14183; });

        return pick.Pick();
    }

    SpellDecision SelectPriestSpellForever(Player const* player, Unit const* target, Unit const* allyTarget)
    {
        float const healRange = GetConfiguredHealRange();
        if (IsPriestInSpiritOfRedemption(player))
        {
            uint32 const freeHeal = playerbot::Forever::KnownRank(player, 2061) ? 2061 : 2054;
            if (Unit const* healTarget = SelectFriendlyLowestHealthTarget(player, healRange, 99.0f, 0, false))
                return { "priest flash heal", "heal the lowest ally during spirit of redemption", freeHeal, ForeverTargetMode::Ally, healTarget->GetGUID() };
            return {};
        }

        bool const hostile = HasHostileTarget(player, target);
        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const shadow = tree == 2;
        bool const combat = player->IsInCombat();
        bool const pressured = ForeverUnderMeleePressure(player);
        float const mana = player->GetPowerPct(POWER_MANA);
        ObjectGuid const self = player->GetGUID();

        SpellHistory const* history = player->GetSpellHistory();
        bool const shadowLocked = history->IsSchoolLocked(SPELL_SCHOOL_MASK_SHADOW);
        bool const holyLocked = history->IsSchoolLocked(SPELL_SCHOOL_MASK_HOLY);
        // Locked out of shadow spells, a shadow priest leaves the form and heals.
        bool const shadowHeals = shadow && shadowLocked;
        if (shadowHeals && player->HasAura(15473))
            const_cast<Player*>(player)->RemoveAurasDueToSpell(15473);
        bool const healer = !shadow || shadowHeals;

        // Racials.
        pick.Self(player->HealthBelowPct(35), 61.0f, "priest desperate prayer", "emergency self-heal", 13908);
        if (pick.Ready(1277370))
        {
            Unit const* graceTarget = SelectFriendlyLowestHealthTarget(player, healRange, 35.0f, 0, false);
            pick.Ally(graceTarget, 61.0f, "priest divine grace", "instant heal on a low ally", 1277370);
        }
        pick.Self(pressured && player->HealthBelowPct(60), 46.6f, "priest elune's grace", "make melee attacks miss", 2651);
        pick.Self(CountNearbyEnemies(player, 10.0f) >= 2, 41.0f, "priest confounding flash", "confuse the enemies around", 1277455);
        pick.Self(mana < 40.0f && player->GetHealthPct() > 70.0f && !pressured, 38.0f, "priest dark sacrifice", "turn health into mana", 1277324);
        pick.Self(hostile && ForeverIsPlayer(target) && IsCasterClass(target) && target->GetVictim() == player, 37.5f, "priest feedback", "burn an attacking caster's mana", 13896);
        pick.Self(!HasAuraFromSpellChain(player, 18137) && mana > 40.0f, 13.0f, "priest shadowguard", "shadow damage to attackers", 18137);
        pick.Self(!HasAuraFromSpellChain(player, 2652) && mana > 40.0f, 13.0f, "priest touch of weakness", "weaken the next attacker", 2652);

        if (healer)
        {
            Unit const* dying = SelectFriendlyHealthTarget(player, healRange, 35.0f);
            Unit const* critical = SelectFriendlyHealthTarget(player, healRange, 55.0f);
            Unit const* wounded = SelectFriendlyHealthTarget(player, healRange, 75.0f);
            Unit const* hurt = SelectFriendlyHealthTarget(player, healRange, 88.0f);
            Unit const* shieldTarget = pick.Ready(17) ?
                SelectFriendlyHealthTarget(player, healRange, tree == 0 && combat ? 75.0f : 50.0f, kPriestWeakenedSoulSpellId) : nullptr;
            if (!shieldTarget && combat && pressured && pick.Ready(17) && !player->HasAura(kPriestWeakenedSoulSpellId))
                shieldTarget = player;

            // Flash Heal 20, Heal 16, Lesser Heal 1; Greater Heal 40.
            uint32 const quickHeal = pick.Knows(2061) ? 2061 : (pick.Knows(2054) ? 2054 : 2050);
            char const* const quickName = quickHeal == 2061 ? "priest flash heal" : (quickHeal == 2054 ? "priest heal" : "priest lesser heal");
            uint32 const bigHeal = pick.Knows(2060) ? 2060 : (pick.Knows(2054) ? 2054 : 2050);
            char const* const bigName = bigHeal == 2060 ? "priest greater heal" : (bigHeal == 2054 ? "priest heal" : "priest lesser heal");

            pick.Ally(combat ? dying : nullptr, 50.5f, "priest contingency plan", "ward an ally close to death", 1277462);
            // Shield first so it doesn't take Inner Focus away from a heal
            // that can critically strike.
            bool const focused = player->HasAura(14751);
            pick.Ally(shieldTarget && !HasAuraFromSpellChain(shieldTarget, 17) ? shieldTarget : nullptr, 49.5f, "priest power word shield", "absorb damage on an ally", 17);
            pick.Self(combat && critical && !focused, 49.4f, "priest inner focus", "free, stronger next heal", 14751);
            pick.Ally(focused ? critical : nullptr, 49.6f, quickName, "spend inner focus on a direct heal", quickHeal);
            pick.Ally(critical && critical != player && player->HealthBelowPct(60) && pick.Knows(1328569) ? critical : nullptr,
                49.1f, "priest flash heal", "heal both targets with holy binding", 2061);
            pick.Ally(wounded, 49.0f, "priest penance", "fast heal", 402174);
            pick.Ally(dying, 48.9f, quickName, "stabilize before group healing", quickHeal);
            pick.Self(healer && ForeverHurtGroupMembers(player, 30.0f, 70.0f) >= 3 && !pressured, 48.5f, "priest prayer of healing", "heal the whole group", 596);
            pick.Self(combat && tree == 1 && CountNearbyFriendlyPlayers(player, 10.0f, false, false) >= 2, 48.2f, "priest lightwell", "place a lightwell for the group", 724);
            pick.Ally(combat ? hurt : nullptr, 48.0f, "priest prayer of mending", "heal that jumps on damage", 401859);
            pick.Ally(critical, 47.0f, quickName, "quick heal on an ally in danger", quickHeal);
            pick.Ally(wounded && pressured ? wounded : nullptr, 46.4f, quickName, "quick heal under pressure", quickHeal);
            pick.Ally(wounded, 46.2f, bigName, "efficient heal", bigHeal);
            pick.Ally(hurt && !HasAuraFromSpellChain(hurt, 139, self) ? hurt : nullptr, 45.8f, "priest renew", "heal over time", 139);
            if (combat && pick.Ready(10060) && !player->HasAura(10060))
                pick.Ally(SelectFriendlyCasterTarget(player, 30.0f, 100.0f), wounded ? 48.8f : 30.0f, "priest power infusion", "boost a caster and itself", 10060);
            pick.Self(!shadow && ForeverEnemyCount(player, 9.0f) >= 3 && mana > 40.0f, 20.0f, "priest holy nova", "damage around and heal the group", 15237);
        }

        if (pick.Ready(527))
        {
            pick.Ally(SelectFriendlyDispelTarget(player, DISPEL_MAGIC, 30.0f), healer ? 46.0f : 26.0f, "priest dispel magic", "take a magic effect off an ally", 527);
            Unit const* buffed = hostile && !playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, kPlayerbotDispelCooldownToken) ?
                SelectEnemyDispelTarget(player, DISPEL_MAGIC, target, 30.0f) : nullptr;
            pick.Enemy(buffed && ForeverIsPlayer(buffed), healer ? 44.0f : 25.0f, "priest dispel magic", "strip an enemy's buff", 527, buffed);
        }
        uint32 const cure = pick.Knows(552) ? 552 : 528; // Abolish Disease 32, Cure Disease 14
        if (healer && pick.Ready(cure))
        {
            Unit const* diseased = SelectFriendlyDispelTarget(player, DISPEL_DISEASE, 30.0f);
            pick.Ally(diseased && !HasAuraFromSpellChain(diseased, 552) ? diseased : nullptr, 45.0f,
                cure == 552 ? "priest abolish disease" : "priest cure disease", "cure an ally", cure);
        }
        if (pick.Ready(6346) && (SelectEnemyClassTarget(player, CLASS_WARLOCK, 40.0f) || SelectEnemyClassTarget(player, CLASS_PRIEST, 40.0f) ||
            SelectEnemyClassTarget(player, CLASS_WARRIOR, 40.0f)))
            pick.Ally(SelectFriendlyMissingBuffTarget(player, 6346, 30.0f), 44.2f, "priest fear ward", "ward an ally against fear", 6346);

        // Getting attackers off.
        uint32 const enemies = ForeverEnemyCount(player, 8.0f);
        bool const alone = !player->GetGroup();
        pick.Self(CountNearbyEnemies(player, 8.0f) >= 2 || (alone && enemies >= 2 && player->HealthBelowPct(50)), 43.0f,
            "priest psychic scream", "fear the enemies around", 8122);
        pick.Self(hostile && !alone && !ForeverIsPlayer(target) && target->GetVictim() == player, 43.5f, "priest fade", "let the tank have the target", 586);

        if (hostile)
        {
            bool const breakable = HasBreakableCrowdControl(player, target);
            bool const lasts = ForeverLastsAWhile(player, target);
            bool const damage = !breakable;
            // A healer in a group keeps its mana for the group.
            bool const maySpend = shadow || alone || mana > 70.0f;

            pick.Self(shadow && !shadowHeals && !HasAuraFromSpellChain(player, 15473), 58.0f, "priest shadowform", "stay in shadowform", 15473);
            if (holyLocked && !shadow)
                pick.Enemy(damage, 57.0f, "priest mind blast", "shadow damage while holy is locked", 8092);
            Unit const* casting = pick.Ready(15487) ? SelectEnemyCastingTarget(player, 20.0f, target) : nullptr;
            pick.Enemy(casting, 42.0f, "priest silence", "silence a caster", 15487, casting);
            pick.Enemy(damage && target->HealthBelowPct(ForeverIsPlayer(target) ? 12 : 8), 41.5f, "priest shadow word death", "finish the target", 1309595);
            pick.Enemy(damage && mana < 50.0f && lasts, 40.0f, "priest shadowfiend", "recover mana", 401977);
            pick.Enemy(damage && ForeverIsPlayer(target) && !player->IsWithinMeleeRange(target), 39.0f, "priest chastise", "hold a player in place", 1277331);
            pick.Self(shadow && !shadowHeals && player->HealthBelowPct(70) && pressured &&
                !player->HasAura(kPriestWeakenedSoulSpellId) && !HasAuraFromSpellChain(player, 17), 37.0f, "priest power word shield", "absorb melee damage", 17);
            pick.Enemy(shadow && damage && lasts && ForeverNeedsAura(target, 15286, self), 24.0f, "priest vampiric embrace", "heal through shadow damage", 15286);
            pick.Enemy(maySpend && damage && lasts && ForeverNeedsAura(target, 589, self), 23.8f, "priest shadow word pain", "damage over time", 589);
            pick.Enemy(maySpend && damage && lasts && ForeverNeedsAura(target, 2944, self), 23.6f, "priest devouring plague", "damage over time that heals", 2944);
            pick.Enemy(maySpend && damage && lasts && ForeverIsPlayer(target) && !HasAuraFromSpellChain(target, 9035), 23.5f, "priest hex of weakness", "weaken the kill target", 9035);
            pick.Enemy(maySpend && damage, 23.0f, "priest starshards", "arcane damage over time", 10797);
            pick.Enemy(maySpend && damage && !shadow, 22.8f, "priest penance", "damage with nobody to heal", 402174);
            pick.Enemy(maySpend && damage, 22.5f, "priest mind blast", "burst on cooldown", 8092);
            if (!shadow && pick.Ready(8129) && ForeverIsPlayer(target))
                if (Unit const* burnTarget = SelectNearbyEnemyManaTarget(player, target, 30.0f, 25.0f))
                    pick.Enemy(mana > 30.0f && !pressured, 21.0f, "priest mana burn", "burn an enemy caster's mana", 8129, burnTarget);
            pick.Enemy(maySpend && damage && !shadow && !pressured && lasts && ForeverNeedsAura(target, 14914, self), 20.5f, "priest holy fire", "holy damage and a burn", 14914);
            pick.Wand(damage && IsLowOrOutOfManaForFallback(player), 18.5f);
            pick.Enemy(shadow && damage, 16.0f, "priest mind flay", "shadow filler", 15407);
            pick.Enemy(damage && !(shadow && pick.Knows(15407)) && mana > (alone ? 25.0f : 70.0f), 8.5f, "priest smite", "holy filler", 585);
            pick.Wand(damage, 8.0f);
            pick.Enemy(damage && !(shadow && pick.Knows(15407)), 7.5f, "priest smite", "filler without a wand", 585);
        }

        pick.Self(!HasAuraFromSpellChain(player, 588), combat ? 14.0f : 47.5f, "priest inner fire", "maintain inner fire", 588);
        return pick.Pick(allyTarget);
    }

    SpellDecision SelectShamanSpellForever(Player const* player, Unit const* target, Unit const* allyTarget)
    {
        bool const hostile = HasHostileTarget(player, target);
        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const enhancement = tree == 1;
        bool const restoration = tree == 2;
        bool const inMelee = hostile && player->IsWithinMeleeRange(target);
        bool const combat = player->IsInCombat();
        bool const pressured = ForeverUnderMeleePressure(player);
        float const mana = player->GetPowerPct(POWER_MANA);
        ObjectGuid const self = player->GetGUID();

        // Ghost Wolf carries the shaman to the target and nothing else can be
        // cast in it.
        bool const farTarget = hostile && !player->IsWithinDistInMap(target, enhancement ? 10.0f : 28.0f);
        if (HasAuraFromSpellChain(player, 2645) || HasAuraFromSpellChain(player, 1238640))
        {
            if (!farTarget)
                const_cast<Player*>(player)->RemoveAurasByType(SPELL_AURA_MOD_SHAPESHIFT);
            return {};
        }
        // Improved Ghost Wolf replaces the outdoors-only spell and removes
        // the cast time through a separate modifier at rank two.
        if (enhancement && hostile && !player->IsWithinDistInMap(target, 25.0f) && pick.Ready(2645))
            if (SpellInfo const* wolf = sSpellMgr->GetSpellInfo(playerbot::Forever::KnownRank(player, 2645)))
                pick.Self(!playerbot::Forever::EffectiveSpell(player, wolf)->HasAttribute(SPELL_ATTR0_OUTDOORS_ONLY) ||
                    IsEffectivelyOutdoors(player), 59.6f, "shaman ghost wolf", "run to a distant target", 2645, 0);

        // A restoration shaman outruns melee attackers.
        pick.Self(WantsDefensiveForm(player, DefensiveFormKind::Wolf), 59.3f, "shaman ghost wolf", "outrun melee attackers", 2645, 0);

        // Healing.
        float const healRange = GetConfiguredHealRange();
        bool const quickKnown = pick.Knows(8004); // Lesser Healing Wave 20
        uint32 const quickHeal = quickKnown ? 8004 : 331;
        char const* const quickName = quickKnown ? "shaman lesser healing wave" : "shaman healing wave";
        if (restoration || tree == playerbot::Forever::NO_TREE || !hostile)
        {
            Unit const* dying = SelectFriendlyHealthTarget(player, healRange, 35.0f);
            Unit const* critical = SelectFriendlyHealthTarget(player, healRange, 55.0f);
            Unit const* wounded = SelectFriendlyHealthTarget(player, healRange, 75.0f);
            Unit const* hurt = SelectFriendlyHealthTarget(player, healRange, 88.0f);
            pick.Self(combat && dying && !player->HasAura(16188), 59.5f, "shaman nature's swiftness", "prepare an instant heal", 16188);
            pick.Ally(dying && player->HasAura(16188) ? dying : nullptr, 59.4f, "shaman healing wave", "instant heal", 331, 0);
            // Riptide is periodic only. Stabilize a dying ally first, and
            // start Chain Heal on our Riptide target for the healing bonus.
            pick.Ally(dying, 59.0f, quickName, "stabilize a dying ally", quickHeal);
            bool const groupHeal = wounded && ForeverHurtGroupMembers(player, healRange, 85.0f) >= 2;
            Unit const* tide = groupHeal ? wounded : hurt;
            pick.Ally(tide && ForeverNeedsAura(tide, 408521, self) ? tide : nullptr, 58.8f, "shaman riptide", "prime chain heal", 408521);
            pick.Ally(groupHeal ? wounded : nullptr, 58.5f, "shaman chain heal", "heal several allies", 1064);
            pick.Ally(critical, 58.0f, quickName, "quick heal on an ally in danger", quickHeal);
            pick.Ally(wounded && pressured ? wounded : nullptr, 57.6f, quickName, "quick heal under pressure", quickHeal);
            pick.Ally(wounded, 57.4f, "shaman healing wave", "large heal", 331);
            pick.Ally(hurt && mana > 60.0f ? hurt : nullptr, 51.0f, quickName, "top an ally up", quickHeal);
        }
        else
        {
            bool const canStandAndCast = !pressured || !ForeverIsPlayer(target);
            pick.Self(player->HealthBelowPct(canStandAndCast ? 40 : 25), 58.2f, quickName, "self-heal", quickHeal);
        }

        // Purge, cures and interrupts.
        if (hostile)
        {
            Unit const* casting = pick.Ready(8042) ? SelectEnemyCastingTarget(player, 20.0f, target) : nullptr;
            pick.Enemy(casting, 60.0f, "shaman earth shock", "interrupt a cast", 8042, casting);
        }
        if (!playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, kPlayerbotDispelCooldownToken) || enhancement)
        {
            Unit const* purge = hostile && pick.Ready(370) ? SelectEnemyDispelTarget(player, DISPEL_MAGIC, target, 30.0f) : nullptr;
            pick.Enemy(purge && mana > 25.0f, ForeverIsPlayer(purge) ? 54.5f : 40.0f, "shaman purge", "strip a magic effect", 370, purge);
        }
        if (restoration)
        {
            if (pick.Ready(526))
                pick.Ally(SelectFriendlyDispelTarget(player, DISPEL_POISON, 30.0f), 53.2f, "shaman cure poison", "cure an ally", 526);
            if (pick.Ready(2870))
                pick.Ally(SelectFriendlyDispelTarget(player, DISPEL_DISEASE, 30.0f), 53.1f, "shaman cure disease", "cure an ally", 2870);
        }

        // Shields.
        uint32 const shield = !enhancement && pick.Knows(408510) ? 408510 : 324;
        pick.Self(!HasElementalShield(player) && !HasAuraFromSpellChain(player, 324) && !HasAuraFromSpellChain(player, 408510), combat ? 51.8f : 57.2f, shield == 408510 ? "shaman water shield" : "shaman lightning shield", "maintain a shield", shield);

        // Mana Tide replaces Mana Spring. Waiting for an empty water
        // slot can lock out the cooldown for the rest of the fight.
        pick.Self(combat && mana < 50.0f, 56.8f, "shaman mana tide totem", "restore mana", 16190);

        // Totems, once the fight has come to where the shaman stands.
        bool const totemTime = combat && hostile && player->IsWithinDistInMap(target, enhancement ? 8.0f : 30.0f);
        if (totemTime)
        {
            bool const against = CountNearbyEnemies(player, 40.0f) != 0; // players about
            bool const fears = against && (SelectEnemyClassTarget(player, CLASS_WARRIOR, 40.0f) || SelectEnemyClassTarget(player, CLASS_WARLOCK, 40.0f) ||
                SelectEnemyClassTarget(player, CLASS_PRIEST, 40.0f));
            bool const casters = against && SelectNearbyEnemyManaTarget(player, nullptr, 40.0f, 0.0f) != nullptr;
            bool const meleeGroup = enhancement || PartyBenefitsFromWindfuryTotem(player);
            uint32 const around = ForeverEnemyCount(player, 8.0f);
            bool const worthIt = mana > 35.0f && (ForeverLastsAWhile(player, target) || around >= 2);

            if (!HasActiveEarthTotem(player))
            {
                pick.Self(fears, 53.0f, "shaman tremor totem", "break fear", 8143);
                pick.Self(against && !enhancement && IsMeleeClass(target) && player->IsWithinDistInMap(target, 10.0f), 56.0f, "shaman earthbind totem", "slow melee attackers", 2484);
                pick.Self(worthIt && meleeGroup, 52.6f, "shaman strength of earth totem", "strengthen the melee", 8075);
                pick.Self(worthIt && pressured, 52.5f, "shaman stoneskin totem", "take less physical damage", 8071);
            }
            if (!HasActiveWaterTotem(player))
            {
                if (against && pick.Ready(8166) && SelectFriendlyDebuffedTarget(player, DISPEL_POISON, 20.0f))
                    pick.Self(true, 54.0f, "shaman poison cleansing totem", "cure poison around", 8166);
                pick.Self(worthIt && player->HealthBelowPct(70) && !restoration, 52.2f, "shaman healing stream totem", "steady healing", 5394);
                pick.Self(worthIt && mana < 85.0f, 52.1f, "shaman mana spring totem", "steady mana", 5675);
            }
            if (!HasActiveAirTotem(player))
            {
                pick.Self(casters, 52.6f, "shaman grounding totem", "catch a harmful spell", 8177);
                // The windfury weapon the shaman wears itself does not stack with the totem.
                pick.Self(worthIt && PartyBenefitsFromWindfuryTotem(player), 52.4f, "shaman windfury totem", "extra attacks for the group", 8512);
                pick.Self(worthIt && meleeGroup, 52.3f, "shaman grace of air totem", "agility for the melee", 8835);
            }
            if (!HasActiveTotemInSlot(player, SUMMON_SLOT_TOTEM_FIRE) && !restoration)
            {
                pick.Self(worthIt && around >= 3, 52.9f, "shaman magma totem", "burn the attackers", 8190);
                pick.Self(worthIt && player->IsWithinDistInMap(target, 20.0f), 52.8f, "shaman searing totem", "steady fire damage", 3599);
            }
            else if (HasActiveTotemInSlot(player, SUMMON_SLOT_TOTEM_FIRE))
                pick.Self(!restoration && player->IsWithinDistInMap(target, 10.0f) && mana > (around >= 2 ? 25.0f : 50.0f), 54.2f,
                    "shaman fire nova", "burst from the fire totem", 408341);
        }

        if (hostile)
        {
            bool const breakable = HasBreakableCrowdControl(player, target);
            bool const lasts = ForeverLastsAWhile(player, target);
            bool const alone = !player->GetGroup();
            bool const maySpend = !restoration || alone || mana > 70.0f;
            bool const flameShock = lasts && ForeverNeedsAura(target, 8050, self);

            if (enhancement)
            {
                pick.Self(inMelee && lasts, 57.5f, "shaman rage of the farseer", "attack faster", 425336);
                pick.Enemy(!breakable && ForeverAuraStacks(player, 408505) >= 5, 57.1f, "shaman lightning bolt", "instant bolt from maelstrom weapon", 403, nullptr, 0);
                pick.Enemy(!breakable, 56.5f, "shaman stormstrike", "main strike", 17364);
                pick.Enemy(!breakable && ForeverIsPlayer(target) && !inMelee && !IsRootedOrSnared(target), 55.8f, "shaman frost shock", "slow the target", 8056);
                pick.Enemy(!breakable && flameShock && mana > 40.0f, 55.5f, "shaman flame shock", "burn the target", 8050);
                pick.Enemy(!breakable && (mana > 30.0f || target->HealthBelowPct(20)), 55.0f, "shaman earth shock", "shock on cooldown", 8042);
                // A first bolt while a creature is still far off.
                pick.Enemy(!breakable && !combat && !ForeverIsPlayer(target) && !player->IsWithinDistInMap(target, 15.0f), 30.0f,
                    "shaman lightning bolt", "pull from range", 403);
            }
            else
            {
                bool const mastery = player->HasAura(16166);
                pick.Self(!breakable && !restoration && lasts && combat && !mastery && mana > 20.0f &&
                    player->IsWithinDistInMap(target, 30.0f), 57.8f, "shaman lightning mastery", "faster lightning", 16166);
                // Use the cooldown-free Chain Lightning on groups and the
                // shortened bolt against one opponent during Mastery.
                bool const canChain = !breakable && maySpend && (mastery || mana <= 40.0f) && pick.Ready(421) &&
                    ForeverEnemyCountAtTarget(player, target, 10.0f) >= 2;
                if (!breakable && mastery && !restoration)
                {
                    pick.Enemy(canChain, 56.6f, "shaman chain lightning", "chain during lightning mastery", 421);
                    pick.Enemy(true, 56.5f, "shaman lightning bolt", "fast bolt during lightning mastery", 403);
                }
                pick.Enemy(!breakable && flameShock && maySpend, restoration ? 25.0f : 55.5f, "shaman flame shock", "burn the target", 8050);
                pick.Enemy(!breakable && ForeverIsPlayer(target) && IsMeleeClass(target) && !IsRootedOrSnared(target), 55.0f, "shaman frost shock", "slow a melee attacker", 8056);
                pick.Enemy(!breakable && maySpend && !(restoration && !alone) && (mana > 40.0f || canChain), 50.0f,
                    "shaman chain lightning", "burst on cooldown", 421);
                pick.Enemy(!breakable && maySpend && target->HealthBelowPct(15), 49.5f, "shaman earth shock", "instant finish", 8042);
                pick.Enemy(!breakable && maySpend, restoration ? 15.0f : 39.0f, "shaman lightning bolt", "main nuke", 403);
            }
        }

        return pick.Pick(allyTarget);
    }

    SpellDecision SelectMageSpellForever(Player const* player, Unit const* target)
    {
        bool const hostile = HasHostileTarget(player, target);
        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const arcane = tree == 0;
        bool const fire = tree == 1;
        bool const combat = player->IsInCombat();
        float const mana = player->GetPowerPct(POWER_MANA);
        bool const pressured = ForeverUnderMeleePressure(player);
        bool const close = hostile && player->IsWithinDistInMap(target, GetConfiguredMeleeRange()) &&
            (ForeverIsPlayer(target) || target->GetVictim() == player);

        // Survival.
        pick.Self(IsMageBlinkableControl(player), 61.0f, "mage blink", "escape stun or root", 1953);
        bool const canBlock = combat && player->HealthBelowPct(25) && !player->HasAura(11958);
        pick.Self(canBlock, 60.0f, "mage ice block", "emergency immunity", 11958);
        pick.Self(canBlock && pick.Knows(11958) && !pick.Ready(11958), 59.0f, "mage cold snap", "bring ice block back", 12472);
        pick.Self(!HasAuraFromSpellChain(player, 11426) && (combat || hostile), 46.0f, "mage ice barrier", "keep the barrier up", 11426);
        bool const frozen = hostile && (target->HasAuraWithMechanic(1 << MECHANIC_FREEZE) ||
            target->HasAuraState(AURA_STATE_FROZEN) || HasAuraFromSpellChain(target, 122));
        pick.Enemy(close && !frozen, 45.5f, "mage frost nova", "freeze a melee attacker", 122);
        pick.Self(close, 45.0f, "mage blink", "get out of melee", 1953);
        if (pick.Ready(2139))
            if (Unit const* casting = SelectEnemyCastingTarget(player, 30.0f, target))
                pick.Enemy(true, 58.0f, "mage counterspell", "interrupt a cast", 2139, casting);
        pick.Self(pressured && mana > 40.0f && player->HealthBelowPct(60) && !pick.Knows(11426) && !HasAuraFromSpellChain(player, 1463), 44.0f,
            "mage mana shield", "absorb melee damage with mana", 1463);

        // Mana. The best gem the mage knows is the one it carries.
        pick.Self(combat && mana < 25.0f && !pressured, 43.0f, "mage evocation", "recover mana", 12051);
        struct ManaGem { uint32 conjureSpellId; uint32 itemId; };
        constexpr ManaGem kGems[] = { { 10054, 8008 }, { 10053, 8007 }, { 3552, 5513 }, { 759, 5514 } };
        for (ManaGem const& gem : kGems)
        {
            if (!pick.Knows(gem.conjureSpellId))
                continue;
            pick.Item(combat && mana < 50.0f, 42.5f, "use mana gem", "restore mana below half", gem.itemId);
            pick.Self(!combat && !hostile && !player->HasItemCount(gem.itemId), 8.0f, "create mana gem", "conjure a mana gem", gem.conjureSpellId);
            break;
        }
        if (pick.Ready(475))
            pick.Ally(SelectFriendlyDispelTarget(player, DISPEL_CURSE, 30.0f), 42.0f, "mage remove lesser curse", "take a curse off an ally", 475);

        if (hostile)
        {
            bool const breakable = HasBreakableCrowdControl(player, target);
            bool const lasts = ForeverLastsAWhile(player, target);
            bool const inRange = player->IsWithinDistInMap(target, 30.0f);
            uint32 const around = ForeverEnemyCount(player, 9.0f);

            if (pick.Ready(118) && !AnyEnemyPolymorphed(player, 40.0f))
            {
                Unit const* sheep = SelectPolymorphTarget(player, target, 30.0f);
                pick.Enemy(sheep && sheep != target && !sheep->HealthBelowPct(75), 41.0f, "mage polymorph", "take a second enemy out", 118, sheep);
            }

            // Bursts.
            pick.Self(!breakable && lasts && inRange && mana > 40.0f && !player->HasAura(12042), 40.5f, "mage arcane power", "burst window", 12042);
            pick.Self(!breakable && lasts && inRange && !player->HasAura(12043), 40.4f, "mage presence of mind", "make the next cast instant", 12043);
            pick.Self(!breakable && lasts && inRange && !player->HasAura(11129), 40.3f, "mage combustion", "more fire critical strikes", 11129);

            // Several enemies.
            pick.Self(around >= 2 || close, 39.0f, "mage blast wave", "burn and slow the enemies around", 11113);
            pick.Enemy(!breakable && (around >= 2 || close), 38.5f, "mage cone of cold", "slow the enemies in front", 120);
            pick.Self(around >= 4 && mana > 20.0f, 38.0f, "mage arcane explosion", "damage everything around", 1449);
            pick.Enemy(!breakable && !pressured && fire && ForeverNeedsAura(target, 2120, player->GetGUID()) &&
                ForeverGroundCluster(player, target, 2120, 4), 37.5f, "mage flamestrike", "burn a group", 2120);
            pick.Enemy(!breakable && !pressured && !fire && ForeverGroundCluster(player, target, 10, 5), 37.0f, "mage blizzard", "freeze a group", 10);

            if (!breakable)
            {
                // Arcane learns Pyroblast from its secondary tree. Spend
                // Presence of Mind before another spell takes the charge.
                pick.Enemy(player->HasAura(12043), 41.5f, "mage pyroblast", "instant pyroblast", 11366, nullptr, 0);
                // A nearby melee player need not be attacking us. Keep escapes
                // ahead of the short cast, but spend procs before repeatable AoE.
                pick.Enemy(ForeverAuraStacks(player, 400625) >= 3, 40.2f,
                    "mage pyroblast", "short pyroblast at full heating up", 11366, nullptr, 1500);
                pick.Enemy(arcane && HasAuraFromSpellChain(player, 400589), 40.1f, "mage arcane missiles", "missile barrage", 5143);
                pick.Enemy(frozen || player->HasAura(400669) || target->HealthBelowPct(10), 39.5f, "mage ice lance", "strike a frozen target", 1312002);
                pick.Enemy(fire || player->isMoving() || target->HealthBelowPct(20) || close, 30.0f, "mage fire blast", "instant damage", 2136);

                // Before the fight nobody interrupts the six second cast.
                pick.Enemy(!combat && !ForeverIsPlayer(target) && !target->IsInCombat() && player->IsWithinDistInMap(target, 35.0f), 29.5f, "mage pyroblast", "opener", 11366);
                pick.Enemy(!close, 29.0f, "mage arcane wrath", "big arcane hit on cooldown", 1326079);
                // Arcane Blast gets dearer with every cast: four, then missiles.
                pick.Enemy(arcane && ForeverAuraStacks(player, 400573) < 4 && mana > 30.0f, 28.5f, "mage arcane blast", "build up arcane blast", 400574);
                pick.Enemy(arcane && !close, 28.0f, "mage arcane missiles", "arcane filler", 5143);
                Aura const* vulnerability = fire ? target->GetAura(22959, player->GetGUID()) : nullptr;
                bool const improveScorch = fire && lasts && HasAnyAura(player, { 11095, 12872, 12873 }) &&
                    (!vulnerability || vulnerability->GetStackAmount() < 5 || vulnerability->GetDuration() < 4000);
                pick.Enemy(fire && (improveScorch || close || target->HealthBelowPct(15)), 27.5f,
                    "mage scorch", "build fire vulnerability or finish quickly", 2948);
                pick.Enemy(tree == 2, 27.0f, "mage frostbolt", "main nuke", 116);
                pick.Enemy(true, 26.5f, "mage fireball", "main nuke", 133);
                pick.Enemy(true, 26.0f, "mage frostbolt", "nuke of the other school", 116);
            }
            pick.Wand(!breakable && IsLowOrOutOfManaForFallback(player), 36.5f);
            pick.Wand(!breakable, 5.0f);
        }

        // One armour of the three at a time: any of them satisfies the slot.
        uint32 const armor = arcane && pick.Knows(6117) ? 6117 : (pick.Knows(7302) ? 7302 : 168); // Mage 34, Ice 30, Frost 1
        pick.Self(!HasAnyAuraFromSpellChain(player, { 168, 7302, 6117 }), combat ? 9.0f : 47.0f,
            armor == 6117 ? "mage mage armor" : (armor == 7302 ? "mage ice armor" : "mage frost armor"), "maintain an armor", armor);

        return pick.Pick();
    }

    // Demonic Pact keeps the bonus of a sacrificed demon while a different one
    // fights: sacrifice the Imp (more shadow damage), then summon another.
    // playerbot::Forever::Upkeep does the sacrifice.
    bool ForeverSacrificesImpFirst(Player const* player)
    {
        return playerbot::Forever::KnownRank(player, 18788) && player->HasAura(425464) && playerbot::Forever::KnownRank(player, 688) &&
            !player->HasAura(18789) && !player->IsInCombat() &&
            !playerbot::PvpClassActions::IsCasterSpellCooldownActive(player, playerbot::Forever::DEMON_SACRIFICE_TOKEN);
    }

    uint32 ForeverWarlockDemon(Player const* player)
    {
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const againstPlayers = player->InBattleground() || player->InArena();

        if (ForeverSacrificesImpFirst(player))
            return 688;

        uint32 demon = 697; // Voidwalker: holds what the warlock fights alone
        if (tree == 2)
            demon = againstPlayers ? 712 : 688; // Succubus, Imp
        else if (againstPlayers)
            demon = 691;                        // Felhunter
        else if (player->GetGroup())
            demon = 712;

        if (playerbot::Forever::KnownRank(player, demon))
            return demon;
        if (playerbot::Forever::KnownRank(player, 697))
            return 697;
        // An Imp would end the bonus of the sacrificed one, but it is all there is.
        return playerbot::Forever::KnownRank(player, 688) ? 688 : 0;
    }

    SpellDecision SelectWarlockSpellForever(Player const* player, Unit const* target)
    {
        bool const hostile = HasHostileTarget(player, target);
        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const affliction = tree == 0;
        bool const destruction = tree == 2;
        ObjectGuid const self = player->GetGUID();
        Pet const* pet = player->GetPet();
        bool const livingPet = pet && pet->IsAlive();
        bool const needsPet = !livingPet && !IsPetParkedByMount(player);
        bool const domination = player->HasAura(18708);
        // Ten seconds of summoning with a player close is an invitation.
        bool const safeSummon = needsPet && !player->IsInCombat() && !HasNearbyHostilePlayer(player, 60.0f, true);
        uint32 const demon = needsPet ? ForeverWarlockDemon(player) : 0;
        char const* const demonName = demon == 688 ? "warlock summon imp" : (demon == 697 ? "warlock summon voidwalker" :
            (demon == 712 ? "warlock summon succubus" : "warlock summon felhunter"));

        // Fel Domination with Master Summoner leaves a half-second cast.
        // Do not turn that opportunity into a full summon under attack.
        pick.Self((safeSummon || domination) && demon, 52.0f, demonName, "bring a demon out", demon, safeSummon ? -1 : 500);
        if (!hostile)
            return pick.Pick();

        bool const breakable = HasBreakableCrowdControl(player, target);
        bool const isPlayer = ForeverIsPlayer(target);
        bool const lasts = ForeverLastsAWhile(player, target);
        bool const pressured = ForeverUnderMeleePressure(player);
        float const mana = player->GetPowerPct(POWER_MANA);

        // Survival, control and the demon.
        pick.ByPet(player->HealthBelowPct(25) && player->IsInCombat() ? player : nullptr, 70.0f, "warlock sacrifice", "trade the voidwalker for a shield", 7812, ForeverTargetMode::Self);
        pick.Enemy((player->HealthBelowPct(40) && player->IsInCombat()) || (pressured && isPlayer), 58.0f, "warlock death coil", "peel and heal", 6789);
        if (IsPetSpellReady(player, 19244))
            pick.ByPet(SelectEnemyCastingTarget(player, 30.0f, target), 57.0f, "warlock spell lock", "interrupt through the felhunter", 19244, ForeverTargetMode::Enemy);
        if (IsPetSpellReady(player, 19505))
        {
            pick.ByPet(SelectFriendlyDispelTarget(player, DISPEL_MAGIC, 30.0f), 56.5f, "warlock devour magic", "take magic off an ally", 19505, ForeverTargetMode::Ally);
            pick.ByPet(SelectEnemyDispelTarget(player, DISPEL_MAGIC, target, 30.0f), 56.0f, "warlock devour magic", "take magic off an enemy", 19505, ForeverTargetMode::Enemy);
        }
        if (IsPetSpellReady(player, 6358))
        {
            Unit const* seduced = SelectRandomEnemyWithoutBreakableCrowdControl(player, 30.0f);
            pick.ByPet(seduced && seduced != target && !HasDotAura(seduced) ? seduced : nullptr, 52.5f, "warlock seduce", "take a second enemy out", 6358, ForeverTargetMode::Enemy);
        }
        if (pick.Ready(5782))
            if (Unit const* feared = SelectWarlockFearTarget(player, 20.0f)) // players only
                pick.Enemy(true, 53.0f, "warlock fear", "fear an enemy", 5782, feared);
        pick.Self(CountNearbyEnemies(player, 9.0f) >= 2, 52.8f, "warlock howl of terror", "fear the enemies around", 5484);
        pick.Self(needsPet && demon && !domination && !safeSummon, 52.2f, "warlock fel domination", "shorten the combat summon", 18708);
        pick.Pet(livingPet && !player->HasAura(25228), 45.0f, "warlock soul link", "share damage with the demon", 19028);

        // Mana before the next round of casts.
        pick.Self(mana < 25.0f && player->GetHealthPct() > 50.0f, 37.0f, "warlock life tap", "turn health into mana", 1454);
        pick.Wand(!breakable && IsLowOrOutOfManaForFallback(player), 36.8f);

        // Curses and Banes are two slots on Forever: one of each.
        auto curse = [&](bool condition, float priority, char const* name, char const* reason, uint32 spellId)
        {
            bool const bane = spellId == 980 || spellId == 603;
            pick.Enemy(condition && !breakable && ForeverNeedsAura(target, spellId, bane ? self : ObjectGuid::Empty) &&
                !playerbot::PvpClassActions::IsWarlockCurseTargetCooldownActive(player, target, spellId), priority, name, reason, spellId);
        };
        bool const tongues = isPlayer && target->GetPowerType() == POWER_MANA && ShouldUseCurseOfTongues(target) && pick.Knows(1714);
        bool const exhaustion = isPlayer && !tongues && IsMeleeClass(target) && pick.Knows(18223);
        curse(tongues, 36.0f, "warlock curse of tongues", "slow a caster", 1714);
        pick.Self(exhaustion && !breakable && pick.Ready(18223) && ForeverNeedsAura(target, 18223, ObjectGuid::Empty) &&
            !player->HasAura(18288) && !playerbot::PvpClassActions::IsWarlockCurseTargetCooldownActive(player, target, 18223), 35.95f, "warlock amplify curse", "strengthen the slow", 18288);
        curse(exhaustion, 35.9f, "warlock curse of exhaustion", "slow a melee attacker", 18223);
        curse(!tongues && !exhaustion && lasts, 35.8f, "warlock curse of the elements", "more magic damage", 440892);

        Unit const* havocTarget = destruction && pick.Ready(1225228) ? ForeverOtherEnemy(player, target, 30.0f) : nullptr;
        pick.Enemy(havocTarget && ForeverNeedsAura(havocTarget, 1225228, self) &&
            !playerbot::PvpClassActions::IsWarlockCurseTargetCooldownActive(player, havocTarget, 1225228), 35.7f,
            "warlock bane of havoc", "damage a second enemy as well", 1225228, havocTarget);
        // Havoc occupies the bane slot only on its own target.
        bool const agony = lasts && ForeverNeedsAura(target, 980, self) &&
            ForeverNeedsAura(target, 603, self) && ForeverNeedsAura(target, 1225228, self);
        // A minute of patience pays off on a boss only.
        bool const doom = agony && !isPlayer && target->GetHealth() > uint64(player->GetMaxHealth()) * 15 && pick.Knows(603);
        pick.Self(!breakable && agony && !doom && pick.Ready(980) && !player->HasAura(18288) &&
            !playerbot::PvpClassActions::IsWarlockCurseTargetCooldownActive(player, target, 980),
            35.5f, "warlock amplify curse", "strengthen the next bane", 18288);
        curse(doom, 35.4f, "warlock bane of doom", "one big hit in a minute", 603);
        curse(agony && !doom, 35.3f, "warlock bane of agony", "damage over time", 980);

        if (!breakable)
        {
            pick.Enemy(player->HasAura(17941), 36.7f, "warlock shadow bolt", "instant bolt from nightfall", 686, nullptr, 0);
            pick.Enemy(target->HealthBelowPct(20) && !target->HealthBelowPct(5), 35.0f, "warlock shadowburn", "finish the target", 17877);
            // Bane plus Decimation cuts Soul Fire to 2.4 seconds. Normal
            // stationary-cast handling stops a chase once in range and LOS.
            bool const decimation = player->HasAura(440873);
            pick.Enemy(decimation, 34.9f, "warlock soul fire", "spend decimation", 6353, nullptr, 3600);
            pick.Enemy(!pressured && ForeverGroundCluster(player, target, 5740, 4), 34.85f, "warlock rain of fire", "burn a group", 5740);
            pick.Enemy(destruction && target->HealthBelowPct(35) && HasAnyAura(player, { 440870, 1400160 }), 34.7f,
                "warlock searing pain", "trigger decimation on a wounded enemy", 5676);

            // Conflagrate eats the Immolate, so near its end or in a burst.
            bool const burning = !ForeverNeedsAura(target, 348, self);
            pick.Enemy(burning && (ForeverNeedsAura(target, 348, self, 5000) || isPlayer || target->HealthBelowPct(25)), 34.8f,
                "warlock conflagrate", "burst from immolate", 1293817);
            pick.Enemy(!destruction && lasts && ForeverNeedsAura(target, 172, self) && IsInstantCorruption(player, 172),
                34.6f, "warlock corruption", "damage over time", 172);
            pick.Enemy(lasts && ForeverNeedsAura(target, 18265, self), 34.5f, "warlock siphon life", "damage over time that heals", 18265);
            pick.Enemy((!affliction || !pick.Knows(18265)) && lasts && !burning, 34.2f, "warlock immolate", "burn the target", 348);

            pick.Enemy(affliction && player->HealthBelowPct(55), 21.0f, "warlock drain life", "heal through damage", 689);
            // Wrack accelerates all three effects, including at levels
            // where the target has only Siphon Life or Bane of Agony.
            pick.Enemy(affliction && (!ForeverNeedsAura(target, 172, self) || !ForeverNeedsAura(target, 18265, self) ||
                !ForeverNeedsAura(target, 980, self)), 20.5f, "warlock wrack", "speed up the damage over time", 1316697);
            pick.Enemy(destruction && burning, 20.2f, "warlock incinerate", "main nuke on a burning target", 412758);
            // The last soul shard comes from the target's last seconds.
            pick.Enemy(!isPlayer && target->HealthBelowPct(20) && player->GetItemCount(6265) == 0, 20.1f, "warlock drain soul", "fetch a soul shard", 1120);
            pick.Enemy(true, 19.0f, "warlock shadow bolt", "main nuke", 686);
            pick.Enemy(true, 18.0f, "warlock searing pain", "fire damage against shadow resistance", 5676);
            pick.Wand(true, 8.0f);
        }

        return pick.Pick();
    }

    SpellDecision SelectDruidSpellForever(Player const* player, Unit const* target)
    {
        bool const hostile = HasHostileTarget(player, target);
        ForeverPicker pick(player, target);
        uint8 const tree = playerbot::Forever::TalentTree(player);
        bool const combat = player->IsInCombat();
        bool const pressured = ForeverUnderMeleePressure(player);
        float const mana = player->GetPowerPct(POWER_MANA);
        ObjectGuid const self = player->GetGUID();
        bool const knowsCat = pick.Knows(768);
        uint32 const bearForm = pick.Knows(9634) ? 9634 : 5487; // Dire Bear 40, Bear 10
        bool const knowsBear = pick.Knows(bearForm);

        // Feral fights in cat form from 20, in bear form from 10, and as a
        // caster before that.
        if (tree == 1 && hostile && (knowsCat || knowsBear))
        {
            bool const inCat = player->GetShapeshiftForm() == FORM_CAT;
            bool const inBear = player->GetShapeshiftForm() == FORM_BEAR || player->GetShapeshiftForm() == FORM_DIREBEAR;
            bool const prowling = inCat && player->HasStealthAura();
            bool const inMelee = player->IsWithinMeleeRange(target);
            bool const isPlayer = ForeverIsPlayer(target);
            bool const lasts = ForeverLastsAWhile(player, target);
            uint32 const enemies = ForeverEnemyCount(player, 8.0f);
            uint8 const combo = player->GetComboPoints(target->GetGUID());
            uint32 const energy = player->GetPower(POWER_ENERGY);
            uint32 const rage = player->GetPower(POWER_RAGE);

            // Bear when several enemies are on the druid or its health runs low.
            bool const wantsBear = knowsBear && (!knowsCat || (pressured && (enemies >= 3 || (enemies >= 2 && player->HealthBelowPct(70)) || player->HealthBelowPct(40))));
            bool const staysBear = inBear && (!knowsCat || (pressured && (enemies >= 2 || player->HealthBelowPct(60))));
            pick.Self(!inBear && wantsBear && !prowling, 72.0f, "druid bear form", "take the beating as a bear", bearForm);
            pick.Self(!inCat && !wantsBear && !staysBear, 60.0f, "druid cat form", "fight as a cat", 768);

            pick.Self(player->HealthBelowPct(50) && pressured, 71.5f, "druid barkskin", "take less damage", 22812);
            pick.Self(pressured && CountNearbyMeleeThreats(player, 8.0f) >= 1, 64.5f, "druid nature's grasp", "root the next melee attacker", 16689);
            // Leaving and entering a form shakes off a root or snare.
            pick.Self(inCat && IsRootedOrSnared(player) && !inMelee && mana > 40.0f, 59.0f, "druid cat form", "shake off a root or snare", 768);

            if (inCat)
            {
                pick.Self(!combat && !prowling, 70.8f, "druid prowl", "stealth before the fight", 5215);
                bool const behind = !target->HasInArc(static_cast<float>(M_PI), player);
                bool const flank = !prowling && ShouldHoldFrontalBuilderForFlank(player, target, pick.Ready(5221));

                pick.Enemy(prowling && isPlayer, 58.8f, "druid pounce", "stun opener on a player", 9005);
                pick.Enemy(prowling, 58.6f, "druid ravage", "opener from behind", 6785);
                pick.Enemy(prowling && !isPlayer, 58.4f, "druid pounce", "opener", 9005);
                pick.Self((isPlayer || prowling) && !inMelee && player->IsWithinDistInMap(target, 40.0f) && !player->IsWithinDistInMap(target, 10.0f), 58.0f, "druid dash", "catch the target", 1850);
                pick.Enemy(!prowling && !HasAuraFromSpellChain(target, 770), 57.0f, "druid faerie fire", "lower the target's armor", 770);
                // Predatory Discipline preserves the extra energy used to
                // scale Bite. Shift before the finisher as well as to build.
                bool const empowerBite = combo >= 5 && pick.Knows(1328613) && pick.Ready(1328618) && energy <= 60;
                pick.Self(!prowling && inMelee && (energy < 25 || empowerBite) && mana > 60.0f && (lasts || empowerBite), 56.4f, "druid shifting power", "turn mana into energy", 1322605);
                pick.Enemy(combo >= 5 && (isPlayer || !lasts || !ForeverNeedsAura(target, 1079, self)), 55.5f, "druid ferocious bite", "combo finisher", 1328618);
                pick.Enemy(combo >= 3 && target->HealthBelowPct(25), 55.4f, "druid ferocious bite", "finish a wounded target", 1328618);
                pick.Enemy(combo >= 4 && lasts && ForeverNeedsAura(target, 1079, self), 55.0f, "druid rip", "bleed finisher", 1079);
                pick.Enemy(!prowling && lasts && ForeverNeedsAura(target, 1822, self),
                    target->HasAuraWithMechanic(1 << MECHANIC_BLEED) ? 53.0f : 55.6f,
                    "druid rake", "enable rend and tear before a finisher", 1822);
                pick.Enemy((behind && inMelee) || flank, 51.0f, "druid shred", flank ? "walk behind the target" : "strike from behind", 5221);
                pick.Enemy(!flank, 50.8f, "druid claw", "builder from the front", 1082);
            }
            else if (inBear)
            {
                Unit const* chargeTarget = pick.Ready(1238122) ? SelectEnemyGapCloserTarget(player, target, 8.0f, 25.0f, false) : nullptr;
                Unit const* loose = player->GetGroup() ? ForeverLooseAttacker(player, target, 15.0f) : nullptr;
                Unit const* casting = pick.Ready(5211) ? SelectEnemyCastingTarget(player, 8.0f, target) : nullptr;
                Unit const* awayTarget = pressured && rage >= 50 && player->HealthBelowPct(40) ? SelectChargeAwayTarget(player, 1238122) : nullptr;
                pick.Enemy(awayTarget, 71.2f, "druid feral charge", "charge away from the attackers", 1238122, awayTarget);
                pick.Enemy(chargeTarget && player->IsWithinLOSInMap(chargeTarget), 70.7f, "druid feral charge", "close the gap and hold the target", 1238122, chargeTarget);
                pick.Enemy(casting, 66.0f, "druid bash", "stun a caster", 5211, casting);
                pick.Self(player->HealthBelowPct(45) && rage >= 200, 65.0f, "druid frenzied regeneration", "turn rage into health", 22842);
                pick.Self(rage < 150 && (inMelee || combat), 64.0f, "druid enrage", "generate rage", 5229);
                pick.Self(loose && enemies >= 2, 63.8f, "druid challenging roar", "pull the attackers off the group", 5209); // Forever has no Growl
                pick.Enemy(!HasAuraFromSpellChain(target, 770), 63.6f, "druid faerie fire", "lower the target's armor", 770);
                pick.Enemy(inMelee, 63.4f, "druid primal bite", "bear strike on cooldown", 407995);
                pick.Self(inMelee && !isPlayer && lasts && !HasAuraFromSpellChain(target, 99), 63.0f, "druid demoralizing roar", "weaken the attackers", 99);
                pick.Enemy(inMelee && enemies >= 2, 62.8f, "druid swipe", "hit several enemies", 779);
                pick.Enemy(inMelee && lasts && (ForeverAuraStacks(target, 1328617) < 5 || ForeverNeedsAura(target, 1328617, self, 5000)), 62.4f, "druid lacerate", "stack a bleed", 1328617);
                pick.Enemy(inMelee && rage >= 200, 62.0f, "druid maul", "spend rage on the next swing", 6807);
                pick.Enemy(isPlayer, 61.5f, "druid bash", "stun a player", 5211);
            }
            else
            {
                // Between forms, or before the first shift.
                pick.Enemy(!combat && ForeverNeedsAura(target, 8921, self), 20.0f, "druid moonfire", "open from range", 8921);
                pick.Enemy(true, 10.0f, "druid wrath", "no mana for a form", 5176);
            }

            return pick.Pick();
        }

        bool const balance = tree == 0;
        bool const restoration = tree == 2 || tree == playerbot::Forever::NO_TREE;
        bool const moonkin = player->GetShapeshiftForm() == FORM_MOONKIN;
        // Balance takes Swiftmend in Restoration. Leave Moonkin to heal in
        // danger and wait until stabilized before spending mana to shift back.
        bool const recover = balance && player->HealthBelowPct(moonkin ? 35 : 55) &&
            pick.Ready(774) && CanAffordSpellPowerCost(player, 774);
        if (recover && moonkin)
        {
            const_cast<Player*>(player)->RemoveAurasDueToSpell(24858);
            return {};
        }

        pick.Self(balance && !moonkin && !recover && hostile, 54.8f, "druid moonkin form", "stay in moonkin form", 24858);
        pick.Self(pressured && player->HealthBelowPct(65), 54.6f, "druid barkskin", "take less damage while casting", 22812);
        pick.Self(CountNearbyMeleeThreats(player, 8.0f) >= 1, 54.4f, "druid nature's grasp", "root the next melee attacker", 16689);
        if (combat && pick.Ready(29166))
        {
            Unit const* dry = SelectFriendlyLowManaTarget(player, 30.0f, 20.0f);
            pick.Ally(dry && !dry->HasAura(29166) ? dry : nullptr, 50.5f, "druid innervate", "restore a healer's or caster's mana", 29166);
        }

        auto hasHot = [self](Unit const* unit)
        {
            return HasAuraFromSpellChain(unit, 774, self) || HasAuraFromSpellChain(unit, 8936, self);
        };
        if (recover)
        {
            pick.Self(hasHot(player), 51.0f, "druid swiftmend", "heal from an existing effect", 18562);
            pick.Self(!HasAuraFromSpellChain(player, 774, self), 50.5f, "druid rejuvenation", "prepare swiftmend", 774);
            pick.Self(!pressured, 50.0f, "druid healing touch", "recover in caster form", 5185);
        }
        else if (restoration || !hostile)
        {
            float const range = GetConfiguredHealRange();
            Unit const* dying = SelectFriendlyHealthTarget(player, range, 30.0f);
            Unit const* critical = SelectFriendlyHealthTarget(player, range, 50.0f);
            Unit const* wounded = SelectFriendlyHealthTarget(player, range, 72.0f);
            Unit const* hurt = SelectFriendlyHealthTarget(player, range, 90.0f);
            pick.Self(WantsDefensiveForm(player, DefensiveFormKind::Bear), 49.6f, "druid bear form", "take a beating as a bear while the heals over time run", bearForm);
            pick.Ally(critical && hasHot(critical) ? critical : nullptr, 50.0f, "druid swiftmend", "instant heal from a heal over time", 18562);
            pick.Self(combat && dying && !player->HasAura(17116), 49.8f, "druid nature's swiftness", "prepare an instant heal", 17116);
            pick.Ally(dying && player->HasAura(17116) ? dying : nullptr, 50.6f, "druid healing touch", "instant heal", 5185, 0);
            pick.Ally(critical && !hasHot(critical) && pick.Ready(18562) ? critical : nullptr, 49.5f,
                "druid rejuvenation", "prepare swiftmend on the critical ally", 774);
            pick.Self(combat && ForeverHurtGroupMembers(player, 28.0f, 50.0f) >= 3, 49.4f, "druid tranquility", "heal a group in danger", 740);
            pick.Ally(wounded && ForeverHurtGroupMembers(player, 30.0f, 80.0f) >= 3 ? wounded : nullptr, 49.2f, "druid wild growth", "heal the whole group", 408120);
            pick.Ally(critical && !HasAuraFromSpellChain(critical, 8936, self) ? critical : nullptr, 49.0f, "druid regrowth", "heal an ally in danger", 8936);
            pick.Ally(critical, 48.5f, "druid healing touch", "direct heal", 5185);
            pick.Ally(hurt && !HasAuraFromSpellChain(hurt, 774, self) ? hurt : nullptr, 48.0f, "druid rejuvenation", "heal over time", 774);
            pick.Ally(wounded && !HasAuraFromSpellChain(wounded, 8936, self) ? wounded : nullptr, 47.8f, "druid regrowth", "heal and heal over time", 8936);
            pick.Ally(wounded && !pressured ? wounded : nullptr, 47.0f, "druid healing touch", "large heal", 5185);
        }
        else if (!moonkin && !pick.Knows(24858))
        {
            // Balance before moonkin form can still heal itself.
            pick.Self(player->HealthBelowPct(45) && !HasAuraFromSpellChain(player, 774), 50.2f, "druid rejuvenation", "self-heal", 774);
            pick.Self(player->HealthBelowPct(35), 50.0f, "druid healing touch", "self-heal", 5185);
        }

        if (pick.Ready(2782))
            pick.Ally(SelectFriendlyDispelTarget(player, DISPEL_CURSE, 30.0f), 48.2f, "druid remove curse", "take a curse off an ally", 2782);
        if (pick.Ready(2893))
        {
            Unit const* poisoned = SelectFriendlyDispelTarget(player, DISPEL_POISON, 30.0f);
            pick.Ally(poisoned && !HasAuraFromSpellChain(poisoned, 2893) ? poisoned : nullptr, 48.1f,
                "druid abolish poison", "cure an ally", 2893);
        }

        if (hostile)
        {
            bool const breakable = HasBreakableCrowdControl(player, target);
            bool const lasts = ForeverLastsAWhile(player, target);
            bool const alone = !player->GetGroup();
            if (!breakable && (balance || alone || mana > 70.0f))
            {
                // A player closing in for melee gets rooted first.
                pick.Enemy(ForeverIsPlayer(target) && IsMeleeClass(target) && !HasDotAura(target) && !IsRootedOrSnared(target) &&
                    !player->IsWithinDistInMap(target, 8.0f), 46.5f, "druid entangling roots", "hold a melee attacker away", 339);
                pick.Enemy(balance && !pressured && ForeverGroundCluster(player, target, 16914, 4), 45.5f, "druid hurricane", "storm on a group", 16914);
                pick.Enemy(lasts && ForeverNeedsAura(target, 8921, self), 44.5f, "druid moonfire", "burn the target", 8921);
                pick.Enemy(!lasts && target->HealthBelowPct(10), 44.4f, "druid moonfire", "instant finish", 8921);
                pick.Enemy(lasts && ForeverNeedsAura(target, 5570, self), 44.3f, "druid insect swarm", "nature damage over time", 5570);
                pick.Enemy(lasts && (ForeverIsPlayer(target) || target->GetClass() == CLASS_ROGUE) && !HasAuraFromSpellChain(target, 770), 44.0f,
                    "druid faerie fire", "lower armor and prevent stealth", 770);
                // Starlight Wrath alone already reaches 3s. Even rank one
                // Eclipse removes a further 170ms. Spend it before more Wraths.
                pick.Enemy(player->HasAura(408255), 45.6f,
                    "druid starfire", "shorter starfire under eclipse", 2912, nullptr, 2830);
                pick.Enemy(!combat && !pressured && !ForeverIsPlayer(target), 40.3f, "druid starfire", "open with the big nuke", 2912);
                pick.Enemy(true, 40.0f, "druid wrath", "main nuke", 5176);
                pick.Enemy(true, 39.0f, "druid starfire", "arcane nuke", 2912);
            }
        }

        return pick.Pick();
    }

    // Null spell id when the class has nothing to do right now.
    SpellDecision SelectForeverClassSpell(Player const* player, Unit const* target, Unit const* allyTarget)
    {
        switch (player->GetClass())
        {
            case CLASS_WARRIOR: return SelectWarriorSpellForever(player, target);
            case CLASS_PALADIN: return SelectPaladinSpellForever(player, target);
            case CLASS_HUNTER:  return SelectHunterSpellForever(player, target, target && player->IsWithinMeleeRange(target));
            case CLASS_ROGUE:   return SelectRogueSpellForever(player, target);
            case CLASS_PRIEST:  return SelectPriestSpellForever(player, target, allyTarget);
            case CLASS_SHAMAN:  return SelectShamanSpellForever(player, target, allyTarget);
            case CLASS_MAGE:    return SelectMageSpellForever(player, target);
            case CLASS_WARLOCK: return SelectWarlockSpellForever(player, target);
            case CLASS_DRUID:   return SelectDruidSpellForever(player, target);
            default:            return {};
        }
    }

    // The buffs a bot of this class and level keeps on itself between fights and
    // is missing right now, by first rank. A group or greater version, or the
    // same slot filled by another choice, counts as having it.
    std::vector<uint32> ForeverStandingBuffs(Player const* player)
    {
        std::vector<uint32> missing;
        auto knows = [player](uint32 spellId) { return playerbot::Forever::KnownRank(player, spellId) != 0; };
        auto want = [&](std::initializer_list<uint32> bestFirst, std::initializer_list<uint32> alsoCounts)
        {
            if (HasAnyAuraFromSpellChain(player, bestFirst) || HasAnyAuraFromSpellChain(player, alsoCounts))
                return;
            for (uint32 const spellId : bestFirst)
                if (knows(spellId))
                {
                    missing.push_back(spellId);
                    return;
                }
        };

        uint8 const tree = playerbot::Forever::TalentTree(player);
        switch (player->GetClass())
        {
            case CLASS_PALADIN:
            {
                bool const holy = tree == 0;
                // Blessings: Might or Wisdom, unless some blessing is on already.
                if (holy)
                    want({ 19742, 19740 }, { 25782, 25894, 20217, 25898 });
                else
                    want({ 19740, 19742 }, { 25782, 25894, 20217, 25898 });

                if (holy)
                    want({ 19746, 465 }, { 7294, kForeverConcentrationAuraHelper });
                else if (tree == 2)
                    want({ 7294, 465 }, { 19746 });
                else
                    want({ 465 }, { 19746, 7294 });

                if (tree == 1 && !player->InBattleground())
                    want({ 25780 }, { });
                break;
            }
            case CLASS_HUNTER:
                want({ 469145, 13165, 409580 }, { 415423, 5118 }); // Falcon, Hawk, Heart of the Lion; Viper, Cheetah
                want({ 1299346 }, { });                            // Trueshot Aura
                break;
            case CLASS_PRIEST:
                want({ 1243 }, { 21562 });  // Power Word: Fortitude
                want({ 588 }, { });         // Inner Fire
                want({ 14752 }, { 27681 }); // Divine Spirit
                break;
            case CLASS_SHAMAN:
                if (!HasElementalShield(player))
                {
                    if (tree == 1)
                        want({ 324 }, { 408510 }); // Lightning Shield; Water Shield
                    else
                        want({ 408510, 324 }, { });
                }
                break;
            case CLASS_MAGE:
                want({ 1459 }, { 23028 });      // Arcane Intellect
                if (tree == 0)
                    want({ 6117, 7302, 168 }, { }); // Mage Armor, Ice Armor, Frost Armor
                else
                    want({ 7302, 168 }, { 6117 });
                break;
            case CLASS_WARLOCK:
                want({ 706, 687 }, { }); // Demon Armor, Demon Skin
                break;
            case CLASS_DRUID:
                want({ 1126 }, { 21849 }); // Mark of the Wild
                want({ 467 }, { });        // Thorns
                break;
            default:
                break;
        }
        return missing;
    }

    // Before the gates open: the bot's own buffs, then the single-target ones on
    // its group until the group version is trained, then a mana gem.
    // SelectPreparationBuffSpell goes on from there.
    SpellDecision SelectForeverPreparationSpell(Player const* player)
    {
        auto castable = [player](SpellDecision const& decision)
        {
            return decision.spellId && IsSpellReady(player, decision.spellId) && IsDecisionImmediatelyCastable(player, decision, nullptr, nullptr);
        };

        for (uint32 const spellId : ForeverStandingBuffs(player))
            if (SpellDecision const buff{ "own buff prep", "buff itself before gates open", spellId, ForeverTargetMode::Self, player->GetGUID() }; castable(buff))
                return buff;

        uint32 single = 0;
        uint32 group = 0;
        switch (player->GetClass())
        {
            case CLASS_PRIEST: single = 1243; group = 21562; break;
            case CLASS_DRUID:  single = 1126; group = 21849; break;
            case CLASS_MAGE:   single = 1459; group = 23028; break;
            default: break;
        }

        if (single && playerbot::Forever::KnownRank(player, single) && !playerbot::Forever::KnownRank(player, group))
        {
            Unit const* unbuffed = nullptr;
            ForeverVisitGroup(player, 28.0f, [&](Player const* member)
            {
                if (!unbuffed && member != player && !HasAnyAuraFromSpellChain(member, { single, group }) &&
                    (single != 1459 || member->GetMaxPower(POWER_MANA) > 0) &&
                    IsFriendlySupportTarget(player, member) && player->IsWithinLOSInMap(member))
                    unbuffed = member;
            });
            if (unbuffed)
                if (SpellDecision const buff{ "group buff prep", "buff the group before gates open", single, ForeverTargetMode::Ally, unbuffed->GetGUID() }; castable(buff))
                    return buff;
        }

        // Each gem is an ability of its own on Forever: conjure the best known.
        if (player->GetClass() == CLASS_MAGE)
            for (uint32 const gemSpellId : { 10054u, 10053u, 3552u, 759u })
                if (playerbot::Forever::KnownRank(player, gemSpellId))
                {
                    uint32 const gem = ResolveConjuredItemForKnownRank(player, gemSpellId);
                    SpellDecision const conjure{ "create mana gem prep", "conjure a mana gem before gates open", gemSpellId, ForeverTargetMode::Self, player->GetGUID() };
                    if (gem && !player->HasItemCount(gem) && castable(conjure))
                        return conjure;
                    break;
                }

        return {};
    }
