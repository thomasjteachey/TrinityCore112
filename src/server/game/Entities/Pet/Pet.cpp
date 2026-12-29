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

#include "Pet.h"
#include "Common.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "EternityClassRules.h"
#include "Formulas.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Miscellaneous/TournamentMode.h"
#include "ObjectMgr.h"
#include "PetPackets.h"
#include "Player.h"
#include "QueryHolder.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellMgr.h"
#include "SpellPackets.h"
#include "Unit.h"
#include "Util.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "ZoneScript.h"
#include <algorithm>
#include <map>
#include <vector>

#define PET_XP_FACTOR 0.05f

Pet::Pet(Player* owner, PetType type) :
    Guardian(nullptr, owner, true), m_usedTalentCount(0), m_removed(false),
    m_happinessTimer(7500), m_petType(type), m_duration(0), m_auraRaidUpdateMask(0), m_loading(false)
{
    ASSERT(GetOwner());

    m_unitTypeMask |= UNIT_MASK_PET;
    if (type == HUNTER_PET)
        m_unitTypeMask |= UNIT_MASK_HUNTER_PET;

    if (!(m_unitTypeMask & UNIT_MASK_CONTROLABLE_GUARDIAN))
    {
        m_unitTypeMask |= UNIT_MASK_CONTROLABLE_GUARDIAN;
        InitCharmInfo();
    }

    m_name = "Pet";
    m_focusRegenTimer = PET_FOCUS_REGEN_INTERVAL;
}

Pet::~Pet() = default;

void Pet::AddToWorld()
{
    ///- Register the pet for guid lookup
    if (!IsInWorld())
    {
        ///- Register the pet for guid lookup
        GetMap()->GetObjectsStore().Insert<Pet>(GetGUID(), this);
        Unit::AddToWorld();
        // Called and loaded pets are assigned before GetPet() can find them.
        if (GetOwner()->GetPetGUID() == GetGUID())
            EternityRules::RefreshLoneWolf(GetOwner());
        AIM_Initialize();
        if (ZoneScript* zoneScript = GetZoneScript() ? GetZoneScript() : GetInstanceScript())
            zoneScript->OnCreatureCreate(this);
    }

    // Prevent stuck pets when zoning. Pets default to "follow" when added to world
    // so we'll reset flags and let the AI handle things
    if (GetCharmInfo() && GetCharmInfo()->HasCommandState(COMMAND_FOLLOW))
    {
        GetCharmInfo()->SetIsCommandAttack(false);
        GetCharmInfo()->SetIsCommandFollow(false);
        GetCharmInfo()->SetIsAtStay(false);
        GetCharmInfo()->SetIsFollowing(false);
        GetCharmInfo()->SetIsReturning(false);
    }
}

void Pet::RemoveFromWorld()
{
    ///- Remove the pet from the accessor
    if (IsInWorld())
    {
        // Pets bypass Minion::RemoveFromWorld because they are stored in the pet
        // accessor rather than the creature accessor. Keep the minion ownership
        // cleanup here so direct map/world unloads do not leave this pet in its
        // owner's controlled list before Unit::RemoveFromWorld validates it.
        if (Unit* owner = WorldObject::GetOwner())
            if (GetOwnerGUID() == owner->GetGUID())
                owner->SetMinion(this, false);

        ///- Don't call the function for Creature, normal mobs + totems go in a different storage
        Unit::RemoveFromWorld();
        GetMap()->GetObjectsStore().Remove<Pet>(GetGUID());
    }
}

std::pair<PetStable::PetInfo const*, PetSaveMode> Pet::GetLoadPetInfo(PetStable const& stable, uint32 petEntry, uint32 petnumber, bool current)
{
    if (petnumber)
    {
        // Known petnumber entry
        if (stable.CurrentPet && stable.CurrentPet->PetNumber == petnumber)
            return { &stable.CurrentPet.value(), PET_SAVE_AS_CURRENT };

        for (std::size_t stableSlot = 0; stableSlot < stable.StabledPets.size(); ++stableSlot)
            if (stable.StabledPets[stableSlot] && stable.StabledPets[stableSlot]->PetNumber == petnumber)
                return { &stable.StabledPets[stableSlot].value(), PetSaveMode(PET_SAVE_FIRST_STABLE_SLOT + stableSlot) };

        for (PetStable::PetInfo const& pet : stable.UnslottedPets)
            if (pet.PetNumber == petnumber)
                return { &pet, PET_SAVE_NOT_IN_SLOT };
    }
    else if (current)
    {
        // Current pet (slot 0)
        if (stable.CurrentPet)
            return { &stable.CurrentPet.value(), PET_SAVE_AS_CURRENT };
    }
    else if (petEntry)
    {
        // known petEntry entry (unique for summoned pet, but non unique for hunter pet (only from current or not stabled pets)
        if (stable.CurrentPet && stable.CurrentPet->CreatureId == petEntry)
            return { &stable.CurrentPet.value(), PET_SAVE_AS_CURRENT };

        for (PetStable::PetInfo const& pet : stable.UnslottedPets)
            if (pet.CreatureId == petEntry)
                return { &pet, PET_SAVE_NOT_IN_SLOT };
    }
    else
    {
        // Any current or other non-stabled pet (for hunter "call pet")
        if (stable.CurrentPet)
            return { &stable.CurrentPet.value(), PET_SAVE_AS_CURRENT };

        if (!stable.UnslottedPets.empty())
            return { &stable.UnslottedPets.front(), PET_SAVE_NOT_IN_SLOT };
    }

    return { nullptr, PET_SAVE_AS_DELETED };
}

class PetLoadQueryHolder : public CharacterDatabaseQueryHolder
{
public:
    enum
    {
        DECLINED_NAMES,
        AURAS,
        SPELLS,
        COOLDOWNS,

        MAX
    };

    PetLoadQueryHolder(ObjectGuid::LowType ownerGuid, uint32 petNumber)
    {
        SetSize(MAX);

        CharacterDatabasePreparedStatement* stmt;

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_DECLINED_NAME);
        stmt->setUInt32(0, ownerGuid);
        stmt->setUInt32(1, petNumber);
        SetPreparedQuery(DECLINED_NAMES, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_AURA);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(AURAS, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_SPELL);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(SPELLS, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_SPELL_COOLDOWN);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(COOLDOWNS, stmt);
    }
};

bool Pet::LoadPetFromDB(Player* owner, uint32 petEntry, uint32 petnumber, bool current)
{
    m_loading = true;

    PetStable* petStable = ASSERT_NOTNULL(owner->GetPetStable());

    ObjectGuid::LowType ownerid = owner->GetGUID().GetCounter();
    std::pair<PetStable::PetInfo const*, PetSaveMode> info = GetLoadPetInfo(*petStable, petEntry, petnumber, current);
    PetStable::PetInfo const* petInfo = info.first;
    PetSaveMode slot = info.second;
    if (!petInfo)
    {
        m_loading = false;
        return false;
    }

    // Don't try to reload the current pet
    if (petStable->CurrentPet && owner->GetPet() && petStable->CurrentPet.value().PetNumber == petInfo->PetNumber)
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(petInfo->CreatedBySpellId);

    bool isTemporarySummon = spellInfo && spellInfo->GetDuration() > 0;
    if (current && isTemporarySummon)
        return false;

    if (petInfo->Type == HUNTER_PET)
    {
        CreatureTemplate const* creatureInfo = sObjectMgr->GetCreatureTemplate(petInfo->CreatureId);
        if (!creatureInfo || !creatureInfo->IsTameable(owner->CanTameExoticPets()))
            return false;
    }

    if (current && owner->IsPetNeedBeTemporaryUnsummoned())
    {
        owner->SetTemporaryUnsummonedPetNumber(petInfo->PetNumber);
        return false;
    }

    Map* map = owner->GetMap();
    ObjectGuid::LowType guid = map->GenerateLowGuid<HighGuid::Pet>();

    if (!Create(guid, map, owner->GetPhaseMask(), petInfo->CreatureId, petInfo->PetNumber))
        return false;

    setPetType(petInfo->Type);
    SetFaction(owner->GetFaction());
    SetCreatedBySpell(petInfo->CreatedBySpellId);

    if (IsCritter())
    {
        float px, py, pz;
        owner->GetClosePoint(px, py, pz, GetCombatReach(), PET_FOLLOW_DIST, GetFollowAngle());
        Relocate(px, py, pz, owner->GetOrientation());

        if (!IsPositionValid())
        {
            TC_LOG_ERROR("entities.pet", "Pet{} not loaded. Suggested coordinates isn't valid (X: {} Y: {})",
                GetGUID().ToString(), GetPositionX(), GetPositionY());
            return false;
        }

        map->AddToMap(ToCreature());
        return true;
    }

    m_charmInfo->SetPetNumber(petInfo->PetNumber, IsPermanentPetFor(owner));

    SetDisplayId(petInfo->DisplayId);
    SetNativeDisplayId(petInfo->DisplayId);
    uint8 petlevel = petInfo->Level;
    ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
    SetName(petInfo->Name);

    switch (getPetType())
    {
        case SUMMON_PET:
            petlevel = owner->GetLevel();
            SetClass(CLASS_MAGE);
            ReplaceAllUnitFlags(UNIT_FLAG_PLAYER_CONTROLLED); // this enables popup window (pet dismiss, cancel)
            break;
        case HUNTER_PET:
            SetClass(CLASS_WARRIOR);
            SetGender(GENDER_NONE);
            SetSheath(SHEATH_STATE_MELEE);
            ReplaceAllPetFlags(petInfo->WasRenamed ? UNIT_PET_FLAG_CAN_BE_ABANDONED : (UNIT_PET_FLAG_CAN_BE_RENAMED | UNIT_PET_FLAG_CAN_BE_ABANDONED));
            ReplaceAllUnitFlags(UNIT_FLAG_PLAYER_CONTROLLED); // this enables popup window (pet abandon, cancel)
            SetMaxPower(POWER_HAPPINESS, GetCreatePowerValue(POWER_HAPPINESS));
            // Where happiness never decays (see LoseHappiness) the pet comes back full
            // whatever was saved - it died, or was tamed, copied or ported in low.
            if (Tournament::PetHappinessDecays(owner))
                SetPower(POWER_HAPPINESS, petInfo->Happiness);
            else
                SetFullPower(POWER_HAPPINESS);
            break;
        default:
            if (!IsPetGhoul())
                TC_LOG_ERROR("entities.pet", "Pet have incorrect type ({}) for pet loading.", getPetType());
            break;
    }

    SetPetNameTimestamp(uint32(GameTime::GetGameTime())); // cast can't be helped here
    SetCreatorGUID(owner->GetGUID());

    InitStatsForLevel(petlevel);
    SetPetExperience(petInfo->Experience);

    SynchronizeLevelWithOwner();

    // Set pet's position after setting level, its size depends on it
    float px, py, pz;
    owner->GetClosePoint(px, py, pz, GetCombatReach(), PET_FOLLOW_DIST, GetFollowAngle());
    Relocate(px, py, pz, owner->GetOrientation());
    if (!IsPositionValid())
    {
        TC_LOG_ERROR("entities.pet", "Pet {} not loaded. Suggested coordinates isn't valid (X: {} Y: {})",
            GetGUID().ToString(), GetPositionX(), GetPositionY());
        return false;
    }

    SetReactState(petInfo->ReactState);
    SetCanModifyStats(true);

    if (getPetType() == SUMMON_PET && !current)              //all (?) summon pets come with full health when called, but not when they are current
        SetPower(POWER_MANA, GetMaxPower(POWER_MANA));
    else
    {
        uint32 savedhealth = petInfo->Health;
        uint32 savedmana = petInfo->Mana;
        if (!savedhealth && getPetType() == HUNTER_PET)
            setDeathState(JUST_DIED);
        else
        {
            SetHealth(savedhealth > GetMaxHealth() ? GetMaxHealth() : savedhealth);
            SetPower(POWER_MANA, savedmana > GetMaxPower(POWER_MANA) ? GetMaxPower(POWER_MANA) : savedmana);
        }
    }

    // set current pet as current
    // 0=current
    // 1..MAX_PET_STABLES in stable slot
    // PET_SAVE_NOT_IN_SLOT(100) = not stable slot (summoning))
    if (slot == PET_SAVE_NOT_IN_SLOT)
    {
        uint32 petInfoNumber = petInfo->PetNumber;
        if (petStable->CurrentPet)
            owner->RemovePet(nullptr, PET_SAVE_NOT_IN_SLOT);

        auto unslottedPetItr = std::find_if(petStable->UnslottedPets.begin(), petStable->UnslottedPets.end(), [&](PetStable::PetInfo const& unslottedPet)
        {
            return unslottedPet.PetNumber == petInfoNumber;
        });
        ASSERT(!petStable->CurrentPet);
        ASSERT(unslottedPetItr != petStable->UnslottedPets.end());

        petStable->CurrentPet = std::move(*unslottedPetItr);
        petStable->UnslottedPets.erase(unslottedPetItr);

        // old petInfo pointer is no longer valid, refresh it
        petInfo = &petStable->CurrentPet.value();
    }
    else if (PET_SAVE_FIRST_STABLE_SLOT <= slot && slot <= PET_SAVE_LAST_STABLE_SLOT)
    {
        auto stabledPet = std::find_if(petStable->StabledPets.begin(), petStable->StabledPets.end(), [petnumber](Optional<PetStable::PetInfo> const& pet)
        {
            return pet && pet->PetNumber == petnumber;
        });
        ASSERT(stabledPet != petStable->StabledPets.end());

        std::swap(*stabledPet, petStable->CurrentPet);

        // old petInfo pointer is no longer valid, refresh it
        petInfo = &petStable->CurrentPet.value();
    }

    // Send fake summon spell cast - this is needed for correct cooldown application for spells
    // Example: 46584 - without this cooldown (which should be set always when pet is loaded) isn't set clientside
    /// @todo pets should be summoned from real cast instead of just faking it?
    if (petInfo->CreatedBySpellId)
    {
        WorldPackets::Spells::SpellGo spellGo;
        spellGo.Cast.CasterGUID = owner->GetGUID();
        spellGo.Cast.CasterUnit = owner->GetGUID();
        spellGo.Cast.SpellID = petInfo->CreatedBySpellId;
        spellGo.Cast.CastFlags = CAST_FLAG_UNKNOWN_9;
        spellGo.Cast.CastTime = GameTime::GetGameTimeMS();
        owner->SendMessageToSet(spellGo.Write(), true);
    }

    owner->SetMinion(this, true);

    if (!isTemporarySummon)
        m_charmInfo->LoadPetActionBar(petInfo->ActionBar);

    map->AddToMap(ToCreature());

    //set last used pet number (for use in BG's)
    if (owner->GetTypeId() == TYPEID_PLAYER && isControlled() && !isTemporarySummoned() && (getPetType() == SUMMON_PET || getPetType() == HUNTER_PET))
        owner->ToPlayer()->SetLastPetNumber(petInfo->PetNumber);

    owner->GetSession()->AddQueryHolderCallback(CharacterDatabase.DelayQueryHolder(std::make_shared<PetLoadQueryHolder>(ownerid, petInfo->PetNumber)))
        .AfterComplete([this, owner, session = owner->GetSession(), isTemporarySummon, current, lastSaveTime = petInfo->LastSaveTime](SQLQueryHolderBase const& holder)
    {
        if (session->GetPlayer() != owner || owner->GetPet() != this)
            return;

        // passing previous checks ensure that 'this' is still valid
        if (m_removed)
            return;

        InitTalentForLevel();                                   // set original talents points before spell loading

        uint32 timediff = uint32(GameTime::GetGameTime() - lastSaveTime);
        _LoadAuras(holder.GetPreparedResult(PetLoadQueryHolder::AURAS), timediff);

        // load action bar, if data broken will fill later by default spells.
        if (!isTemporarySummon)
        {
            _LoadSpells(holder.GetPreparedResult(PetLoadQueryHolder::SPELLS));
            InitTalentForLevel();                               // re-init to check talent count
            GetSpellHistory()->LoadFromDB<Pet>(holder.GetPreparedResult(PetLoadQueryHolder::COOLDOWNS));
            LearnPetPassives();
            if (getPetType() == HUNTER_PET)
            {
                // Remove Wrath family/level-up pet spells that may have been saved
                // before the Classic tame path was corrected, then backfill only
                // legitimate Classic learn-on-tame source spells.
                CleanupClassicHunterPetLevelupSpells();
                TeachOwnerClassicPetTrainingFromKnownSpells();
                TeachOwnerClassicPetTrainingFromDefaultSpells();
            }
            else
                InitLevelupSpellsForLevel();
            if (GetMap()->IsBattleArena())
                RemoveArenaAuras();

            CastPetAuras(current);
        }

        CleanupActionBar();                                     // remove unknown spells from action bar after load

        TC_LOG_DEBUG("entities.pet", "New Pet has {}", GetGUID().ToString());

        owner->PetSpellInitialize();
        owner->UpdateClassicPetTrainingSkillPoints();

        if (owner->GetGroup())
            owner->SetGroupUpdateFlag(GROUP_UPDATE_PET);

        owner->SendTalentsInfoData(true);

        if (getPetType() == HUNTER_PET)
        {
            if (PreparedQueryResult result = holder.GetPreparedResult(PetLoadQueryHolder::DECLINED_NAMES))
            {
                m_declinedname = std::make_unique<DeclinedName>();
                Field* fields = result->Fetch();
                for (uint8 i = 0; i < MAX_DECLINED_NAME_CASES; ++i)
                    m_declinedname->name[i] = fields[i].GetString();
            }
        }

        // must be after SetMinion (owner guid check)
        LoadTemplateImmunities();
        m_loading = false;
    });

    return true;
}

