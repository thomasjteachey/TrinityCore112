// The sky over some of the tales, their music, and a ghost or two. Included by custom_tales.cpp.
//
// Few have one, and on purpose: most of what bots get up to is better in plain daylight,
// where it looks as if it were really happening. It is for the ones whose own words already
// say that the light has changed. And never to point: a sky says what kind of a tale it is,
// the same one whether or not somebody is on to it, and nothing about what is hidden there.
//
// It is over the person and whoever stands by, as long as the tale is in one of its phases,
// and comes off by itself with everything else that can happen to them (custom_atmosphere.h).

    constexpr uint32 While(std::initializer_list<Phase> phases)
    {
        uint32 mask = 0;
        for (Phase const phase : phases)
            mask |= 1u << uint32(phase);
        return mask;
    }

    constexpr uint32 THROUGHOUT = While({ Phase::Play, Phase::Ask, Phase::Fight, Phase::Spar, Phase::Kneel, Phase::Flee });
    constexpr uint32 BLOWS = While({ Phase::Fight, Phase::Kneel });

    struct Setting
    {
        Tale What;
        uint32 Phases;
        uint32 Light;
        uint32 Music;
        uint32 InMs;
        int16 Story = -1;               // only in this one of its stories
        uint32 Look = 0;                // on the cast
    };

    Setting const* SettingOf(Scene const& scene)
    {
        static Setting const settings[] =
        {
            // You hear it long before you see it: it gets dim, and something is playing somewhere.
            { Tale::Whisperer,  THROUGHOUT, 584, 5174, 9000 },
            // Two little girls where there was nobody. One can nearly see the grass through them.
            { Tale::Sisters,    THROUGHOUT, 584, 5037, 5000, -1, Atmosphere::LOOK_GHOST },
            // Something in the trees is taking them.
            { Tale::Trophy,     THROUGHOUT, 0, 6074, 0 },
            // And still is, when they have gone after it.
            { Tale::Hunt,       THROUGHOUT, 0, 6074, 0 },
            // Three people under a gallows, and the sun going down behind it.
            { Tale::Witness,    THROUGHOUT, 455, 9781, 7000, 2 },
            // "The hour of twilight is NOW!"
            { Tale::Cultist,    BLOWS, 643, 6075, 1500 },
            // One against three.
            { Tale::LastStand,  While({ Phase::Spar, Phase::Fight }), 0, 6262, 0 },
            // Somebody at a stone, who thinks that nobody is there.
            { Tale::Grave,      While({ Phase::Play, Phase::Ask }), 0, 9781, 0 },
            // It is a fish, and it gets the whole service.
            { Tale::Funeral,    While({ Phase::Play, Phase::Ask }), 0, 9780, 0 },
            // "The view, and the evening sun on it."
            { Tale::Gentleman,  While({ Phase::Play }), 455, 0, 7000, 2 },
        };
        for (Setting const& setting : settings)
            if (setting.What == scene.What && (setting.Phases & (1u << uint32(scene.Now))) && (setting.Story < 0 || setting.Story == scene.Story))
                return &setting;
        return nullptr;
    }

    // Over them and whoever is beside them.
    void Sky(Scene& scene, Atmosphere::Mood const& mood, uint32 seconds)
    {
        Player* person = PersonOf(scene);
        if (!person)
            return;
        if (!scene.Sky)
            scene.Sky = Atmosphere::NewOwner();
        ForAudience(person, [&scene, &mood, seconds](Player* one)
        {
            if (!Atmosphere::IsOver(one->GetGUID(), scene.Sky))
                Atmosphere::Put(one, scene.Sky, mood, seconds);
        });
    }

    void ClearSky(Scene& scene)
    {
        if (scene.Sky)
            Atmosphere::LiftAll(scene.Sky);
        scene.Sky = 0;
        if (scene.Looks)
            for (Actor const& actor : scene.Cast)
                if (Player* bot = Find(actor.Guid))
                    Atmosphere::TakeOff(bot, Atmosphere::Look(scene.Looks));
        scene.Looks = 0;
    }

    // Every tick: what its phase looks like.
    void TickSky(Scene& scene, Player* person)
    {
        Setting const* setting = SettingOf(scene);
        if (!setting)
        {
            // One that a beat asked for runs its own time.
            if (!scene.OwnSky && (scene.Sky || scene.Looks))
                ClearSky(scene);
            return;
        }
        Player* lead = BotOf(scene, Voice(scene));
        if (!lead || lead->GetMap() != person->GetMap() || lead->GetDistance(person) > 90.0f)
            return;
        Atmosphere::Mood mood;
        mood.Light = setting->Light;
        mood.Music = setting->Music;
        mood.InMs = setting->InMs;
        mood.OutMs = 5000;
        Sky(scene, mood, 10 * MINUTE);
        if (setting->Look && !scene.Looks)
        {
            scene.Looks = setting->Look;
            for (size_t i = 0; i < scene.Cast.size(); ++i)
                if (Player* bot = BotOf(scene, i))
                    Atmosphere::Wear(bot, Atmosphere::Look(setting->Look), 10 * MINUTE);
        }
    }

    // How deep it goes: the color of the whole world, while its face is changing.
    void PillsSky(Scene& scene)
    {
        Atmosphere::Mood mood;
        mood.Light = 519;
        mood.InMs = 600;
        mood.OutMs = 1200;
        scene.OwnSky = true;
        Sky(scene, mood, 20);
    }
