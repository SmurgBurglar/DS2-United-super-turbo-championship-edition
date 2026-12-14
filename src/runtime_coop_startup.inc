// Dead Space 2 United by Richard Hafer.
// Co-op runtime installation and post-install initialization.

bool Install(FILE* log, const std::string& ini) {
    char env[512]{};   // eight players: seven peers of 16 characters each, plus port and machine
    const bool fromEnvironment = GetEnvironmentVariableA("DS2COOP", env, sizeof(env)) > 0;
    fromEnvironmentRole = fromEnvironment;
    enabled = fromEnvironment || GetPrivateProfileIntA("Coop", "Enabled", 0, ini.c_str()) != 0;
    if (!enabled) return false;
    requirePeerReady = GetPrivateProfileIntA("Coop", "RequirePeerReady", 0, ini.c_str()) != 0;
    checkEnemyTemplates = GetPrivateProfileIntA("Coop", "CheckEnemyTemplates", 0, ini.c_str()) != 0;
    hostNPCs = GetPrivateProfileIntA("Coop", "HostNPCs", 0, ini.c_str()) != 0;
    npcs::enabled = hostNPCs;
    npcs::scriptedLocal = GetPrivateProfileIntA("Coop", "ScriptedSpawnsLocal", 1, ini.c_str()) != 0;
    npcs::scriptedWindowMs = static_cast<DWORD>(GetPrivateProfileIntA("Coop", "ScriptedSpawnWindowMs", 3000, ini.c_str()));
    std::fprintf(log, "coop scripted_spawns_local=%d window_ms=%lu (a client spawns a sequence's actor itself)\n",
                 npcs::scriptedLocal ? 1 : 0, static_cast<unsigned long>(npcs::scriptedWindowMs));
    npcs::neutralsLocal = GetPrivateProfileIntA("Coop", "NeutralNPCsLocal", 0, ini.c_str()) != 0;
    npcs::pairDefenderFix = GetPrivateProfileIntA("Coop", "PairDefenderWaitFix", 1, ini.c_str()) != 0;
    npcs::ghostOcclusion = GetPrivateProfileIntA("Coop", "GhostOcclusion", 0, ini.c_str());
    std::fprintf(log, "coop ghost_occlusion=%d (1: ghost NPCs test sound occlusion by line of sight only, 2: never occluded)\n", npcs::ghostOcclusion);
    std::fprintf(log, "coop neutral_npcs_local=%d (1: every machine keeps its own NeutralNPCs and the host does not ghost them)\n", npcs::neutralsLocal ? 1 : 0);
    {
        char list[256]{};
        GetPrivateProfileStringA("Coop", "LocalNPCClasses", "", list, sizeof(list), ini.c_str());
        char* next = nullptr;
        for (char* token = strtok_s(list, ",; ", &next); token; token = strtok_s(nullptr, ",; ", &next)) {
            bool known = false;
            for (auto& c : npcs::localClasses) if (_stricmp(c.name, token) == 0) { c.on = true; known = true; }
            if (!known) std::fprintf(log, "coop local_npc_classes: unknown class '%s' ignored\n", token);
        }
        for (const auto& c : npcs::localClasses)
            std::fprintf(log, "coop local_npc_class %s=%d (1: every machine spawns and runs its own, the host does not ghost it)\n", c.name, c.on ? 1 : 0);
        hits::nicoleShared = npcs::localClasses[0].on;
        npcs::botFilter = GetPrivateProfileIntA("Bot", "Enabled", 0, ini.c_str()) != 0 && GetPrivateProfileIntA("Bot", "NicoleIgnoresBots", 0, ini.c_str()) != 0;
        std::fprintf(log, "coop nicole_ignores_bots=%d (Nicole never takes a bot as her target: her only attack is a grab the bots refuse)\n",
                     npcs::botFilter ? 1 : 0);
        npcs::InstallLocalTargetFilter(log);
    }
    npcs::InstallNearestTarget(log, ini);
    npcs::hideGhostTwins = GetPrivateProfileIntA("Coop", "HideNeutralGhostTwins", 0, ini.c_str()) != 0;
    std::fprintf(log, "coop hide_neutral_ghost_twins=%d (a client hides the host's NeutralNPC ghost while it has its own copy)\n", npcs::hideGhostTwins ? 1 : 0);
    if (hostNPCs) {
        if (!GetPrivateProfileIntA("Coop", "MPUniformStreams", 0, ini.c_str()) ||
            GetPrivateProfileIntA("Coop", "SyncAllObjects", 0, ini.c_str())) {
            std::fprintf(log, "coop HostNPCs requires MPUniformStreams=1, SyncAllObjects=0; not installed\n");
            return false;
        }
        checkEnemyTemplates = true;
    }
    templates::enabled = checkEnemyTemplates;
    if (checkEnemyTemplates) requirePeerReady = true;
    std::fprintf(log, "coop enemy_template_check=%d capacity=64 reply_ttl_ms=2000\n", checkEnemyTemplates);
    peerReadiness.token = GetTickCount() ^ (GetCurrentProcessId() * 2654435761U);
    if (!peerReadiness.token) peerReadiness.token = 1;
    std::fprintf(log, "coop readiness protocol=1 required=%d token=%08X timeout_ms=3000\n", requirePeerReady, peerReadiness.token);
    // Suit replication. Shares the readiness token so the receiver can pin the
    // source. Only useful together with the uniform module, which does the
    // actual dressing; this flag just enables the transport.
    suitSync = GetPrivateProfileIntA("Coop", "SuitSync", 0, ini.c_str()) != 0;
    if (suitSync && !GetPrivateProfileIntA("Coop", "MPUniformStreams", 0, ini.c_str())) {
        std::fprintf(log, "coop suit_sync requires MPUniformStreams=1; disabled\n");
        suitSync = false;
    }
    suitSender.token = peerReadiness.token;
    std::fprintf(log, "coop suit_sync=%d\n", suitSync);
    // Loadout replication: transport and diagnostics only. Provisioning a
    // missing weapon through RequisitionGun is a separate, later step.
    loadoutSync = GetPrivateProfileIntA("Coop", "LoadoutSync", 0, ini.c_str()) != 0;
    loadoutSender.token = peerReadiness.token;
    std::fprintf(log, "coop loadout_sync=%d slots<=%u\n", loadoutSync, coop_loadout::kMaxSlots);
    // Needs the loadout transport: it arms a ghost from what that ghost's owner
    // carries. (This assignment was missing once; ProvisionWeapons=1 then did
    // nothing and the report said provision=0.)
    provisionWeapons = loadoutSync &&
                       GetPrivateProfileIntA("Coop", "ProvisionWeapons", 0, ini.c_str()) != 0;
    provisionCreate = provisionWeapons &&
                      GetPrivateProfileIntA("Coop", "ProvisionCreate", 0, ini.c_str()) != 0;
    ghostGunReequip = GetPrivateProfileIntA("Coop", "GhostGunReequip", 0, ini.c_str()) != 0;
    std::fprintf(log, "coop ghost_gun_reequip=%d (a ghost with empty hands is handed its last weapon again; needs GhostWeaponProbe=1)\n", ghostGunReequip ? 1 : 0);
    std::fprintf(log, "coop weapon_provision=%d create=%d requisition=%08X quartermaster=%08X\n",
                 provisionWeapons, provisionCreate, static_cast<unsigned>(base + kRequisitionGun),
                 static_cast<unsigned>(base + kQuartermaster));
    // Death mirror, observation stage. Shares the readiness token so the receiver
    // can pin the source. Refuses to install unless the retail prologue matches.
    deathSync = GetPrivateProfileIntA("Coop", "DeathSync", 0, ini.c_str()) != 0;
    if (deathSync) {
        deathSender.token = peerReadiness.token;
        static const unsigned char kDeathHead[] = {0x83,0xEC,0x3C,0x53,0x55,0x56,0x8B,0xF1,0x8B,0x86,0xD8,0x03,0x00,0x00};
        unsigned char actual[sizeof(kDeathHead)]{};
        if (!Read(base + kProcessDeathRva, actual, sizeof(actual)) ||
            std::memcmp(actual, kDeathHead, sizeof(actual)) != 0) {
            std::fprintf(log, "coop death_sync signature mismatch at %08X; observation not installed\n",
                         static_cast<unsigned>(base + kProcessDeathRva));
            deathSync = false;
        } else {
            deathHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kProcessDeathRva),
                                                  reinterpret_cast<void*>(OnProcessDeath));
            if (!deathHook) { std::fprintf(log, "coop death_sync hook FAILED; observation not installed\n"); deathSync = false; }
        }
        std::fprintf(log, "coop death_sync observe=%d process_death=%08X\n",
                     deathSync, static_cast<unsigned>(base + kProcessDeathRva));
    }
    // Opt-in: actually put the local player through the native campaign death
    // when the peer dies, so both restart at the same checkpoint.
    mirrorDeath = deathSync && GetPrivateProfileIntA("Coop", "MirrorDeath", 0, ini.c_str()) != 0;
    std::fprintf(log, "coop death_mirror=%d\n", mirrorDeath);
    // Tell the host about hits it would otherwise never hear about. Observation
    // only: ApplyHits is reserved and the receiver refuses to act on it.
    hits::enabled = GetPrivateProfileIntA("Coop", "ReportHits", 0, ini.c_str()) != 0;
    hits::applyHits = GetPrivateProfileIntA("Coop", "ApplyHits", 0, ini.c_str()) != 0;
    hits::worldHits = GetPrivateProfileIntA("Coop", "WorldHits", 1, ini.c_str()) != 0;
    hits::propHits = GetPrivateProfileIntA("Coop", "WorldPropHits", 0, ini.c_str()) != 0;
    hits::kongShared = GetPrivateProfileIntA("Coop", "ShareTormentorArm", 0, ini.c_str()) != 0;
    std::fprintf(log, "coop share_tormentor_arm=%d (the Tormentor's arm health after a hit reaches every machine's Tormentor)\n", hits::kongShared ? 1 : 0);
    std::fprintf(log, "coop world_prop_hits=%d (hits on props, vents and containers are replayed on every machine)\n", hits::propHits ? 1 : 0);
    localPort = static_cast<unsigned>(GetPrivateProfileIntA("Coop", "Port", 27015, ini.c_str()));
    // DS2COOP_PORT: a second copy of the game on this PC (menu lobby tests) gets
    // its own ports and leaves the role to the main menu, unlike DS2COOP.
    {
        char portText[16]{};
        if (!fromEnvironment && GetEnvironmentVariableA("DS2COOP_PORT", portText, sizeof(portText)) > 0) {
            const unsigned value = static_cast<unsigned>(std::strtoul(portText, nullptr, 10));
            if (value > 1024 && value < 60000) localPort = value;
            DisableInstanceCheck(log);
            std::fprintf(log, "coop DS2COOP_PORT=%s: port %u, the role comes from the main menu\n", portText, localPort);
        }
    }
    startKey = static_cast<int>(GetPrivateProfileIntA("Coop", "StartKey", VK_F9, ini.c_str()));
    autoStart = GetPrivateProfileIntA("Coop", "AutoStart", 1, ini.c_str()) != 0;
    // Off: companion bots only. No session is started, so TNL never runs.
    network = fromEnvironment || GetPrivateProfileIntA("Coop", "Network", 0, ini.c_str()) != 0;
    std::fprintf(log, "coop network=%d%s\n", network ? 1 : 0, network ? "" : " (bots only: no session, no TNL ticks; AutoStart and StartKey ignored)");
    requestedTickMode = static_cast<int>(GetPrivateProfileIntA("Coop", "TickMode", 2, ini.c_str()));
    if (requestedTickMode < 0 || requestedTickMode > 2) requestedTickMode = 2;
    tickMode = requestedTickMode == 0 ? 0 : 1;  // TNL only until connected
    if (static_cast<int>(GetPrivateProfileIntA("Coop", "ClientPlayerId", -1, ini.c_str())) >= 0)
        std::fprintf(log, "coop ClientPlayerId ignored; native PlayerManager owns local slot zero\n");
    syncOnlyPlayers = GetPrivateProfileIntA("Coop", "SyncOnlyPlayers", 1, ini.c_str()) != 0;
    syncAllObjects = GetPrivateProfileIntA("Coop", "SyncAllObjects", 0, ini.c_str()) != 0;
    // Off by default: a ghosted campaign Player has no skeleton on the peer,
    // and the engine's session processing animates it through many paths and
    // faults (the 15.09. 22:xx crash family in 0x0107xxxx). The connection
    // stays up either way; GhostPlayer=1 is the experimental path once the
    // ghost gets a model via onGhostAdd/AttachModel.
    ghostPlayer = GetPrivateProfileIntA("Coop", "GhostPlayer", 0, ini.c_str()) != 0;
    // GhostSkeleton is the real second Isaac: let the engine make the ghost
    // (GhostPlayer), then attach the local resident model so it gets a skeleton
    // and the engine animates it. It needs the ghost to exist, so it implies
    // GhostPlayer=1. Off by default: the connection and data channel are stable
    // without it.
    if (hostNPCs) { ghostPlayer = true; syncOnlyPlayers = false; }
    ghostSkeleton = GetPrivateProfileIntA("Coop", "GhostSkeleton", 0, ini.c_str()) != 0;
    if (GetPrivateProfileIntA("Coop", "MPUniformStreams", 0, ini.c_str())) {
        ghostSkeleton = false;
        std::fprintf(log, "coop MPUniformStreams owns player models; legacy GhostSkeleton bypass disabled\n");
    }
    if (ghostSkeleton) ghostPlayer = true;
    // Stand-in partner: adopt a real creature, reskin to Isaac, freeze, and
    // puppet it to the partner. Independent of the ghost path; needs no ghost.
    standin = GetPrivateProfileIntA("Coop", "Standin", 0, ini.c_str()) != 0;
    // Let the shared Entity::AttachModel hook swap a bare ghost's model for the
    // local resident one at the engine's own attach (see g_ghostModelEntry), and
    // record actors for the stand-in to adopt.
    ::g_ghostModelEntry = GhostModelEntryForAttach;
    ::g_recordActor = RecordActor;
    char peer[64]{};
    GetPrivateProfileStringA("Coop", "Peer", "", peer, sizeof(peer), ini.c_str());
    peerText = peer;
    // the host the main menu's "join co-op" says hello to (ip:port, the host's [Coop] Port)
    GetPrivateProfileStringA("Coop", "JoinAddress", "", joinAddress, sizeof(joinAddress), ini.c_str());
    {
        // the desktop browser's join ticket for that host (tools/master_server): good for 10 minutes
        char ticket[128]{};
        GetPrivateProfileStringA("Coop", "JoinTicket", "", ticket, sizeof(ticket), ini.c_str());
        unsigned ticketIp = 0, ticketPort = 0;
        if (ticket[0] && joinAddress[0] && ParsePeer(joinAddress, ticketIp, ticketPort)) lobby::SetJoinTicket(ticket, ticketIp, ticketPort);
    }
    lobby::build = lobby::BuildId();
    lobby::randomizer = lobby::RandomizerId();   // the randomizer loads before or after us; read again at the first lobby use
    if (fromEnvironment) {
        DisableInstanceCheck(log);
        // port,peer:port[,machine]
        //
        // The third field allows more than two players. Sub-keys are built as
        // (machine << 24) | counter, so every instance needs a machine number of
        // its own; with the old rule (host 0, everybody else 1) three clients
        // would mint the same identity for different objects. Left out, the old
        // rule still applies, so a two-player launcher keeps working.
        const std::string text(env);
        const auto comma = text.find(',');
        localPort = static_cast<unsigned>(std::strtoul(text.c_str(), nullptr, 10));
        std::string rest = comma == std::string::npos ? "" : text.substr(comma + 1);
        const auto second = rest.find(',');
        if (second != std::string::npos) {
            machineOverride = static_cast<int>(std::strtol(rest.c_str() + second + 1, nullptr, 10));
            rest = rest.substr(0, second);
        }
        peerText = rest;
    }
    if (machineOverride < 0)
        machineOverride = GetPrivateProfileIntA("Coop", "MachineIndex", -1, ini.c_str());
    // A list, separated by semicolons: every partner this instance dials.
    // peerIp and peerPort keep meaning "the first one", because the role test
    // (client when there is a peer, host when there is none) and a handful of
    // log lines still read them.
    if (!peerText.empty()) {
        size_t start = 0;
        for (;;) {
            const auto semicolon = peerText.find(';', start);
            const std::string one = semicolon == std::string::npos
                ? peerText.substr(start) : peerText.substr(start, semicolon - start);
            if (!one.empty() && dialledCount < kMaxDialled) {
                unsigned ip = 0, port = 0;
                if (!ParsePeer(one, ip, port)) {
                    std::fprintf(log, "coop peer '%s' is not ip:port; not installed\n", one.c_str());
                    return false;
                }
                dialledIps[dialledCount] = ip;
                dialledPorts[dialledCount] = port;
                if (!dialledCount) { peerIp = ip; peerPort = port; }
                ++dialledCount;
            }
            if (semicolon == std::string::npos) break;
            start = semicolon + 1;
        }
    }
    const unsigned char playerGetterExpected[] = {0x8D,0x81,0x40,0xFC,0xFF,0xFF,0xC3};
    unsigned char playerGetterActual[sizeof(playerGetterExpected)]{};
    if (!Read(base + 0x4A7960, playerGetterActual, sizeof(playerGetterActual)) ||
        std::memcmp(playerGetterActual, playerGetterExpected, sizeof(playerGetterActual))) {
        std::fprintf(log, "coop local_player_layout signature_mismatch; not installed\n");
        return false;
    }
    std::fprintf(log, "coop local_player_layout signature_ok manager_slot=0 baseplayer_offset=3C0\n");
    if (ghostPlayer && !syncAllObjects) {
        struct RegistrationSite { uint32_t rva; const char* head; };
        const RegistrationSite registrationSites[] = {
            {0x3D1D10, "\x56\x57\x8B\x7C\x24\x0C\x57\x8B\xF1\xE8\x22\xF3\x00\x00\x89\x7E"},
            {0x3D1DC0, "\x83\xEC\x0C\x53\x56\x8B\xF1\x33\xDB\x39\x9E\x18\x01\x00\x00\x75"},
            {0x3E10E0, "\x8B\x44\x24\x04\x56\x8B\xF1\x85\xC0\x75\x21\x6A\x54\xE8\xBE\x2B"},
        };
        for (const auto& site : registrationSites) {
            unsigned char bytes[16]{};
            if (!Read(base + site.rva, bytes, sizeof(bytes)) || std::memcmp(bytes, site.head, sizeof(bytes))) {
                std::fprintf(log, "coop registration signature_mismatch va=%08X; not installed\n", static_cast<unsigned>(base + site.rva));
                return false;
            }
            std::fprintf(log, "coop registration signature_ok va=%08X\n", static_cast<unsigned>(base + site.rva));
        }
    }
    struct Site { uint32_t rva; const char* bytes; size_t size; void* fn; safetyhook::InlineHook* hook; };
    const Site sites[] = {
        {kSocketCtor, "\x83\x3D\x38\x8D\x13\x02\x00\x8B\x44\x24\x04\x56\x8B\xF1\x8B\x08", 16, reinterpret_cast<void*>(OnSocketCtor), &ctorHook},
        {kSocketDtor, "\x83\x2D\x38\x8D\x13\x02\x01\x75\x12\x8B\x0D\x50\x8E\x13\x02\x85", 16, reinterpret_cast<void*>(OnSocketDtor), &dtorHook},
        {kSocketSendto, "\x83\xEC\x08\x8B\x44\x24\x0C\x8B\x08\x8B\x50\x04\x8B\x44\x24\x18", 16, reinterpret_cast<void*>(OnSocketSendto), &sendHook},
        {kSocketRecvfrom, "\x8B\x4C\x24\x0C\x8B\x54\x24\x08\x83\xEC\x08\x8D\x04\x24\x50\x51", 16, reinterpret_cast<void*>(OnSocketRecvfrom), &recvHook},
    };
    static const unsigned char kCtorHead[] = {0x8B,0x44,0x24,0x08,0x53,0x55,0x56,0x8B,0xF1,0x89,0x35,0xDC,0x16,0x02,0x02,0x57};
    static const unsigned char kCreateHead[] = {0x83,0xEC,0x08,0x56,0x8B,0xF1,0x57,0x8D,0x4C,0x24,0x08,0xE8,0xE0,0x04,0xBC,0x00};
    unsigned char actual[16]{};
    if (!Read(base + kSessionCtor, actual, 16) || std::memcmp(actual, kCtorHead, 16) != 0 ||
        !Read(base + kCreateConnection, actual, 16) || std::memcmp(actual, kCreateHead, 16) != 0) {
        std::fprintf(log, "coop signature_mismatch at session ctor or CreateConnection; not installed\n");
        return false;
    }
    for (const auto& site : sites) {
        if (!Read(base + site.rva, actual, site.size) || std::memcmp(actual, site.bytes, site.size) != 0) {
            std::fprintf(log, "coop signature_mismatch at %08X; not installed\n", static_cast<unsigned>(base + site.rva));
            return false;
        }
    }
    for (const auto& site : sites) {
        *site.hook = safetyhook::create_inline(reinterpret_cast<void*>(base + site.rva), site.fn);
        if (!*site.hook) {
            for (const auto& undo : sites) undo.hook->reset();
            std::fprintf(log, "coop hook_failed at %08X; not installed\n", static_cast<unsigned>(base + site.rva));
            return false;
        }
    }
    static const unsigned char kSlot15Head[] = {0x56,0x8B,0xF1,0x8B,0x46,0x2C,0x85,0xC0,0x74,0x05,0x83,0xC0,0xF0,0xEB,0x02,0x33};
    static const unsigned char kSlot14Head[] = {0x83,0xEC,0x08,0x56,0x8B,0xF1,0x8B,0x46,0x20,0xC1,0xE8,0x05,0xA8,0x01,0x0F,0x84};
    bool guard15 = false, guard14 = false;
    if (Read(base + kGhostUpdateSlot15, actual, 16) && std::memcmp(actual, kSlot15Head, 16) == 0) {
        ghostAnimHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kGhostUpdateSlot15), reinterpret_cast<void*>(OnGhostUpdate15));
        guard15 = static_cast<bool>(ghostAnimHook);
    }
    if (Read(base + kGhostUpdateSlot14, actual, 16) && std::memcmp(actual, kSlot14Head, 16) == 0) {
        ghostAnimHook2 = safetyhook::create_inline(reinterpret_cast<void*>(base + kGhostUpdateSlot14), reinterpret_cast<void*>(OnGhostUpdate14));
        guard14 = static_cast<bool>(ghostAnimHook2);
    }
    std::fprintf(log, "coop ghost_anim_guard slot15=%d slot14=%d\n", guard15, guard14);
    if (!guard15 || !guard14)
        std::fprintf(log, "coop ghost_anim_guard incomplete; a bare ghost may crash the animation update\n");
    // Skinning guard: only when GhostSkeleton is on (it is a hot path). Verify
    // the function head before hooking.
    bool skinGuard = false;
    if (ghostSkeleton) {
        static const unsigned char kSkinHead[] = {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x0F,0x57,0xC0,0x81,0xEC,0x94,0x00,0x00,0x00,0x53};
        if (Read(base + kSkinBuildRva, actual, 16) && std::memcmp(actual, kSkinHead, 16) == 0) {
            skinHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kSkinBuildRva), reinterpret_cast<void*>(OnSkinBuild));
            skinGuard = static_cast<bool>(skinHook);
        }
        std::fprintf(log, "coop skin_guard=%d (0x%X)\n", skinGuard, static_cast<unsigned>(base + kSkinBuildRva));
    }
    static const unsigned char kScopeHead[] = {0x57,0x8B,0xF9,0x80,0xBF,0x05,0x02,0x00,0x00,0x00,0x0F,0x84,0xD5,0x00,0x00,0x00};
    if (Read(base + kObjectInScope, actual, 16) && std::memcmp(actual, kScopeHead, 16) == 0) {
        scopeHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kObjectInScope), reinterpret_cast<void*>(OnObjectInScope));
        std::fprintf(log, "coop scope_filter %s sync_only_players=%d\n", scopeHook ? "installed" : "hook_failed", syncOnlyPlayers);
    } else {
        std::fprintf(log, "coop scope_filter signature_mismatch; every object would be ghosted\n");
    }
    if ((syncOnlyPlayers || requirePeerReady || checkEnemyTemplates || hostNPCs) && !scopeHook) {
        faulted = true;
        replicationReady = false;
        tickMode = 0;
        std::fprintf(log, "coop required_scope_hook_unavailable players_only=%d peer_ready=%d templates=%d host_npcs=%d; plugin polling disabled\n",
                     syncOnlyPlayers, requirePeerReady, checkEnemyTemplates, hostNPCs);
    }
    for (auto& slot : fakeVtable) slot = reinterpret_cast<void*>(Slot0);
    fakeVtable[1] = reinterpret_cast<void*>(GetMachineIndex);
    fakeVtable[3] = reinterpret_cast<void*>(GetAddress64);
    machineIndex = machineOverride >= 0 && machineOverride <= 255
                       ? static_cast<unsigned>(machineOverride)
                       : (peerPort ? 1u : 0u);
    fakeGamePlayer.player = &localImpl;
    static const unsigned char kGetterHead[] = {0xA1,0xDC,0x13,0x02,0x02,0x8B,0x80,0x94,0x00,0x00,0x00,0x85,0xC0,0x74,0x2C,0x8B};
    if (Read(base + kLocalGamePlayerGetter, actual, 16) && std::memcmp(actual, kGetterHead, 16) == 0) {
        gamePlayerHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kLocalGamePlayerGetter), reinterpret_cast<void*>(OnLocalGamePlayer));
        std::fprintf(log, "coop local_game_player getter %s\n", gamePlayerHook ? "hooked" : "hook_failed");
    } else {
        std::fprintf(log, "coop local_game_player getter signature_mismatch; object sync will register nothing\n");
    }
    localImpl.address.vtable = fakeVtable;
    localImpl.address.address = {htonl(INADDR_LOOPBACK), localPort};
    peerImpl.address.vtable = fakeVtable;
    peerImpl.address.address = {peerIp, peerPort};
    // One dial-out object per partner. They have to survive for the life of the
    // process, because the engine keeps the pointer it is given.
    for (unsigned i = 0; i < dialledCount; ++i) {
        dialledImpl[i].address.vtable = fakeVtable;
        dialledImpl[i].address.address = {dialledIps[i], dialledPorts[i]};
        dialledPlayer[i].impl = &dialledImpl[i];
    }
    botWanted = GetPrivateProfileIntA("Bot", "Enabled", 0, ini.c_str()) != 0;   // before the modules whose hooks the bot needs
    npcs::client = !IsHost();
    if (!faulted && !npcs::Install(log)) {
        faulted = true; replicationReady = false; tickMode = 0;
        std::fprintf(log, "coop HostNPCs installation failed; plugin polling disabled\n");
    }
    hits::Install(log);
    gate::Install(log, ini);
    checkpoint::Install(log, ini);
    level::Install(log, ini);
    teleport::Install(log, ini);
    streams::Install(log, ini);
    mirror::Install(log, ini);
    lights::Install(log, ini);
    reghost::Install(log, ini);
    disconnect::Install(log, ini);
    matchend::Install(log, ini);
    aimguard::Install(log, ini);
    objguard::Install(log, ini);
    netrate::Install(log, ini);
    notice::Install(log, ini);
    ghosttrigger::Install(log, ini);
    guidfix::Install(log, ini);
    worldcalls::Install(log, ini);
    cutscene::Install(log, ini);
    scenepartner::Install(log, ini);
    persistguard::Install(log, ini);
    renderstall::Install(log, ini);
    tk::Install(log, ini);
    loadsync::Install(log, ini);
    ghostclock::Install(log, ini);
    crashdump::Install(log, ini);
    crashguards::Install(log, ini);
    pausefree::Install(log, ini);
    pausemenu::Install(log, ini);
    focusrate::Install(log, ini);
    removals::Install(log, ini);
    restsync::Install(log, ini);
    regen::Install(log, ini);
    drops::Install(log, ini);
    semis::Install(log, ini);
    perks::Install(log);
    helmet::Install(log, ini);
    authority::Install(log, ini);
    ghost_probe::Install(log, ini);
    save_guard::Install(log, ini);
    weapon_probe::Install(log, ini);
    necro::Install(log, ini);
    catchup::Install(log, ini);
    bot::Install(botlog::Or(log), ini);
    player_controls::Install(log);
    bot::InstallPlayerFade(log, ini);   // players in the way of the camera fade, bots or none
    if (botlog::side.file) std::fprintf(log, "bot lines go to DS2Bots.log (install, events, counters)\n");
    botnet::enabled = GetPrivateProfileIntA("Bot", "GhostToClients", 0, ini.c_str()) != 0;
    std::fprintf(log, "coop bot_ghosts=%d (the host's bots reach the partners as ghost Players, machine byte 0xF0+n)\n", botnet::enabled ? 1 : 0);
    turret::Install(log, ini);
    uselock::Install(log, ini);
    story_objects::Install(log);
    gadgets::Install(log, ini);
    shop::Install(log, ini);
    hud::Install(log, ini);
    nameplate::Install(log, ini);
    voices::Install(log, ini);
    voices::voip::Install(log, ini);
    translucent::Install(log, ini);
    dementia::Install(log, ini);
    mpmap::Install(log, ini);
    menu::Install(log, ini);
    gamemode::Install(log, ini);
    difficulty::Install(log, ini);
    arenarec::Install(log, ini);
    camtools::Install(log, ini);
    scenespeed::Install(log, ini);
    lifetime::Install(log, ini);
    arena::Install(log, ini);
    debugmenu::Install(log, ini);
    browser::Install(log, ini);
    spawnedit::Install(log, ini);   // 0.1.3.409
    enemyspeed::Install(log, ini);
    scenedamage::Install(log, ini);
    survmusic::Install(log, ini);
    respawn::Install(log, ini);
    spectate::Install(log, ini);
    clientprog::Install(log, ini);
    bugreport::Install(log, ini);
    objectives::Install(log, ini);
    zone::Install(log, ini);
    buffs::Install(log, ini);
    missionboard::Install(log, ini);
    poison::Install(log, ini);
    regrow::Install(log, poison::settingsFile);
    chat::Install(log, ini);
    marks::Install(log, ini);
    npcwatch::Install(log, ini);
    modcredits::Install(log, ini);
    configcheck::Install(log, ini);
    mesh::Install(log, ini);
    laserdiag::Install(log, ini);
    zoneobj::Install(log, ini);
    objonce::Install(log, ini);
    mpnative::Install(log, ini);
    nativelobby::Install(log, ini);
    mappictures::Install(log, ini);
    loadout::Install(log, ini);
    suitstats::Install(log, ini);
    uiprobe::Install(log, ini);
    logprobe::Install(log, ini);
    versus::Install(log, ini);
    progress::Install(log, ini);
    mpsuit::Install(log, ini);
    escalation::Install(log);
    pcmcodec::Install(log, ini);
    bankheap::Install(log, ini);
    outbreakdraw::Install(log, ini);
    InstallCreatorHook(log, ini);   // creator hook: necro MP autospawn block + necromorph recon (read-only)
    OpenDataSocket();
    installed = true;
    std::fprintf(log, "coop data_socket=%s on port %u\n", dataSock != INVALID_SOCKET ? "open" : "FAILED", localPort + kDataPortOffset);
    // Logged loudly, because the failure is otherwise silent. 2026-09-17: two
    // instances were started as host on the same port; the second could not
    // bind its data port and had no side channel (peers=0, ready_sent=0) while
    // the client sent 575 readiness packets to the first host.
    if (dataSock == INVALID_SOCKET) {
        std::fprintf(log,
            "coop ==== NO SIDE CHANNEL ====\n"
            "coop   UDP port %u could not be bound, so this instance will not see any\n"
            "coop   partner: no positions, no suit, no loadout, no death, no ping.\n"
            "coop   Almost always another instance already owns that port - two of them\n"
            "coop   started on the same Port= or the same DS2COOP port. Give each one its\n"
            "coop   own, and exactly one of them should be the host.\n"
            "coop ==========================\n",
            localPort + kDataPortOffset);
    }
    std::fprintf(log, "coop installed port=%u peer=%s role=%s machine=%u (%s) start_key=%d "
                      "auto_start=%d tick_mode=%d ghost_player=%d; TNL socket routed to UDP\n",
                 localPort, peerText.empty() ? "(none, host)" : peerText.c_str(),
                 IsHost() ? "host" : "client", machineIndex,
                 machineOverride >= 0 ? "explicit" : "from role",
                 startKey, autoStart, tickMode, ghostPlayer);
    return true;
}

void FinalizeNPCSetup(FILE* log) {
    if (hostNPCs && (!g_uniformPoll || !g_uniformPreparePose || !scopeHook)) {
        npcs::spawnHook.reset();
        npcs::enabled = false;
        faulted = true; replicationReady = false; tickMode = 0;
        std::fprintf(log, "coop HostNPCs missing uniform/pose/scope dependency; spawn suppression removed, polling disabled\n");
    }
}