void Pet::SavePetToDB(PetSaveMode mode)
{
    if (!GetEntry())
        return;

    // save only fully controlled creature
    if (!isControlled())
        return;

    // not save not player pets
    if (!GetOwnerGUID().IsPlayer())
        return;

    Player* owner = GetOwner();

    // not save pet as current if another pet temporary unsummoned
    if (mode == PET_SAVE_AS_CURRENT && owner->GetTemporaryUnsummonedPetNumber() &&
        owner->GetTemporaryUnsummonedPetNumber() != m_charmInfo->GetPetNumber())
    {
        // pet will lost anyway at restore temporary unsummoned
        if (getPetType() == HUNTER_PET)
            return;

        // for warlock case
        mode = PET_SAVE_NOT_IN_SLOT;
    }

    // A transient (clone) owner has no character_pet rows, but its PetStable is
    // still the pet's record: Call Pet's "your pet is dead" check, the dead
    // reload in LoadPetFromDB and the bots' own pet state all read Health from
    // it. Skipping the save left it at the full health the mirror was built
    // with, so a clone whose pet corpse despawned whistled it back whole.
    // An All-Star persona's pet is in the same position: borrowed for the
    // match under a number with no rows, kept only in the persona's stable
    // (Miscellaneous/AllStar.h) - and the real pet's rows must not be touched
    // either while the persona is on.
    if ((owner->GetSession() && owner->GetSession()->IsTransientPlayerSession()) || owner->HasAllStarPersona())
    {
        if (mode >= PET_SAVE_AS_CURRENT)
            if (PetStable* petStable = owner->GetPetStable())
                if (petStable->CurrentPet && petStable->CurrentPet->PetNumber == m_charmInfo->GetPetNumber())
                    FillPetInfo(&petStable->CurrentPet.value());
        return;
    }

    uint32 curhealth = GetHealth();
    uint32 curmana = GetPower(POWER_MANA);

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    // save auras before possibly removing them
    _SaveAuras(trans);

    // stable and not in slot saves
    if (mode > PET_SAVE_AS_CURRENT)
        RemoveAllAuras();

    _SaveSpells(trans);
    GetSpellHistory()->SaveToDB<Pet>(trans);
    CharacterDatabase.CommitTransaction(trans);

    // current/stable/not_in_slot
    if (mode >= PET_SAVE_AS_CURRENT)
    {
        ObjectGuid::LowType ownerLowGUID = GetOwnerGUID().GetCounter();
        trans = CharacterDatabase.BeginTransaction();
        // remove current data

        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_BY_ID);
        stmt->setUInt32(0, m_charmInfo->GetPetNumber());
        trans->Append(stmt);

        // prevent existence another hunter pet in PET_SAVE_AS_CURRENT and PET_SAVE_NOT_IN_SLOT
        if (getPetType() == HUNTER_PET && (mode == PET_SAVE_AS_CURRENT || mode > PET_SAVE_LAST_STABLE_SLOT))
        {
            stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_BY_SLOT);
            stmt->setUInt32(0, ownerLowGUID);
            stmt->setUInt8(1, uint8(PET_SAVE_AS_CURRENT));
            stmt->setUInt8(2, uint8(PET_SAVE_LAST_STABLE_SLOT));
            trans->Append(stmt);
        }

        // save pet
        std::string actionBar = GenerateActionBarData();

        ASSERT(owner->GetPetStable()->CurrentPet && owner->GetPetStable()->CurrentPet->PetNumber == m_charmInfo->GetPetNumber());
        FillPetInfo(&owner->GetPetStable()->CurrentPet.value());

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET);
        stmt->setUInt32(0, m_charmInfo->GetPetNumber());
        stmt->setUInt32(1, GetEntry());
        stmt->setUInt32(2, ownerLowGUID);
        stmt->setUInt32(3, GetNativeDisplayId());
        stmt->setUInt8(4, GetLevel());
        stmt->setUInt32(5, GetUInt32Value(UNIT_FIELD_PETEXPERIENCE));
        stmt->setUInt8(6, GetReactState());
        stmt->setUInt8(7, mode);
        stmt->setString(8, m_name);
        stmt->setUInt8(9, HasPetFlag(UNIT_PET_FLAG_CAN_BE_RENAMED) ? 0 : 1);
        stmt->setUInt32(10, curhealth);
        stmt->setUInt32(11, curmana);
        stmt->setUInt32(12, GetPower(POWER_HAPPINESS));
        stmt->setString(13, actionBar);
        stmt->setUInt32(14, GameTime::GetGameTime());
        stmt->setUInt32(15, GetUInt32Value(UNIT_CREATED_BY_SPELL));
        stmt->setUInt8(16, getPetType());
        trans->Append(stmt);

        CharacterDatabase.CommitTransaction(trans);
    }
    // delete
    else
    {
        RemoveAllAuras();
        DeleteFromDB(m_charmInfo->GetPetNumber());
    }
}

void Pet::FillPetInfo(PetStable::PetInfo* petInfo) const
{
    petInfo->PetNumber = m_charmInfo->GetPetNumber();
    petInfo->CreatureId = GetEntry();
    petInfo->DisplayId = GetNativeDisplayId();
    petInfo->Level = GetLevel();
    petInfo->Experience = GetUInt32Value(UNIT_FIELD_PETEXPERIENCE);
    petInfo->ReactState = GetReactState();
    petInfo->Name = GetName();
    petInfo->WasRenamed = !HasPetFlag(UNIT_PET_FLAG_CAN_BE_RENAMED);
    petInfo->Health = GetHealth();
    petInfo->Mana = GetPower(POWER_MANA);
    petInfo->Happiness = GetPower(POWER_HAPPINESS);
    petInfo->ActionBar = GenerateActionBarData();
    petInfo->LastSaveTime = GameTime::GetGameTime();
    petInfo->CreatedBySpellId = GetUInt32Value(UNIT_CREATED_BY_SPELL);
    petInfo->Type = getPetType();
}

void Pet::DeleteFromDB(ObjectGuid::LowType guidlow)
{
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();

    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_BY_ID);
    stmt->setUInt32(0, guidlow);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_DECLINEDNAME);
    stmt->setUInt32(0, guidlow);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_AURAS);
    stmt->setUInt32(0, guidlow);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELLS);
    stmt->setUInt32(0, guidlow);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_COOLDOWNS);
    stmt->setUInt32(0, guidlow);
    trans->Append(stmt);

    CharacterDatabase.CommitTransaction(trans);
}

void Pet::setDeathState(DeathState s)                       // overwrite virtual Creature::setDeathState and Unit::setDeathState
{
    Creature::setDeathState(s);
    if (IsInWorld() && GetOwner()->GetPetGUID() == GetGUID())
        EternityRules::RefreshLoneWolf(GetOwner());

    if (getDeathState() == CORPSE)
    {
        if (getPetType() == HUNTER_PET)
        {
            // pet corpse non lootable and non skinnable
            ReplaceAllDynamicFlags(UNIT_DYNFLAG_NONE);
            RemoveUnitFlag(UNIT_FLAG_SKINNABLE);

            // lose happiness when died and not in BG/Arena - unless happiness never
            // decays for this owner (see LoseHappiness): the Gurubashi ring is neither
            if (!GetMap()->IsBattlegroundOrArena() && Tournament::PetHappinessDecays(GetOwner()))
                ModifyPower(POWER_HAPPINESS, -HAPPINESS_LEVEL_SIZE);

            //SetUnitFlag(UNIT_FLAG_STUNNED);
        }
    }
    else if (getDeathState() == ALIVE)
    {
        //RemoveUnitFlag(UNIT_FLAG_STUNNED);
        CastPetAuras(true);
    }
}

void Pet::Update(uint32 diff)
{
    if (m_removed)                                           // pet already removed, just wait in remove queue, no updates
        return;

    if (m_loading)
        return;

    switch (m_deathState)
    {
        case CORPSE:
        {
            if (getPetType() != HUNTER_PET || m_corpseRemoveTime <= GameTime::GetGameTime())
            {
                Remove(PET_SAVE_NOT_IN_SLOT);               //hunters' pets never get removed because of death, NEVER!
                return;
            }
            break;
        }
        case ALIVE:
        {
            // unsummon pet that lost owner
            Player* owner = GetOwner();
            // Stock TrinityCore dismisses at the map's visibility range, but these realms
            // raise Visibility.Distance.Continents to 533 (stock default is 90), which
            // effectively disables the dismissal entirely. Pin it to a fixed leash so the
            // two settings stay independent - visibility is about what you can see, not
            // how far a pet may stray.
            if ((!IsWithinDistInMap(owner, PET_MAX_OWNER_DISTANCE) && !isPossessed()) || (isControlled() && !owner->GetPetGUID()))
            //if (!owner || (!IsWithinDistInMap(owner, GetMap()->GetVisibilityDistance()) && (owner->GetCharmGUID() && (owner->GetCharmGUID() != GetGUID()))) || (isControlled() && !owner->GetPetGUID()))
            {
                Remove(PET_SAVE_NOT_IN_SLOT, true);
                return;
            }

            if (isControlled())
            {
                if (owner->GetPetGUID() != GetGUID())
                {
                    TC_LOG_ERROR("entities.pet", "Pet {} is not pet of owner {}, removed", GetEntry(), GetOwner()->GetName());
                    ASSERT(getPetType() != HUNTER_PET, "Unexpected unlinked pet found for owner %s", owner->GetSession()->GetPlayerInfo().c_str());
                    Remove(PET_SAVE_NOT_IN_SLOT);
                    return;
                }
            }

            if (m_duration > 0)
            {
                if (uint32(m_duration) > diff)
                    m_duration -= diff;
                else
                {
                    Remove(getPetType() != SUMMON_PET ? PET_SAVE_AS_DELETED : PET_SAVE_NOT_IN_SLOT);
                    return;
                }
            }

            //regenerate focus for hunter pets or energy for deathknight's ghoul
            if (m_focusRegenTimer)
            {
                if (m_focusRegenTimer > diff)
                    m_focusRegenTimer -= diff;
                else
                {
                    switch (GetPowerType())
                    {
                        case POWER_FOCUS:
                            Regenerate(POWER_FOCUS);
                            m_focusRegenTimer += PET_FOCUS_REGEN_INTERVAL - diff;
                            if (!m_focusRegenTimer) ++m_focusRegenTimer;

                            // Reset if large diff (lag) causes focus to get 'stuck'
                            if (m_focusRegenTimer > PET_FOCUS_REGEN_INTERVAL)
                                m_focusRegenTimer = PET_FOCUS_REGEN_INTERVAL;

                            break;

                        // in creature::update
                        //case POWER_ENERGY:
                        //    Regenerate(POWER_ENERGY);
                        //    m_regenTimer += CREATURE_REGEN_INTERVAL - diff;
                        //    if (!m_regenTimer) ++m_regenTimer;
                        //    break;
                        default:
                            m_focusRegenTimer = 0;
                            break;
                    }
                }
            }

            if (getPetType() != HUNTER_PET)
                break;

            if (m_happinessTimer <= diff)
            {
                LoseHappiness();
                m_happinessTimer = 7500;
            }
            else
                m_happinessTimer -= diff;

            break;
        }
        default:
            break;
    }
    Creature::Update(diff);
}

void Pet::LoseHappiness()
{
    // Legionnaire+ (PvP) keeps hunter pets permanently content - before the branches
    // merged it did that by having this function top the pet back up instead of
    // draining it. Barracks+ (classic PvE) wants the real decay. Gated here rather
    // than at the caller so both realms keep the same 7.5s tick and call site.
    // On a mixed realm the owner decides: tournament characters follow L+.
    // The same rule skips the death penalty (setDeathState) and fills the pet on
    // load and tame, so a held pet is full from the start, not from the next tick.
    if (!Tournament::PetHappinessDecays(GetOwner()))
    {
        if (int32 const maxHappiness = int32(GetMaxPower(POWER_HAPPINESS)))
            SetPower(POWER_HAPPINESS, maxHappiness);
        return;
    }

    uint32 curValue = GetPower(POWER_HAPPINESS);
    if (curValue <= 0)
        return;

    int32 addvalue = 670;                                   //value is 70/35/17/8/4 (per min) * 1000 / 8 (timer 7.5 secs)
    if (IsInCombat())                                        //we know in combat happiness fades faster, multiplier guess
        addvalue = int32(addvalue * 1.5f);

    ModifyPower(POWER_HAPPINESS, -addvalue);
}

HappinessState Pet::GetHappinessState()
{
    if (GetPower(POWER_HAPPINESS) < HAPPINESS_LEVEL_SIZE)
        return UNHAPPY;
    else if (GetPower(POWER_HAPPINESS) >= HAPPINESS_LEVEL_SIZE * 2)
        return HAPPY;
    else
        return CONTENT;
}

void Pet::Remove(PetSaveMode mode, bool returnreagent)
{
    GetOwner()->RemovePet(this, mode, returnreagent);
}

void Pet::GivePetXP(uint32 xp)
{
    if (getPetType() != HUNTER_PET)
        return;

    if (xp < 1)
        return;

    if (!IsAlive())
        return;

    uint8 maxlevel = std::min((uint8)sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL), GetOwner()->GetLevel());
    uint8 petlevel = GetLevel();

    // If pet is detected to be at, or above(?) the players level, don't hand out XP
    if (petlevel >= maxlevel)
       return;

    uint32 nextLvlXP = GetUInt32Value(UNIT_FIELD_PETNEXTLEVELEXP);
    uint32 curXP = GetUInt32Value(UNIT_FIELD_PETEXPERIENCE);
    uint32 newXP = curXP + xp;

    // Check how much XP the pet should receive, and hand off have any left from previous levelups
    while (newXP >= nextLvlXP && petlevel < maxlevel)
    {
        // Subtract newXP from amount needed for nextlevel, and give pet the level
        newXP -= nextLvlXP;
        ++petlevel;

        GivePetLevel(petlevel);

        nextLvlXP = GetUInt32Value(UNIT_FIELD_PETNEXTLEVELEXP);
    }
    // Not affected by special conditions - give it new XP
    SetPetExperience(petlevel < maxlevel ? newXP : 0);
}

void Pet::GivePetLevel(uint8 level)
{
    if (!level || level == GetLevel())
        return;

    if (getPetType() == HUNTER_PET)
    {
        SetPetExperience(0);
        SetPetNextLevelExperience(uint32(sObjectMgr->GetXPForLevel(level)*PET_XP_FACTOR));
    }

    InitStatsForLevel(level);
    if (getPetType() != HUNTER_PET)
        InitLevelupSpellsForLevel();
    InitTalentForLevel();
}

bool Pet::CreateBaseAtCreature(Creature* creature)
{
    ASSERT(creature);

    if (!CreateBaseAtTamed(creature->GetCreatureTemplate(), creature->GetMap(), creature->GetPhaseMask()))
        return false;

    Relocate(creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(), creature->GetOrientation());

    if (!IsPositionValid())
    {
        TC_LOG_ERROR("entities.pet", "Pet {} not created base at creature. Suggested coordinates isn't valid (X: {} Y: {})",
            GetGUID().ToString(), GetPositionX(), GetPositionY());
        return false;
    }

    CreatureTemplate const* cinfo = GetCreatureTemplate();
    if (!cinfo)
    {
        TC_LOG_ERROR("entities.pet", "CreateBaseAtCreature() failed, creatureInfo is missing!");
        return false;
    }

    SetDisplayId(creature->GetDisplayId());

    if (CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cinfo->family))
        SetName(cFamily->Name[sWorld->GetDefaultDbcLocale()]);
    else
        SetName(creature->GetNameForLocaleIdx(sObjectMgr->GetDBCLocaleIndex()));

    return true;
}

bool Pet::CreateBaseAtCreatureInfo(CreatureTemplate const* cinfo, Unit* owner)
{
    if (!CreateBaseAtTamed(cinfo, owner->GetMap(), owner->GetPhaseMask()))
        return false;

    if (CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cinfo->family))
        SetName(cFamily->Name[sWorld->GetDefaultDbcLocale()]);

    Relocate(owner->GetPositionX(), owner->GetPositionY(), owner->GetPositionZ(), owner->GetOrientation());

    return true;
}

bool Pet::CreateBaseAtTamed(CreatureTemplate const* cinfo, Map* map, uint32 phaseMask)
{
    TC_LOG_DEBUG("entities.pet", "Pet::CreateBaseForTamed");
    ObjectGuid::LowType guid = map->GenerateLowGuid<HighGuid::Pet>();
    uint32 petId = sObjectMgr->GeneratePetNumber();
    if (!Create(guid, map, phaseMask, cinfo->Entry, petId))
        return false;

    SetMaxPower(POWER_HAPPINESS, GetCreatePowerValue(POWER_HAPPINESS));
    // A fresh tame starts unhappy - except where happiness never decays (see LoseHappiness).
    if (Tournament::PetHappinessDecays(GetOwner()))
        SetPower(POWER_HAPPINESS, 166500);
    else
        SetFullPower(POWER_HAPPINESS);
    SetPetNameTimestamp(0);
    SetPetExperience(0);
    SetPetNextLevelExperience(uint32(sObjectMgr->GetXPForLevel(GetLevel()+1)*PET_XP_FACTOR));
    ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);

    if (cinfo->type == CREATURE_TYPE_BEAST)
    {
        SetClass(CLASS_WARRIOR);
        SetGender(GENDER_NONE);
        SetSheath(SHEATH_STATE_MELEE);
        ReplaceAllPetFlags(UNIT_PET_FLAG_CAN_BE_RENAMED | UNIT_PET_FLAG_CAN_BE_ABANDONED);

        // The wild creature's creature_template spell slots are NPC combat AI
        // spells, not Classic hunter pet spellbook entries. A raptor can know
        // an enemy-only spell like Rushing Charge as a mob; after tame those
        // slots must not survive as pet abilities or autocast candidates. The
        // actual pet spellbook is rebuilt below from Classic-filtered native
        // tame data and Beast Training.
        for (uint8 i = 0; i < MAX_CREATURE_SPELLS; ++i)
            Creature::m_spells[i] = 0;
    }

    return true;
}

namespace
{
// Feral Spirit and Shadowfiend swing for a flat multiple of their level (3x
// to 5x), a curve written for the level cap. A player's own damage falls off
// much faster than that below the cap, so a level-10 owner's Violet Hold boon
// pets out-hit the owner several times over. Below the cap the level part is
// scaled by level / cap, the same rule as the level-scaled Violet Hold boon
// spells (SpellInfo::LevelScaleDesignLevel). At the cap nothing changes.
float LevelLinearDamageScale(uint8 petlevel)
{
    uint32 const capLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);
    if (!capLevel || petlevel >= capLevel)
        return 1.0f;

    return float(petlevel) / float(capLevel);
}
}

/// @todo Move stat mods code to pet passive auras
bool Guardian::InitStatsForLevel(uint8 petlevel)
{
    CreatureTemplate const* cinfo = GetCreatureTemplate();
    ASSERT(cinfo);

    SetLevel(petlevel);

    //Determine pet type
    PetType petType = MAX_PET_TYPE;
    if (IsPet() && GetOwner()->GetTypeId() == TYPEID_PLAYER)
    {
        if (GetOwner()->GetClass() == CLASS_WARLOCK
            || GetOwner()->GetClass() == CLASS_SHAMAN        // Fire Elemental
            || GetOwner()->GetClass() == CLASS_DEATH_KNIGHT) // Risen Ghoul
        {
            petType = SUMMON_PET;
        }
        else if (GetOwner()->GetClass() == CLASS_HUNTER)
        {
            petType = HUNTER_PET;
            m_unitTypeMask |= UNIT_MASK_HUNTER_PET;
        }
        else
        {
            TC_LOG_ERROR("entities.pet", "Unknown type pet {} is summoned by player class {}",
                           GetEntry(), GetOwner()->GetClass());
        }
    }

    uint32 creature_ID = (petType == HUNTER_PET) ? 1 : cinfo->Entry;

    SetMeleeDamageSchool(SpellSchools(cinfo->dmgschool));

    SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(petlevel * 50));

    SetAttackTime(BASE_ATTACK, cinfo->BaseAttackTime);
    SetAttackTime(OFF_ATTACK, cinfo->BaseAttackTime);
    SetAttackTime(RANGED_ATTACK, cinfo->RangeAttackTime);

    SetModCastingSpeed(1.0f);

    //scale
    SetObjectScale(GetNativeObjectScale());

    // Resistance
    // Hunters pet should not inherit resistances from creature_template, they have separate auras for that
    if (!IsHunterPet())
        for (uint8 i = SPELL_SCHOOL_HOLY; i < MAX_SPELL_SCHOOL; ++i)
            SetStatFlatModifier(UnitMods(UNIT_MOD_RESISTANCE_START + i), BASE_VALUE, float(cinfo->resistance[i]));

    // Health, Mana or Power, Armor
    PetLevelInfo const* pInfo = sObjectMgr->GetPetLevelInfo(creature_ID, petlevel);
    if (pInfo)                                      // exist in DB
    {
        SetCreateHealth(pInfo->health);
        SetCreateMana(pInfo->mana);

        if (pInfo->armor > 0)
            SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(pInfo->armor));

        for (uint8 stat = 0; stat < MAX_STATS; ++stat)
            SetCreateStat(Stats(stat), float(pInfo->stats[stat]));
    }
    else                                            // not exist in DB, use some default fake data
    {
        // remove elite bonuses included in DB values
        CreatureBaseStats const* stats = sObjectMgr->GetCreatureBaseStats(petlevel, cinfo->unit_class);
        float healthmod = _GetHealthMod(cinfo->rank);
        uint32 basehp = stats->GenerateHealth(cinfo);
        uint32 health = uint32(basehp * healthmod);
        uint32 mana = stats->GenerateMana(cinfo);

        SetCreateHealth(health);
        SetCreateMana(mana);
        SetCreateStat(STAT_STRENGTH, 22);
        SetCreateStat(STAT_AGILITY, 22);
        SetCreateStat(STAT_STAMINA, 25);
        SetCreateStat(STAT_INTELLECT, 28);
        SetCreateStat(STAT_SPIRIT, 27);
    }

    // Power
    if (petType == HUNTER_PET) // Hunter pets have focus
        SetPowerType(POWER_FOCUS);
    else if (IsPetGhoul() || IsRisenAlly()) // DK pets have energy
    {
        SetPowerType(POWER_ENERGY);
        SetFullPower(POWER_ENERGY);
    }
    else
        SetPowerType(POWER_MANA);

    // Damage
    SetBonusDamage(0);
    switch (petType)
    {
        case SUMMON_PET:
        {
            // the damage bonus used for pets is either fire or shadow damage, whatever is higher
            int32 fire = GetOwner()->GetUInt32Value(PLAYER_FIELD_MOD_DAMAGE_DONE_POS + AsUnderlyingType(SPELL_SCHOOL_FIRE));
            int32 shadow = GetOwner()->GetUInt32Value(PLAYER_FIELD_MOD_DAMAGE_DONE_POS + AsUnderlyingType(SPELL_SCHOOL_SHADOW));
            int32 val = (fire > shadow) ? fire : shadow;
            if (val < 0)
                val = 0;

            SetBonusDamage(val * 0.15f);

            if (pInfo)
            {
                SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(pInfo->minDamage));
                SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(pInfo->maxDamage));
            }
            else
            {
                SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
                SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
            }

            //SetModifierValue(UNIT_MOD_ATTACK_POWER, BASE_VALUE, float(cinfo->attackpower));
            break;
        }
        case HUNTER_PET:
        {
            SetUInt32Value(UNIT_FIELD_PETNEXTLEVELEXP, uint32(sObjectMgr->GetXPForLevel(petlevel)*PET_XP_FACTOR));

            // Trinity's hunter-pet base weapon damage formula assumes the old 2.0s
            // pet swing baseline. Classic pet attack speeds are per-creature, so the
            // base weapon damage portion must scale with the current swing timer.
            // Attack power damage already scales by attack time in
            // Guardian::UpdateDamagePhysical(), so do not compensate AP here.
            float const attackTimeFactor = GetAttackTime(BASE_ATTACK)
                ? float(GetAttackTime(BASE_ATTACK)) / float(BASE_ATTACK_TIME)
                : 1.0f;

            // this makes dps 0.5 of pets level at the 2.0s baseline
            SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)) * attackTimeFactor);
            // damage range is then petlevel / 2 at the 2.0s baseline
            SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)) * attackTimeFactor);
            // damage is increased afterwards as strength and pet scaling modify attack power
            break;
        }
        default:
        {
            switch (GetEntry())
            {
                case 510: // mage Water Elemental
                {
                    SetBonusDamage(int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FROST) * 0.33f));
                    break;
                }
                case 1964: //force of nature
                {
                    if (!pInfo)
                        SetCreateHealth(30 + 30*petlevel);
                    float bonusDmg = GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_NATURE) * 0.15f;
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel * 2.5f - (petlevel / 2) + bonusDmg));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel * 2.5f + (petlevel / 2) + bonusDmg));
                    break;
                }
                case 15352: //earth elemental 36213
                {
                    if (!pInfo)
                        SetCreateHealth(100 + 120*petlevel);
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
                    break;
                }
                case 15438: //fire elemental
                {
                    if (!pInfo)
                    {
                        SetCreateHealth(40*petlevel);
                        SetCreateMana(28 + 10*petlevel);
                    }
                    SetBonusDamage(int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE) * 0.5f));
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel * 4 - petlevel));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel * 4 + petlevel));
                    break;
                }
                case 19668: // Shadowfiend
                {
                    if (!pInfo)
                    {
                        SetCreateMana(28 + 10*petlevel);
                        SetCreateHealth(28 + 30*petlevel);
                    }
                    float const levelScale = LevelLinearDamageScale(petlevel);
                    int32 bonus_dmg = int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_SHADOW)* 0.3f);
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel * 4 - petlevel) * levelScale + bonus_dmg);
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel * 4 + petlevel) * levelScale + bonus_dmg);

                    break;
                }
                case 19833: //Snake Trap - Venomous Snake
                {
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float((petlevel / 2) - 25));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float((petlevel / 2) - 18));
                    break;
                }
                case 19921: //Snake Trap - Viper
                {
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel / 2 - 10));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel / 2));
                    break;
                }
                case 29264: // Feral Spirit
                {
                    if (!pInfo)
                        SetCreateHealth(30*petlevel);

                    // wolf attack speed is 1.5s
                    SetAttackTime(BASE_ATTACK, cinfo->BaseAttackTime);

                    float const levelScale = LevelLinearDamageScale(petlevel);
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel * 4 - petlevel) * levelScale);
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel * 4 + petlevel) * levelScale);

                    SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(GetOwner()->GetArmor()) * 0.35f);  // Bonus Armor (35% of player armor)
                    SetStatFlatModifier(UNIT_MOD_STAT_STAMINA, BASE_VALUE, float(GetOwner()->GetStat(STAT_STAMINA)) * 0.3f);  // Bonus Stamina (30% of player stamina)
                    if (!HasAura(58877))//prevent apply twice for the 2 wolves
                        AddAura(58877, this);//Spirit Hunt, passive, Spirit Wolves' attacks heal them and their master for 150% of damage done.
                    break;
                }
                case 31216: // Mirror Image
                {
                    SetBonusDamage(int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FROST) * 0.33f));
                    SetDisplayId(GetOwner()->GetDisplayId());
                    if (!pInfo)
                    {
                        SetCreateMana(28 + 30*petlevel);
                        SetCreateHealth(28 + 10*petlevel);
                    }
                    break;
                }
                case 27829: // Ebon Gargoyle
                {
                    if (!pInfo)
                    {
                        SetCreateMana(28 + 10*petlevel);
                        SetCreateHealth(28 + 30*petlevel);
                    }
                    SetBonusDamage(int32(GetOwner()->GetTotalAttackPowerValue(BASE_ATTACK) * 0.5f));
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
                    break;
                }
                case 28017: // Bloodworms
                {
                    SetCreateHealth(4 * petlevel);
                    SetBonusDamage(int32(GetOwner()->GetTotalAttackPowerValue(BASE_ATTACK) * 0.006f));
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - 30 - (petlevel / 4)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel - 30 + (petlevel / 4)));
                    break;
                }
                default:
                {
                    /* ToDo: Check what 5f5d2028 broke/fixed and how much of Creature::UpdateLevelDependantStats()
                     * should be copied here (or moved to another method or if that function should be called here
                     * or not just for this default case)
                     */
                    CreatureBaseStats const* stats = sObjectMgr->GetCreatureBaseStats(petlevel, cinfo->unit_class);
                    float basedamage = stats->GenerateBaseDamage(cinfo);

                    float weaponBaseMinDamage = basedamage;
                    float weaponBaseMaxDamage = basedamage * 1.5f;

                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, weaponBaseMinDamage);
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, weaponBaseMaxDamage);
                    break;
                }
            }
            break;
        }
    }

    UpdateAllStats();

    if (petType == HUNTER_PET)
    {
        if (ClassicPetTemplateStats const* classicStats = sObjectMgr->GetClassicPetTemplateStats(GetEntry()))
        {
            uint32 const oldMeleeAttackTime = GetAttackTime(BASE_ATTACK);

            // If the Classic override changes the attack speed after UpdateAllStats(),
            // rescale only the base weapon damage by the speed ratio before rebuilding
            // displayed damage. AP contribution is speed-normalized by
            // Guardian::UpdateDamagePhysical().
            if (oldMeleeAttackTime && oldMeleeAttackTime != classicStats->MeleeBaseAttackTime)
            {
                float const attackTimeFactor = float(classicStats->MeleeBaseAttackTime) / float(oldMeleeAttackTime);
                SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, GetWeaponDamageRange(BASE_ATTACK, MINDAMAGE) * attackTimeFactor);
                SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, GetWeaponDamageRange(BASE_ATTACK, MAXDAMAGE) * attackTimeFactor);
            }

            SetAttackTime(BASE_ATTACK, classicStats->MeleeBaseAttackTime);
            SetAttackTime(OFF_ATTACK, classicStats->MeleeBaseAttackTime);
            SetAttackTime(RANGED_ATTACK, classicStats->RangedBaseAttackTime);
            UpdateDamagePhysical(BASE_ATTACK);

            TC_LOG_DEBUG("entities.pet", "Applied classic pet attack speed override: entry {} melee {} ranged {}",
                GetEntry(), classicStats->MeleeBaseAttackTime, classicStats->RangedBaseAttackTime);
        }
    }

    SetFullHealth();
    SetPower(POWER_MANA, GetMaxPower(POWER_MANA));
    return true;
}

bool Pet::HaveInDiet(ItemTemplate const* item) const
{
    if (!item->FoodType)
        return false;

    CreatureTemplate const* cInfo = GetCreatureTemplate();
    if (!cInfo)
        return false;

    CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cInfo->family);
    if (!cFamily)
        return false;

    uint32 diet = cFamily->PetFoodMask;
    uint32 FoodMask = 1 << (item->FoodType-1);
    return (diet & FoodMask) != 0;
}

uint32 Pet::GetCurrentFoodBenefitLevel(uint32 itemlevel) const
{
    // -5 or greater food level
    if (GetLevel() <= itemlevel + 5)                         //possible to feed level 60 pet with level 55 level food for full effect
        return 35000;
    // -10..-6
    else if (GetLevel() <= itemlevel + 10)                   //pure guess, but sounds good
        return 17000;
    // -14..-11
    else if (GetLevel() <= itemlevel + 14)                   //level 55 food gets green on 70, makes sense to me
        return 8000;
    // -15 or less
    else
        return 0;                                           //food too low level
}

void Pet::_LoadSpells(PreparedQueryResult result)
{
    if (result)
    {
        do
        {
            Field* fields = result->Fetch();

            addSpell(fields[0].GetUInt32(), ActiveStates(fields[1].GetUInt8()), PETSPELL_UNCHANGED);
        }
        while (result->NextRow());
    }
}

void Pet::_SaveSpells(CharacterDatabaseTransaction trans)
{
    for (PetSpellMap::iterator itr = m_spells.begin(), next = m_spells.begin(); itr != m_spells.end(); itr = next)
    {
        ++next;

        // prevent saving family passives to DB
        if (itr->second.type == PETSPELL_FAMILY)
            continue;

        CharacterDatabasePreparedStatement* stmt;

        switch (itr->second.state)
        {
            case PETSPELL_REMOVED:
                stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_BY_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                trans->Append(stmt);

                m_spells.erase(itr);
                continue;
            case PETSPELL_CHANGED:
                stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_BY_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                trans->Append(stmt);

                stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                stmt->setUInt8(2, itr->second.active);
                trans->Append(stmt);

                break;
            case PETSPELL_NEW:
                stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                stmt->setUInt8(2, itr->second.active);
                trans->Append(stmt);
                break;
            case PETSPELL_UNCHANGED:
                continue;
        }
        itr->second.state = PETSPELL_UNCHANGED;
    }
}

void Pet::_LoadAuras(PreparedQueryResult result, uint32 timediff)
{
    TC_LOG_DEBUG("entities.pet", "Loading auras for pet {}", GetGUID().ToString());

    if (result)
    {
        do
        {
            int32 damage[3];
            int32 baseDamage[3];
            Field* fields = result->Fetch();
            ObjectGuid caster_guid(fields[0].GetUInt64());
            // NULL guid stored - pet is the caster of the spell - see Pet::_SaveAuras
            if (!caster_guid)
                caster_guid = GetGUID();
            uint32 spellid = fields[1].GetUInt32();
            uint8 effmask = fields[2].GetUInt8();
            uint8 recalculatemask = fields[3].GetUInt8();
            uint8 stackcount = fields[4].GetUInt8();
            damage[0] = fields[5].GetInt32();
            damage[1] = fields[6].GetInt32();
            damage[2] = fields[7].GetInt32();
            baseDamage[0] = fields[8].GetInt32();
            baseDamage[1] = fields[9].GetInt32();
            baseDamage[2] = fields[10].GetInt32();
            int32 maxduration = fields[11].GetInt32();
            int32 remaintime = fields[12].GetInt32();
            uint8 remaincharges = fields[13].GetUInt8();
            float critChance = fields[14].GetFloat();
            bool applyResilience = fields[15].GetBool();

            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellid);
            if (!spellInfo)
            {
                TC_LOG_ERROR("entities.pet", "Unknown aura (spellid {}), ignore.", spellid);
                continue;
            }

            // negative effects should continue counting down after logout
            if (remaintime != -1 && (!spellInfo->IsPositive() || spellInfo->HasAttribute(SPELL_ATTR4_FADES_WHILE_LOGGED_OUT)))
            {
                if (remaintime/IN_MILLISECONDS <= int32(timediff))
                    continue;

                remaintime -= timediff*IN_MILLISECONDS;
            }

            // prevent wrong values of remaincharges
            if (spellInfo->ProcCharges)
            {
                if (remaincharges <= 0 || remaincharges > spellInfo->ProcCharges)
                    remaincharges = spellInfo->ProcCharges;
            }
            else
                remaincharges = 0;

            AuraCreateInfo createInfo(spellInfo, effmask, this);
            createInfo
                .SetCasterGUID(caster_guid)
                .SetBaseAmount(baseDamage);

            if (Aura* aura = Aura::TryCreate(createInfo))
            {
                if (!aura->CanBeSaved())
                {
                    aura->Remove();
                    continue;
                }
                aura->SetLoadedState(maxduration, remaintime, remaincharges, stackcount, recalculatemask, critChance, applyResilience, &damage[0]);
                aura->ApplyForTargets();
                TC_LOG_DEBUG("entities.pet", "Added aura spellid {}, effectmask {}", spellInfo->Id, effmask);
            }
        }
        while (result->NextRow());
    }
}

void Pet::_SaveAuras(CharacterDatabaseTransaction trans)
{
    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_AURAS);
    stmt->setUInt32(0, m_charmInfo->GetPetNumber());
    trans->Append(stmt);

    for (AuraMap::const_iterator itr = m_ownedAuras.begin(); itr != m_ownedAuras.end(); ++itr)
    {
        // check if the aura has to be saved
        if (!itr->second->CanBeSaved() || IsPetAura(itr->second))
            continue;

        Aura* aura = itr->second;

        int32 damage[MAX_SPELL_EFFECTS];
        int32 baseDamage[MAX_SPELL_EFFECTS];
        uint8 effMask = 0;
        uint8 recalculateMask = 0;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (aura->GetEffect(i))
            {
                baseDamage[i] = aura->GetEffect(i)->GetBaseAmount();
                damage[i] = aura->GetEffect(i)->GetAmount();
                effMask |= (1<<i);
                if (aura->GetEffect(i)->CanBeRecalculated())
                    recalculateMask |= (1<<i);
            }
            else
            {
                baseDamage[i] = 0;
                damage[i] = 0;
            }
        }

        // don't save guid of caster in case we are caster of the spell - guid for pet is generated every pet load, so it won't match saved guid anyways
        ObjectGuid casterGUID = (itr->second->GetCasterGUID() == GetGUID()) ? ObjectGuid::Empty : itr->second->GetCasterGUID();

        uint8 index = 0;

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_AURA);
        stmt->setUInt32(index++, m_charmInfo->GetPetNumber());
        stmt->setUInt64(index++, casterGUID.GetRawValue());
        stmt->setUInt32(index++, itr->second->GetId());
        stmt->setUInt8(index++, effMask);
        stmt->setUInt8(index++, recalculateMask);
        stmt->setUInt8(index++, itr->second->GetStackAmount());
        stmt->setInt32(index++, damage[0]);
        stmt->setInt32(index++, damage[1]);
        stmt->setInt32(index++, damage[2]);
        stmt->setInt32(index++, baseDamage[0]);
        stmt->setInt32(index++, baseDamage[1]);
        stmt->setInt32(index++, baseDamage[2]);
        stmt->setInt32(index++, itr->second->GetMaxDuration());
        stmt->setInt32(index++, itr->second->GetDuration());
        stmt->setUInt8(index++, itr->second->GetCharges());
        stmt->setFloat(index++, itr->second->GetCritChance());
        stmt->setBool (index++, itr->second->CanApplyResilience());

        trans->Append(stmt);
    }
}

bool Pet::addSpell(uint32 spellId, ActiveStates active /*= ACT_DECIDE*/, PetSpellState state /*= PETSPELL_NEW*/, PetSpellType type /*= PETSPELL_NORMAL*/)
{
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
    {
        // do pet spell book cleanup
        if (state == PETSPELL_UNCHANGED)                    // spell load case
        {
            TC_LOG_ERROR("entities.pet", "Pet::addSpell: Non-existed in SpellStore spell #{} request, deleting for all pets in `pet_spell`.", spellId);

            CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_INVALID_PET_SPELL);

            stmt->setUInt32(0, spellId);

            CharacterDatabase.Execute(stmt);
        }
        else
            TC_LOG_ERROR("entities.pet", "Pet::addSpell: Non-existed in SpellStore spell #{} request.", spellId);

        return false;
    }

    PetSpellMap::iterator itr = m_spells.find(spellId);
    if (itr != m_spells.end())
    {
        if (itr->second.state == PETSPELL_REMOVED)
            state = PETSPELL_CHANGED;
        else
        {
            if (state == PETSPELL_UNCHANGED && itr->second.state != PETSPELL_UNCHANGED)
            {
                // can be in case spell loading but learned at some previous spell loading
                itr->second.state = PETSPELL_UNCHANGED;

                if (active == ACT_ENABLED)
                    ToggleAutocast(spellInfo, true);
                else if (active == ACT_DISABLED)
                    ToggleAutocast(spellInfo, false);
            }

            return false;
        }
    }

    PetSpell newspell;
    newspell.state = state;
    newspell.type = type;

    if (active == ACT_DECIDE)                               // active was not used before, so we save it's autocast/passive state here
    {
        if (spellInfo->IsAutocastable())
            newspell.active = ACT_DISABLED;
        else
            newspell.active = ACT_PASSIVE;
    }
    else
        newspell.active = active;

    // talent: unlearn all other talent ranks (high and low)
    if (TalentSpellPos const* talentPos = GetTalentSpellPos(spellId))
    {
        if (TalentEntry const* talentInfo = sTalentStore.LookupEntry(talentPos->talent_id))
        {
            for (uint32 rankSpellId : talentInfo->SpellRank)
            {
                // skip learning spell and no rank spell case
                if (!rankSpellId || rankSpellId == spellId)
                    continue;

                // skip unknown ranks
                if (!HasSpell(rankSpellId))
                    continue;
                removeSpell(rankSpellId, false, false);
            }
        }
    }
    else if (spellInfo->IsRanked())
    {
        for (PetSpellMap::const_iterator itr2 = m_spells.begin(); itr2 != m_spells.end(); ++itr2)
        {
            if (itr2->second.state == PETSPELL_REMOVED)
                continue;

            SpellInfo const* oldRankSpellInfo = sSpellMgr->GetSpellInfo(itr2->first);

            if (!oldRankSpellInfo)
                continue;

            if (spellInfo->IsDifferentRankOf(oldRankSpellInfo))
            {
                // replace by new high rank
                if (spellInfo->IsHighRankOf(oldRankSpellInfo))
                {
                    newspell.active = itr2->second.active;

                    if (newspell.active == ACT_ENABLED)
                        ToggleAutocast(oldRankSpellInfo, false);

                    unlearnSpell(itr2->first, false, false);
                    break;
                }
                // ignore new lesser rank
                else
                    return false;
            }
        }
    }

    m_spells[spellId] = newspell;

    if (spellInfo->IsPassive() && (!spellInfo->CasterAuraState || HasAuraState(AuraStateType(spellInfo->CasterAuraState))))
        CastSpell(this, spellId, true);
    else
        m_charmInfo->AddSpellToActionBar(spellInfo);

    if (newspell.active == ACT_ENABLED)
        ToggleAutocast(spellInfo, true);

    uint32 talentCost = GetTalentSpellCost(spellId);
    if (talentCost)
    {
        int32 free_points = GetMaxTalentPointsForLevel(GetLevel());
        m_usedTalentCount += talentCost;
        // update free talent points
        free_points -= m_usedTalentCount;
        SetFreeTalentPoints(free_points > 0 ? free_points : 0);
    }
    return true;
}

bool Pet::learnSpell(uint32 spell_id)
{
    // prevent duplicated entires in spell book
    if (!addSpell(spell_id))
        return false;

    if (!m_loading)
    {
        WorldPackets::Pet::PetLearnedSpell packet;
        packet.SpellID = spell_id;
        GetOwner()->SendDirectMessage(packet.Write());
        GetOwner()->PetSpellInitialize();
    }
    return true;
}

void Pet::InitLevelupSpellsForLevel()
{
    // Classic hunter pets do not auto-learn family/level-up spells.
    // Native tame spells come from PetSpellDataId/creature default spells, and
    // additional abilities must be taught through Beast Training.
    if (getPetType() == HUNTER_PET)
        return;

    uint8 level = GetLevel();

    if (PetLevelupSpellSet const* levelupSpells = GetCreatureTemplate()->family ? sSpellMgr->GetPetLevelupSpellList(GetCreatureTemplate()->family) : nullptr)
    {
        // PetLevelupSpellSet ordered by levels, process in reversed order
        for (PetLevelupSpellSet::const_reverse_iterator itr = levelupSpells->rbegin(); itr != levelupSpells->rend(); ++itr)
        {
            // will called first if level down
            if (itr->first > level)
                unlearnSpell(itr->second, true);                 // will learn prev rank if any
            // will called if level up
            else
                learnSpell(itr->second);                        // will unlearn prev rank if any
        }
    }

    int32 petSpellsId = GetCreatureTemplate()->PetSpellDataId ? -(int32)GetCreatureTemplate()->PetSpellDataId : GetEntry();

    // default spells (can be not learned if pet level (as owner level decrease result for example) less first possible in normal game)
    if (PetDefaultSpellsEntry const* defSpells = sSpellMgr->GetPetDefaultSpellsEntry(petSpellsId))
    {
        for (uint32 spellId : defSpells->spellid)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
            if (!spellInfo)
                continue;

            // will called first if level down
            if (spellInfo->SpellLevel > level)
                unlearnSpell(spellInfo->Id, true);
            // will called if level up
            else
                learnSpell(spellInfo->Id);
        }
    }
}

bool Pet::unlearnSpell(uint32 spell_id, bool learn_prev, bool clear_ab)
{
    if (removeSpell(spell_id, learn_prev, clear_ab))
    {
        if (!m_loading)
        {
            WorldPackets::Pet::PetUnlearnedSpell packet;
            packet.SpellID = spell_id;
            GetOwner()->SendDirectMessage(packet.Write());
        }
        return true;
    }
    return false;
}

bool Pet::removeSpell(uint32 spell_id, bool learn_prev, bool clear_ab)
{
    PetSpellMap::iterator itr = m_spells.find(spell_id);
    if (itr == m_spells.end())
        return false;

    if (itr->second.state == PETSPELL_REMOVED)
        return false;

    if (itr->second.state == PETSPELL_NEW)
        m_spells.erase(itr);
    else
        itr->second.state = PETSPELL_REMOVED;

    RemoveAurasDueToSpell(spell_id);

    uint32 talentCost = GetTalentSpellCost(spell_id);
    if (talentCost > 0)
    {
        if (m_usedTalentCount > talentCost)
            m_usedTalentCount -= talentCost;
        else
            m_usedTalentCount = 0;
        // update free talent points
        int32 free_points = GetMaxTalentPointsForLevel(GetLevel()) - m_usedTalentCount;
        SetFreeTalentPoints(free_points > 0 ? free_points : 0);
    }

    if (learn_prev)
    {
        if (uint32 prev_id = sSpellMgr->GetPrevSpellInChain (spell_id))
            learnSpell(prev_id);
        else
            learn_prev = false;
    }

    // if remove last rank or non-ranked then update action bar at server and client if need
    if (clear_ab && !learn_prev && m_charmInfo->RemoveSpellFromActionBar(spell_id))
    {
        if (!m_loading)
            GetOwner()->PetSpellInitialize(); // need update action bar for last removed rank
    }

    return true;
}


namespace
{
    constexpr uint8 CLASSIC_PET_ACTIVE_SPELLS_MAX = 4;

    struct ClassicPetTrainingTemplateRow
    {
        uint32 SourceSpell = 0;
        uint32 TaughtSpell = 0;
        bool TrainerTaught = false;
        bool WildLearned = false;
        bool Enabled = false;
        uint32 Cost = 0;
    };

    std::vector<ClassicPetTrainingTemplateRow> const& GetClassicPetTrainingTemplateRows()
    {
        static bool loaded = false;
        static std::vector<ClassicPetTrainingTemplateRow> rows;

        if (loaded)
            return rows;

        loaded = true;
        rows.clear();

        QueryResult result = WorldDatabase.PQuery("SELECT source_spell, taught_spell, trainer_taught, wild_learned, enabled, cost FROM classic_pet_training_template");
        if (!result)
            return rows;

        do
        {
            Field* fields = result->Fetch();

            ClassicPetTrainingTemplateRow row;
            row.SourceSpell = fields[0].GetUInt32();
            row.TaughtSpell = fields[1].GetUInt32();
            row.TrainerTaught = fields[2].GetUInt8() != 0;
            row.WildLearned = fields[3].GetUInt8() != 0;
            row.Enabled = fields[4].GetUInt8() != 0;
            row.Cost = fields[5].GetUInt16();
            rows.push_back(row);
        }
        while (result->NextRow());

        TC_LOG_INFO("server.loading", "Loaded {} Classic pet training template rows for pet learning filters.", uint32(rows.size()));
        return rows;
    }

    bool HasClassicPetTrainingTemplateRow(uint32 sourceSpell, uint32 taughtSpell)
    {
        for (ClassicPetTrainingTemplateRow const& row : GetClassicPetTrainingTemplateRows())
        {
            if (sourceSpell && row.SourceSpell != sourceSpell)
                continue;

            if (taughtSpell && row.TaughtSpell != taughtSpell)
                continue;

            return true;
        }

        return false;
    }

    bool IsClassicPetTrainingTemplateEnabled(uint32 sourceSpell, uint32 taughtSpell, bool requireWildLearned = false, bool requireTrainerTaught = false)
    {
        for (ClassicPetTrainingTemplateRow const& row : GetClassicPetTrainingTemplateRows())
        {
            if (sourceSpell && row.SourceSpell != sourceSpell)
                continue;

            if (taughtSpell && row.TaughtSpell != taughtSpell)
                continue;

            if (!row.Enabled)
                continue;

            if (requireWildLearned && !row.WildLearned)
                continue;

            if (requireTrainerTaught && !row.TrainerTaught)
                continue;

            return true;
        }

        return false;
    }

    uint32 GetClassicPetTrainingCost(uint32 spellId)
    {
        // Training point cost comes from the classic_pet_training_template DB
        // table (the authority for this feature), not SkillLineAbility.dbc.
        // NumSkillUps is only ever populated on the client-side dbc; the
        // server's copy is stock Wrath data with the field zeroed out, which
        // previously made every pet ability train for free.
        for (ClassicPetTrainingTemplateRow const& row : GetClassicPetTrainingTemplateRows())
            if (row.TaughtSpell == spellId)
                return row.Cost;

        return 0;
    }

    uint32 GetClassicPetTrainingTaughtSpell(uint32 sourceSpellId)
    {
        SpellInfo const* sourceInfo = sSpellMgr->GetSpellInfo(sourceSpellId);
        if (!sourceInfo)
            return 0;

        for (SpellEffectInfo const& effect : sourceInfo->GetEffects())
            if ((effect.IsEffect(SPELL_EFFECT_LEARN_SPELL) || effect.IsEffect(SPELL_EFFECT_LEARN_PET_SPELL)) && effect.TriggerSpell)
                return effect.TriggerSpell;

        return 0;
    }

    uint32 ResolveClassicPetCreateSpell(uint32 createSpellId)
    {
        if (!createSpellId)
            return 0;

        if (SpellInfo const* createSpellInfo = sSpellMgr->GetSpellInfo(createSpellId))
        {
            for (SpellEffectInfo const& effect : createSpellInfo->GetEffects())
                if ((effect.IsEffect(SPELL_EFFECT_LEARN_SPELL) || effect.IsEffect(SPELL_EFFECT_LEARN_PET_SPELL)) && effect.TriggerSpell)
                    return effect.TriggerSpell;
        }

        return createSpellId;
    }

    template<typename... Args>
    void SendClassicPetDiagnostic(Player*, Args&&...)
    {
        // Diagnostics disabled. Keep this no-op wrapper so the Classic pet
        // logic can stay clean without sending in-game system messages.
    }

    bool IsClassicHunterPetNativeCreateSpellAllowed(uint32 createSpellId, uint32 petSpellId)
    {
        if (!createSpellId || !petSpellId)
            return false;

        // A wild creature can have combat-only NPC spells in creature_template
        // or CreatureSpellData. Those are not automatically Classic hunter pet
        // abilities. For hunter pets, the authoritative allow-list is the
        // Classic Beast Training template: the resolved taught pet spell must be
        // an enabled wild-learned pet ability. This rejects enemy-only spells
        // such as Rushing Charge while still accepting real native pet spells
        // stored either directly (16828) or as source/teach spells (2981 -> 16828).
        if (!IsClassicPetTrainingTemplateEnabled(0, petSpellId, true, false))
            return false;

        // If the default slot contains a source spell, require that exact source
        // row to also be enabled/wild-learned. If the default slot already
        // contains the taught pet spell directly, the taught-spell check above is
        // sufficient.
        if (createSpellId != petSpellId
            && HasClassicPetTrainingTemplateRow(createSpellId, petSpellId)
            && !IsClassicPetTrainingTemplateEnabled(createSpellId, petSpellId, true, false))
            return false;

        return true;
    }

    void GetClassicHunterPetNativeCreateSpells(CreatureTemplate const* creatureTemplate, std::vector<std::pair<uint32, uint32>>& nativeCreateSpells, Player* diagnosticPlayer = nullptr)
    {
        nativeCreateSpells.clear();

        if (!creatureTemplate)
            return;

        auto addNativeCreateSpell = [&nativeCreateSpells, creatureTemplate, diagnosticPlayer](uint32 createSpellId, char const* sourceName)
        {
            if (!createSpellId)
                return;

            SpellInfo const* createSpellInfo = sSpellMgr->GetSpellInfo(createSpellId);
            if (!createSpellInfo)
            {
                SendClassicPetDiagnostic(diagnosticPlayer, "|cffffcc00[ClassicPetDiag]|r {} entry {} references missing create spell {}.", sourceName, creatureTemplate->Entry, createSpellId);
                return;
            }

            uint32 petSpellId = ResolveClassicPetCreateSpell(createSpellId);
            if (!petSpellId)
            {
                SendClassicPetDiagnostic(diagnosticPlayer, "|cffffcc00[ClassicPetDiag]|r {} entry {} create spell {} resolved to 0.", sourceName, creatureTemplate->Entry, createSpellId);
                return;
            }

            SpellInfo const* petSpellInfo = sSpellMgr->GetSpellInfo(petSpellId);
            if (!petSpellInfo)
            {
                SendClassicPetDiagnostic(diagnosticPlayer, "|cffffcc00[ClassicPetDiag]|r {} entry {} create spell {} resolved to missing pet spell {}.", sourceName, creatureTemplate->Entry, createSpellId, petSpellId);
                return;
            }

            if (!IsClassicHunterPetNativeCreateSpellAllowed(createSpellId, petSpellId))
            {
                SendClassicPetDiagnostic(diagnosticPlayer, "|cffffcc00[ClassicPetDiag]|r {} entry {} rejected create spell {} -> pet spell {}: not enabled/wild-learned in classic_pet_training_template.", sourceName, creatureTemplate->Entry, createSpellId, petSpellId);
                return;
            }

            for (std::pair<uint32, uint32> const& existing : nativeCreateSpells)
                if (existing.second == petSpellId)
                    return;

            nativeCreateSpells.emplace_back(createSpellId, petSpellId);
            SendClassicPetDiagnostic(diagnosticPlayer, "|cff00ff00[ClassicPetDiag]|r {} entry {} accepted create spell {} -> pet spell {}.", sourceName, creatureTemplate->Entry, createSpellId, petSpellId);
        };

        // Classic hunter-pet native tame abilities must come from the raw
        // per-creature PetSpellDataId -> CreatureSpellData.dbc row only.
        // Do NOT fall back to SpellMgr's PetDefaultSpells cache here: that cache
        // may contain creature_template combat slots from the wild NPC, such as
        // raptor enemy-only Rushing Charge (6268). Those spells are valid for the
        // wild mob, but they are not hunter-pet native abilities.
        SendClassicPetDiagnostic(diagnosticPlayer, "|cff99ccff[ClassicPetDiag]|r native lookup for entry {}: PetSpellDataId={}, family={}, type={}, type_flags={}.", creatureTemplate->Entry, creatureTemplate->PetSpellDataId, creatureTemplate->family, creatureTemplate->type, creatureTemplate->type_flags);

        if (!creatureTemplate->PetSpellDataId)
        {
            SendClassicPetDiagnostic(diagnosticPlayer, "|cffff2020[ClassicPetDiag]|r entry {} has PetSpellDataId 0, so no Classic native tame spell can be read from CreatureSpellData.dbc. Refusing PetDefaultSpellsCache fallback to avoid enemy/NPC spells.", creatureTemplate->Entry);
            return;
        }

        CreatureSpellDataEntry const* spellDataEntry = sCreatureSpellDataStore.LookupEntry(creatureTemplate->PetSpellDataId);
        if (!spellDataEntry)
        {
            SendClassicPetDiagnostic(diagnosticPlayer, "|cffff2020[ClassicPetDiag]|r entry {} has PetSpellDataId {} but CreatureSpellData.dbc has no loaded row. Refusing PetDefaultSpellsCache fallback to avoid enemy/NPC spells.", creatureTemplate->Entry, creatureTemplate->PetSpellDataId);
            return;
        }

        SendClassicPetDiagnostic(diagnosticPlayer, "|cff99ccff[ClassicPetDiag]|r CreatureSpellData.dbc row {} spells: {}, {}, {}, {}.", creatureTemplate->PetSpellDataId, spellDataEntry->Spells[0], spellDataEntry->Spells[1], spellDataEntry->Spells[2], spellDataEntry->Spells[3]);

        for (uint8 i = 0; i < MAX_CREATURE_SPELL_DATA_SLOT; ++i)
            addNativeCreateSpell(spellDataEntry->Spells[i], "CreatureSpellData.dbc");
    }

    bool IsClassicPetNativeDefaultSpell(CreatureTemplate const* creatureTemplate, uint32 petSpellId)
    {
        if (!creatureTemplate || !petSpellId)
            return false;

        std::vector<std::pair<uint32, uint32>> nativeCreateSpells;
        GetClassicHunterPetNativeCreateSpells(creatureTemplate, nativeCreateSpells);

        for (std::pair<uint32, uint32> const& nativeCreateSpell : nativeCreateSpells)
            if (nativeCreateSpell.second == petSpellId)
                return true;

        return false;
    }

    bool IsClassicPetFamilyLevelupSpell(CreatureTemplate const* creatureTemplate, uint32 petSpellId)
    {
        if (!creatureTemplate || !creatureTemplate->family || !petSpellId)
            return false;

        PetLevelupSpellSet const* levelupSpells = sSpellMgr->GetPetLevelupSpellList(creatureTemplate->family);
        if (!levelupSpells)
            return false;

        for (PetLevelupSpellSet::const_iterator itr = levelupSpells->begin(); itr != levelupSpells->end(); ++itr)
            if (itr->second == petSpellId)
                return true;

        return false;
    }

    bool OwnerKnowsClassicPetTrainingSourceFor(Player* owner, uint32 taughtSpellId)
    {
        if (!owner || !taughtSpellId)
            return false;

        for (ClassicPetTrainingTemplateRow const& row : GetClassicPetTrainingTemplateRows())
        {
            if (!row.Enabled || !row.SourceSpell || row.TaughtSpell != taughtSpellId)
                continue;

            if (owner->HasSpell(row.SourceSpell))
                return true;
        }

        return false;
    }

    void GetClassicPetTrainingTaughtSpells(std::vector<uint32>& spells)
    {
        spells.clear();

        // Use the authoritative DB template, not raw SkillLineAbility.dbc.
        // The DBC can still contain stale/disabled source rows, and some
        // newly corrected teachability rows may not be represented the way the
        // learn-on-tame code expects.
        for (ClassicPetTrainingTemplateRow const& row : GetClassicPetTrainingTemplateRows())
        {
            if (!row.Enabled || !row.TaughtSpell)
                continue;

            if (std::find(spells.begin(), spells.end(), row.TaughtSpell) == spells.end())
                spells.push_back(row.TaughtSpell);
        }
    }

    bool IsClassicPetTrainingTaughtSpell(uint32 spellId)
    {
        // Disabled rows such as Cobra Reflexes must be rejected even if the pet
        // has the taught spell natively.
        return IsClassicPetTrainingTemplateEnabled(0, spellId);
    }

    bool IsSameClassicPetTrainingFamily(uint32 leftSpellId, uint32 rightSpellId)
    {
        if (!leftSpellId || !rightSpellId)
            return false;

        if (leftSpellId == rightSpellId)
            return true;

        SpellInfo const* leftInfo = sSpellMgr->GetSpellInfo(leftSpellId);
        SpellInfo const* rightInfo = sSpellMgr->GetSpellInfo(rightSpellId);
        if (!leftInfo || !rightInfo)
            return false;

        // Primary path for the Classic Beast Training port: all ranks of the
        // same pet ability have been normalized to the same SpellClassSet and
        // SpellClassMask in Spell.dbc.  This catches Charge, Bite, Claw,
        // resistances, Stamina, Armor, etc. even if spell_ranks is incomplete.
        if (leftInfo->SpellFamilyName == rightInfo->SpellFamilyName
            && !leftInfo->SpellFamilyFlags.IsEqual(0, 0, 0)
            && leftInfo->SpellFamilyFlags == rightInfo->SpellFamilyFlags)
            return true;

        // Fallback for entries that still have real rank-chain data.
        uint32 leftFirst = sSpellMgr->GetFirstSpellInChain(leftSpellId);
        uint32 rightFirst = sSpellMgr->GetFirstSpellInChain(rightSpellId);
        return leftFirst && rightFirst && leftFirst == rightFirst;
    }

    bool IsKnownClassicPetRankHigher(uint32 knownSpellId, uint32 newSpellId)
    {
        SpellInfo const* knownInfo = sSpellMgr->GetSpellInfo(knownSpellId);
        SpellInfo const* newInfo = sSpellMgr->GetSpellInfo(newSpellId);
        if (!knownInfo || !newInfo)
            return false;

        uint32 knownCost = GetClassicPetTrainingCost(knownSpellId);
        uint32 newCost = GetClassicPetTrainingCost(newSpellId);

        if (knownCost && newCost && knownCost > newCost)
            return true;

        // Growl is free at every rank, so cost alone cannot distinguish ranks.
        return knownInfo->SpellLevel > newInfo->SpellLevel;
    }

    void GetClassicPetTrainingSourceSpellsUpToKnownRank(uint32 knownTaughtSpellId, std::vector<uint32>& sourceSpells)
    {
        sourceSpells.clear();

        if (!knownTaughtSpellId)
            return;

        // Template-driven learn-on-tame.  Do not discover source spells by
        // walking SkillLineAbility.dbc here.  The DB template is the authority
        // for enabled/wild-learned state and for corrected family/rank rows.
        for (ClassicPetTrainingTemplateRow const& row : GetClassicPetTrainingTemplateRows())
        {
            if (!row.Enabled || !row.WildLearned || !row.SourceSpell || !row.TaughtSpell)
                continue;

            if (!IsSameClassicPetTrainingFamily(row.TaughtSpell, knownTaughtSpellId))
                continue;

            // If the candidate taught spell is a higher rank than the pet's
            // known native spell, do not grant it yet.  This intentionally
            // teaches all previous ranks plus the exact native rank.
            if (IsKnownClassicPetRankHigher(row.TaughtSpell, knownTaughtSpellId))
                continue;

            if (std::find(sourceSpells.begin(), sourceSpells.end(), row.SourceSpell) == sourceSpells.end())
                sourceSpells.push_back(row.SourceSpell);
        }

        std::sort(sourceSpells.begin(), sourceSpells.end(), [](uint32 left, uint32 right)
        {
            SpellInfo const* leftInfo = sSpellMgr->GetSpellInfo(left);
            SpellInfo const* rightInfo = sSpellMgr->GetSpellInfo(right);

            uint32 leftLevel = leftInfo ? leftInfo->SpellLevel : 0;
            uint32 rightLevel = rightInfo ? rightInfo->SpellLevel : 0;
            if (leftLevel != rightLevel)
                return leftLevel < rightLevel;

            return left < right;
        });
    }
}

uint32 Pet::GetClassicMaxTrainingPoints() const
{
    if (getPetType() != HUNTER_PET)
        return 0;

    // Classic formula: level * (loyalty - 1).  We intentionally force max
    // loyalty and skip the friendship system, so loyalty is always 6.
    return uint32(GetLevel()) * 5;
}

uint32 Pet::GetClassicSpentTrainingPoints() const
{
    if (getPetType() != HUNTER_PET)
        return 0;

    // Count only the highest trained rank per Classic pet ability family.
    // Do not rely only on spell_ranks here: the Classic pet data is carried by
    // SpellClassSet/SpellClassMask in Spell.dbc for many pet abilities.
    struct FamilyCost
    {
        uint32 representativeSpell;
        uint32 cost;
    };

    std::vector<FamilyCost> familyCosts;

    for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
    {
        if (itr->second.state == PETSPELL_REMOVED)
            continue;

        uint32 cost = GetClassicPetTrainingCost(itr->first);
        if (!cost)
            continue;

        bool merged = false;
        for (FamilyCost& family : familyCosts)
        {
            if (!IsSameClassicPetTrainingFamily(family.representativeSpell, itr->first))
                continue;

            if (cost > family.cost)
            {
                family.representativeSpell = itr->first;
                family.cost = cost;
            }

            merged = true;
            break;
        }

        if (!merged)
        {
            FamilyCost familyCost;
            familyCost.representativeSpell = itr->first;
            familyCost.cost = cost;
            familyCosts.push_back(familyCost);
        }
    }

    uint32 spent = 0;
    for (FamilyCost const& family : familyCosts)
        spent += family.cost;

    return spent;
}

int32 Pet::GetClassicAvailableTrainingPoints() const
{
    uint32 max = GetClassicMaxTrainingPoints();
    uint32 spent = GetClassicSpentTrainingPoints();

    return spent >= max ? 0 : int32(max - spent);
}

int32 Pet::GetTPForSpell(uint32 spellId) const
{
    uint32 baseTrainPoints = GetClassicPetTrainingCost(spellId);
    if (!baseTrainPoints)
        return 0;

    uint32 spentTrainPoints = 0;

    for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
    {
        if (itr->second.state == PETSPELL_REMOVED)
            continue;

        if (!IsSameClassicPetTrainingFamily(itr->first, spellId))
            continue;

        uint32 knownCost = GetClassicPetTrainingCost(itr->first);
        if (knownCost > spentTrainPoints)
            spentTrainPoints = knownCost;
    }

    return int32(baseTrainPoints) - int32(spentTrainPoints);
}

bool Pet::HasTPForSpell(uint32 spellId) const
{
    int32 neededTrainPoints = GetTPForSpell(spellId);
    if (neededTrainPoints <= 0)
        return neededTrainPoints == 0;

    return GetClassicAvailableTrainingPoints() >= neededTrainPoints;
}

bool Pet::CanTakeMoreActiveSpells(uint32 spellId) const
{
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
        return false;

    if (spellInfo->IsPassive())
        return true;

    uint32 activeSpellStore[CLASSIC_PET_ACTIVE_SPELLS_MAX];
    uint8 activeCount = 0;

    activeSpellStore[activeCount++] = spellId;

    for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
    {
        if (itr->second.state == PETSPELL_REMOVED)
            continue;

        SpellInfo const* knownSpellInfo = sSpellMgr->GetSpellInfo(itr->first);
        if (!knownSpellInfo || knownSpellInfo->IsPassive())
            continue;

        uint8 x;
        for (x = 0; x < activeCount; ++x)
        {
            if (IsSameClassicPetTrainingFamily(itr->first, activeSpellStore[x]))
                break;
        }

        if (x == activeCount)
        {
            if (activeCount >= CLASSIC_PET_ACTIVE_SPELLS_MAX)
                return false;

            activeSpellStore[activeCount++] = itr->first;
        }
    }

    return true;
}

bool Pet::LearnClassicPetSpell(uint32 spellId)
{
    if (getPetType() != HUNTER_PET)
        return learnSpell(spellId);

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
        return false;

    // If this taught spell exists in the Classic Beast Training template but is
    // disabled there, reject it even if DBC still contains a stale source row.
    if (HasClassicPetTrainingTemplateRow(0, spellId) && !IsClassicPetTrainingTemplateEnabled(0, spellId))
        return false;

    if (!CanTakeMoreActiveSpells(spellId))
        return false;

    if (spellInfo->SpellLevel > GetLevel())
        return false;

    std::vector<uint32> lowerRanksToRemove;

    for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
    {
        if (itr->second.state == PETSPELL_REMOVED)
            continue;

        if (!IsSameClassicPetTrainingFamily(itr->first, spellId))
            continue;

        if (itr->first == spellId)
            return true;

        // Do not let training a lower rank replace a higher rank already known.
        if (IsKnownClassicPetRankHigher(itr->first, spellId))
            return false;

        lowerRanksToRemove.push_back(itr->first);
    }

    if (!HasTPForSpell(spellId))
        return false;

    if (!learnSpell(spellId))
        return false;

    // Classic pet training rank-up behavior: the newly trained rank replaces
    // lower ranks of the same ability.  This prevents duplicate Charge/Growl/
    // resistance/etc. buttons in the pet spellbook and pet action bar.
    for (uint32 oldSpellId : lowerRanksToRemove)
        unlearnSpell(oldSpellId, false);

    if (Player* owner = GetOwner())
    {
        owner->PetSpellInitialize();
        owner->UpdateClassicPetTrainingSkillPoints();
    }

    return true;
}

void Pet::CheckLearning(uint32 spellId)
{
    // BarracksPlus Classic pet learning is intentionally immediate on tame/load.
    // Keep this hook as a safety net for older m_teachspells state, but do not
    // require the pet to repeatedly use the ability.
    if (getPetType() != HUNTER_PET)
        return;

    TeachOwnerClassicPetTrainingFromKnownSpell(spellId);

    if (m_teachspells.empty())
        return;

    Player* owner = GetOwner();
    if (!owner)
        return;

    TeachSpellMap::iterator itr = m_teachspells.find(spellId);
    if (itr == m_teachspells.end())
        return;

    uint32 sourceSpellId = itr->second;
    if (sourceSpellId
        && IsClassicPetTrainingTemplateEnabled(sourceSpellId, spellId, true, false)
        && !owner->HasSpell(sourceSpellId))
        owner->LearnSpell(sourceSpellId, false);

    m_teachspells.erase(itr);
}

void Pet::TeachOwnerClassicPetTrainingFromKnownSpell(uint32 taughtSpellId)
{
    if (getPetType() != HUNTER_PET)
        return;

    Player* owner = GetOwner();
    if (!owner || owner->GetClass() != CLASS_HUNTER)
        return;

    if (!IsClassicPetTrainingTaughtSpell(taughtSpellId))
        return;

    // Taming/backfill only teaches hunter catalog entries for enabled
    // wild-learned rows.  Trainer-taught-only or disabled rows must not be
    // learned from native pet spells.
    if (!IsClassicPetTrainingTemplateEnabled(0, taughtSpellId, true, false))
        return;

    std::vector<uint32> sourceSpells;
    GetClassicPetTrainingSourceSpellsUpToKnownRank(taughtSpellId, sourceSpells);

    for (uint32 sourceSpellId : sourceSpells)
    {
        if (!sourceSpellId || owner->HasSpell(sourceSpellId))
            continue;

        owner->LearnSpell(sourceSpellId, false);
        SendClassicPetDiagnostic(owner, "|cff00ff00[ClassicPetDiag]|r hunter learned Beast Training source spell {} from pet spell {}.", sourceSpellId, taughtSpellId);
    }
}

void Pet::TeachOwnerClassicPetTrainingFromKnownSpells()
{
    if (getPetType() != HUNTER_PET)
        return;

    std::vector<uint32> knownPetSpells;
    knownPetSpells.reserve(m_spells.size());

    for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
    {
        if (itr->second.state == PETSPELL_REMOVED)
            continue;

        knownPetSpells.push_back(itr->first);
    }

    for (uint32 spellId : knownPetSpells)
        TeachOwnerClassicPetTrainingFromKnownSpell(spellId);
}

void Pet::TeachOwnerClassicPetTrainingFromDefaultSpells()
{
    if (getPetType() != HUNTER_PET)
        return;

    CreatureTemplate const* creatureTemplate = GetCreatureTemplate();
    if (!creatureTemplate)
        return;

    std::vector<std::pair<uint32, uint32>> nativeCreateSpells;
    GetClassicHunterPetNativeCreateSpells(creatureTemplate, nativeCreateSpells, GetOwner());

    for (std::pair<uint32, uint32> const& nativeCreateSpell : nativeCreateSpells)
    {
        // This method is also called during pet load as a backfill step. If an
        // earlier broken tame saved the pet without its real native ability, add
        // that native spell now as long as it still passes the Classic allow-list.
        if (!HasSpell(nativeCreateSpell.second))
            addSpell(nativeCreateSpell.second);

        TeachOwnerClassicPetTrainingFromKnownSpell(nativeCreateSpell.second);
    }
}

void Pet::CleanupClassicHunterPetLevelupSpells()
{
    if (getPetType() != HUNTER_PET)
        return;

    Player* owner = GetOwner();
    CreatureTemplate const* creatureTemplate = GetCreatureTemplate();
    if (!creatureTemplate)
        return;

    std::vector<uint32> spellsToRemove;

    for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
    {
        if (itr->second.state == PETSPELL_REMOVED)
            continue;

        uint32 spellId = itr->first;

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo)
        {
            spellsToRemove.push_back(spellId);
            continue;
        }

        // Enemy-only active creature spells must never persist in a Classic
        // hunter pet spellbook. Keep generic/system passives, but remove
        // disabled Classic pet-template rows and non-template active spells.
        if (!IsClassicPetTrainingTaughtSpell(spellId))
        {
            if (HasClassicPetTrainingTemplateRow(0, spellId) || !spellInfo->IsPassive())
                spellsToRemove.push_back(spellId);

            continue;
        }

        if (!IsClassicPetFamilyLevelupSpell(creatureTemplate, spellId))
            continue;

        if (IsClassicPetNativeDefaultSpell(creatureTemplate, spellId))
            continue;

        // If the hunter actually knows the matching Beast Training source spell,
        // the pet may legally know this ability because the player trained it.
        if (OwnerKnowsClassicPetTrainingSourceFor(owner, spellId))
            continue;

        spellsToRemove.push_back(spellId);
    }

    for (uint32 spellId : spellsToRemove)
        unlearnSpell(spellId, false, true);

    if (!spellsToRemove.empty())
        SendClassicPetDiagnostic(owner, "|cffffcc00[ClassicPetDiag]|r removed {} invalid/Wrath family spell(s) from hunter pet {} ({}) during Classic pet cleanup.", uint32(spellsToRemove.size()), GetName(), GetEntry());
}

void Pet::CleanupActionBar()
{
    for (uint8 i = 0; i < MAX_UNIT_ACTION_BAR_INDEX; ++i)
        if (UnitActionBarEntry const* ab = m_charmInfo->GetActionBarEntry(i))
            if (ab->GetAction() && ab->IsActionBarForSpell())
            {
                if (!HasSpell(ab->GetAction()))
                    m_charmInfo->SetActionBar(i, 0, ACT_PASSIVE);
                else if (ab->GetType() == ACT_ENABLED)
                {
                    if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(ab->GetAction()))
                        ToggleAutocast(spellInfo, true);
                }
            }
}

void Pet::InitPetCreateSpells()
{
    m_charmInfo->InitPetActionBar();
    m_spells.clear();
    m_teachspells.clear();

    LearnPetPassives();

    if (getPetType() == HUNTER_PET)
    {
        CreatureTemplate const* creatureTemplate = GetCreatureTemplate();

        std::vector<std::pair<uint32, uint32>> nativeCreateSpells;
        GetClassicHunterPetNativeCreateSpells(creatureTemplate, nativeCreateSpells, GetOwner());

        for (std::pair<uint32, uint32> const& nativeCreateSpell : nativeCreateSpells)
        {
            uint32 createSpellId = nativeCreateSpell.first;
            uint32 petSpellId = nativeCreateSpell.second;

            // Classic 1.12 native pet abilities come from per-creature native
            // spell data, then are filtered through classic_pet_training_template.
            // This allows Claw/Bite/etc. where Classic data says the beast has
            // them, but rejects enemy-only mob abilities such as Rushing Charge.
            addSpell(petSpellId);

            // BarracksPlus teaches immediately on tame/load: if the native pet
            // knows rank N, the hunter learns the corresponding Beast Training
            // source spell for rank N and prior ranks.
            TeachOwnerClassicPetTrainingFromKnownSpell(petSpellId);

            SendClassicPetDiagnostic(GetOwner(), "|cff00ff00[ClassicPetDiag]|r added native pet spell {} from create/default spell {} for pet entry {}.", petSpellId, createSpellId, GetEntry());
        }

        if (nativeCreateSpells.empty() && creatureTemplate && creatureTemplate->PetSpellDataId)
            SendClassicPetDiagnostic(GetOwner(), "|cffff2020[ClassicPetDiag]|r hunter pet entry {} has PetSpellDataId {} but no enabled wild-learned Classic pet ability passed the native-spell filter.", GetEntry(), creatureTemplate->PetSpellDataId);
    }
    else
        InitLevelupSpellsForLevel();

    CastPetAuras(false);
}

bool Pet::resetTalents()
{
    Player* player = GetOwner();

    if (getPetType() == HUNTER_PET)
    {
        std::vector<uint32> spellsToRemove;
        for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end(); ++itr)
        {
            if (itr->second.state == PETSPELL_REMOVED)
                continue;

            // Classic pet untraining must only remove Beast Training abilities:
            // the actual taught pet spells triggered by SkillLine 261 source
            // spells.  Do not remove generic/system pet passives such as
            // "Tamed Pet Passive (DND)" just because they are passive, free,
            // have a SkillLineAbility row, or appear in pet talent DBC data.
            if (IsClassicPetTrainingTaughtSpell(itr->first))
                spellsToRemove.push_back(itr->first);
        }

        for (uint32 spellId : spellsToRemove)
            unlearnSpell(spellId, false);

        SetFreeTalentPoints(0);

        if (!m_loading)
        {
            player->PetSpellInitialize();
            player->UpdateClassicPetTrainingSkillPoints();
        }

        return !spellsToRemove.empty();
    }

    // not need after this call
    if (player->HasAtLoginFlag(AT_LOGIN_RESET_PET_TALENTS))
        player->RemoveAtLoginFlag(AT_LOGIN_RESET_PET_TALENTS, true);

    CreatureTemplate const* ci = GetCreatureTemplate();
    if (!ci)
        return false;
    // Check pet talent type
    CreatureFamilyEntry const* pet_family = sCreatureFamilyStore.LookupEntry(ci->family);
    if (!pet_family || pet_family->PetTalentType < 0)
        return false;

    uint8 level = GetLevel();
    uint32 talentPointsForLevel = GetMaxTalentPointsForLevel(level);

    if (m_usedTalentCount == 0)
    {
        SetFreeTalentPoints(talentPointsForLevel);
        return false;
    }

    for (uint32 i = 0; i < sTalentStore.GetNumRows(); ++i)
    {
        TalentEntry const* talentInfo = sTalentStore.LookupEntry(i);

        if (!talentInfo)
            continue;

        TalentTabEntry const* talentTabInfo = sTalentTabStore.LookupEntry(talentInfo->TabID);

        if (!talentTabInfo)
            continue;

        // unlearn only talents for pets family talent type
        if (!((1 << pet_family->PetTalentType) & talentTabInfo->PetTalentMask))
            continue;

        for (uint32 talentSpellId : talentInfo->SpellRank)
        {
            for (PetSpellMap::const_iterator itr = m_spells.begin(); itr != m_spells.end();)
            {
                if (itr->second.state == PETSPELL_REMOVED)
                {
                    ++itr;
                    continue;
                }
                // remove learned spells (all ranks)
                uint32 itrFirstId = sSpellMgr->GetFirstSpellInChain(itr->first);

                // unlearn if first rank is talent or learned by talent
                if (itrFirstId == talentSpellId || sSpellMgr->IsSpellLearnToSpell(talentSpellId, itrFirstId))
                {
                    unlearnSpell(itr->first, false);
                    itr = m_spells.begin();
                    continue;
                }
                else
                    ++itr;
            }
        }
    }

    SetFreeTalentPoints(talentPointsForLevel);

    if (!m_loading)
        player->PetSpellInitialize();
    return true;
}

void Pet::resetTalentsForAllPetsOf(Player* owner, Pet* onlinePet /*= nullptr*/)
{
    // not need after this call
    if (owner->HasAtLoginFlag(AT_LOGIN_RESET_PET_TALENTS))
        owner->RemoveAtLoginFlag(AT_LOGIN_RESET_PET_TALENTS, true);

    // reset for online
    if (onlinePet)
        onlinePet->resetTalents();

    PetStable* petStable = owner->GetPetStable();
    if (!petStable)
        return;

    std::unordered_set<uint32> petIds;
    if (petStable->CurrentPet)
        petIds.insert(petStable->CurrentPet->PetNumber);

    for (Optional<PetStable::PetInfo> const& stabledPet : petStable->StabledPets)
        if (stabledPet)
            petIds.insert(stabledPet->PetNumber);

    for (PetStable::PetInfo const& unslottedPet : petStable->UnslottedPets)
        petIds.insert(unslottedPet.PetNumber);

    // now need only reset for offline pets (all pets except online case)
    if (onlinePet)
        petIds.erase(onlinePet->GetCharmInfo()->GetPetNumber());

    // no offline pets
    if (petIds.empty())
        return;

    bool need_comma = false;
    std::ostringstream ss;
    ss << "DELETE FROM pet_spell WHERE guid IN (";

    for (uint32 id : petIds)
    {
        if (need_comma)
            ss << ',';

        ss << id;

        need_comma = true;
    }

    std::vector<uint32> classicPetTrainingTaughtSpells;
    GetClassicPetTrainingTaughtSpells(classicPetTrainingTaughtSpells);
    if (classicPetTrainingTaughtSpells.empty())
        return;

    ss << ") AND spell IN (";

    need_comma = false;
    for (uint32 spell : classicPetTrainingTaughtSpells)
    {
        if (need_comma)
            ss << ',';

        ss << spell;

        need_comma = true;
    }

    ss << ')';

    CharacterDatabase.Execute(ss.str().c_str());
}

void Pet::InitTalentForLevel()
{
    if (getPetType() == HUNTER_PET)
    {
        m_usedTalentCount = 0;
        SetFreeTalentPoints(0);

        if (!m_loading)
            GetOwner()->SendTalentsInfoData(true);

        return;
    }

    uint8 level = GetLevel();
    uint32 talentPointsForLevel = GetMaxTalentPointsForLevel(level);
    // Reset talents in case low level (on level down) or wrong points for level (hunter can unlearn TP increase talent)
    if (talentPointsForLevel == 0 || m_usedTalentCount > talentPointsForLevel)
        resetTalents(); // Remove all talent points

    SetFreeTalentPoints(talentPointsForLevel - m_usedTalentCount);

    if (!m_loading)
        GetOwner()->SendTalentsInfoData(true);
}

uint8 Pet::GetMaxTalentPointsForLevel(uint8 level) const
{
    if (getPetType() == HUNTER_PET)
        return 0;

    uint8 points = (level >= 20) ? ((level - 16) / 4) : 0;
    // Mod points from owner SPELL_AURA_MOD_PET_TALENT_POINTS
    points += GetOwner()->GetTotalAuraModifier(SPELL_AURA_MOD_PET_TALENT_POINTS);
    return points;
}

void Pet::ToggleAutocast(SpellInfo const* spellInfo, bool apply)
{
    ASSERT(spellInfo);

    if (!spellInfo->IsAutocastable())
        return;

    PetSpellMap::iterator itr = m_spells.find(spellInfo->Id);
    if (itr == m_spells.end())
        return;

    auto autospellItr = std::find(m_autospells.begin(), m_autospells.end(), spellInfo->Id);

    if (apply)
    {
        if (autospellItr == m_autospells.end())
        {
            m_autospells.push_back(spellInfo->Id);

            if (itr->second.active != ACT_ENABLED)
            {
                itr->second.active = ACT_ENABLED;
                if (itr->second.state != PETSPELL_NEW)
                    itr->second.state = PETSPELL_CHANGED;
            }
        }
    }
    else
    {
        if (autospellItr != m_autospells.end())
        {
            m_autospells.erase(autospellItr);

            if (itr->second.active != ACT_DISABLED)
            {
                itr->second.active = ACT_DISABLED;
                if (itr->second.state != PETSPELL_NEW)
                    itr->second.state = PETSPELL_CHANGED;
            }
        }
    }
}

bool Pet::IsPermanentPetFor(Player* owner) const
{
    switch (getPetType())
    {
        case SUMMON_PET:
            switch (owner->GetClass())
            {
                case CLASS_WARLOCK:
                    return GetCreatureTemplate()->type == CREATURE_TYPE_DEMON;
                case CLASS_DEATH_KNIGHT:
                    return GetCreatureTemplate()->type == CREATURE_TYPE_UNDEAD;
                default:
                    return false;
            }
        case HUNTER_PET:
            return true;
        default:
            return false;
    }
}

bool Pet::Create(ObjectGuid::LowType guidlow, Map* map, uint32 phaseMask, uint32 Entry, uint32 petId)
{
    ASSERT(map);
    SetMap(map);

    SetPhaseMask(phaseMask, false);
    Object::_Create(guidlow, petId, HighGuid::Pet);

    m_originalEntry = Entry;

    if (!InitEntry(Entry))
        return false;

    // Force regen flag for player pets, just like we do for players themselves
    SetUnitFlag2(UNIT_FLAG2_REGENERATE_POWER);
    SetSheath(SHEATH_STATE_MELEE);

    GetThreatManager().Initialize();

    return true;
}

bool Pet::HasSpell(uint32 spell) const
{
    PetSpellMap::const_iterator itr = m_spells.find(spell);
    return itr != m_spells.end() && itr->second.state != PETSPELL_REMOVED;
}

// Get all passive spells in our skill line
void Pet::LearnPetPassives()
{
    CreatureTemplate const* cInfo = GetCreatureTemplate();
    if (!cInfo)
        return;

    CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cInfo->family);
    if (!cFamily)
        return;

    PetFamilySpellsStore::const_iterator petStore = sPetFamilySpellsStore.find(cFamily->ID);
    if (petStore != sPetFamilySpellsStore.end())
    {
        // For general hunter pets skill 270
        // Passive 01~10, Passive 00 (20782, not used), Ferocious Inspiration (34457)
        // Scale 01~03 (34902~34904, bonus from owner, not used)

        for (uint32 spellId : petStore->second)
            addSpell(spellId, ACT_DECIDE, PETSPELL_NEW, PETSPELL_FAMILY);
    }
}

void Pet::CastPetAuras(bool current)
{
    Player* owner = GetOwner();

    if (!IsPermanentPetFor(owner))
        return;

    for (auto itr = owner->m_petAuras.begin(); itr != owner->m_petAuras.end();)
    {
        PetAura const* pa = *itr;
        ++itr;

        if (!current && pa->IsRemovedOnChangePet())
            owner->RemovePetAura(pa);
        else
            CastPetAura(pa);
    }
}

void Pet::CastPetAura(PetAura const* aura)
{
    uint32 auraId = aura->GetAura(GetEntry());
    if (!auraId)
        return;

    CastSpellExtraArgs args;
    args.TriggerFlags = TRIGGERED_FULL_MASK;

    if (auraId == 35696)                                      // Demonic Knowledge
        args.AddSpellMod(SPELLVALUE_BASE_POINT0, CalculatePct(aura->GetDamage(), GetStat(STAT_STAMINA) + GetStat(STAT_INTELLECT)));

    CastSpell(this, auraId, args);
}

bool Pet::IsPetAura(Aura const* aura)
{
    Player* owner = GetOwner();

    // if the owner has that pet aura, return true
    for (PetAura const* petAura : owner->m_petAuras)
        if (petAura->GetAura(GetEntry()) == aura->GetId())
            return true;

    return false;
}

void Pet::learnSpellHighRank(uint32 spellid)
{
    learnSpell(spellid);

    if (uint32 next = sSpellMgr->GetNextSpellInChain(spellid))
        learnSpellHighRank(next);
}

void Pet::SynchronizeLevelWithOwner()
{
    Player* owner = GetOwner();

    switch (getPetType())
    {
        // always same level
        case SUMMON_PET:
        case HUNTER_PET:
            GivePetLevel(owner->GetLevel());
            break;
        default:
            break;
    }
}

Player* Pet::GetOwner() const
{
    return Minion::GetOwner()->ToPlayer();
}

float Pet::GetNativeObjectScale() const
{
    CreatureFamilyEntry const* creatureFamily = sCreatureFamilyStore.LookupEntry(GetCreatureTemplate()->family);
    if (creatureFamily && creatureFamily->MinScale > 0.0f && getPetType() == HUNTER_PET)
    {
        float scale;
        if (GetLevel() >= creatureFamily->MaxScaleLevel)
            scale = creatureFamily->MaxScale;
        else if (GetLevel() <= creatureFamily->MinScaleLevel)
            scale = creatureFamily->MinScale;
        else
            scale = creatureFamily->MinScale + float(GetLevel() - creatureFamily->MinScaleLevel) / creatureFamily->MaxScaleLevel * (creatureFamily->MaxScale - creatureFamily->MinScale);

        return scale;
    }

    return Guardian::GetNativeObjectScale();
}

void Pet::SetDisplayId(uint32 modelId)
{
    Guardian::SetDisplayId(modelId);

    if (!isControlled())
        return;

    if (GetOwner()->GetGroup())
        GetOwner()->SetGroupUpdateFlag(GROUP_UPDATE_FLAG_PET_MODEL_ID);
}

std::string Pet::GenerateActionBarData() const
{
    std::ostringstream oss;

    for (uint32 i = ACTION_BAR_INDEX_START; i < ACTION_BAR_INDEX_END; ++i)
    {
        oss << uint32(m_charmInfo->GetActionBarEntry(i)->GetType()) << ' '
            << uint32(m_charmInfo->GetActionBarEntry(i)->GetAction()) << ' ';
    }

    return oss.str();
}

std::string Pet::GetDebugInfo() const
{
    std::stringstream sstr;
    sstr << Guardian::GetDebugInfo() << "\n"
        << std::boolalpha
        << "PetType: " << std::to_string(getPetType()) << " "
        << "PetNumber: " << m_charmInfo->GetPetNumber();
    return sstr.str();
}
