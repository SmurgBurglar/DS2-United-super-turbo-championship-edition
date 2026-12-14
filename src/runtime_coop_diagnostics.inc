// Dead Space 2 United by Richard Hafer.
// Co-op diagnostic log and counters.

void WriteDiagnostics(FILE* log) {
    necro::WriteDiagnostics(log);
    catchup::WriteDiagnostics(log);
    bot::WriteDiagnostics(botlog::Or(log));
    {
        static LONG last = -1;
        const LONG sum = bot::playerFades / 60 + bot::fadeNoComponent * 3 + bot::fadeNoClass / 60 + bot::fadeFaults * 7 + bot::fadeScans * 11;
        if (bot::playerFade && sum != last) {
            last = sum;
            std::fprintf(log, "coop fade_blocking_players frames_faded=%ld no_component=%ld class_not_learned_yet=%ld scans=%ld faults=%ld class=%08lX offset=%X\n",
                         bot::playerFades, bot::fadeNoComponent, bot::fadeNoClass, bot::fadeScans, bot::fadeFaults,
                         static_cast<unsigned long>(InterlockedCompareExchange(&bot::camInteractionVtable, 0, 0)), bot::camComponentOffset);
        }
    }
    botlog::side.Flush();
    turret::WriteDiagnostics(log);
    uselock::WriteDiagnostics(log);
    gadgets::WriteDiagnostics(log);
    shop::WriteDiagnostics(log);
    hud::WriteDiagnostics(log);
    nameplate::WriteDiagnostics(log);
    voices::WriteDiagnostics(log);
    voices::voip::WriteDiagnostics(log);
    dementia::WriteDiagnostics(log);
    mpmap::WriteDiagnostics(log);
    menu::WriteDiagnostics(log);
    gamemode::WriteDiagnostics(log);
    difficulty::WriteDiagnostics(log);
    arenarec::WriteDiagnostics(log);
    camtools::WriteDiagnostics(log);
    scenespeed::WriteDiagnostics(log);
    lifetime::WriteDiagnostics(log);
    arena::WriteDiagnostics(log);
    debugmenu::WriteDiagnostics(log);
    phasing::WriteDiagnostics(log);
    translucent::WriteDiagnostics(log);
    poison::WriteDiagnostics(log);
    regrow::WriteDiagnostics(log);
    chat::WriteDiagnostics(log);
    { static LONG last = -1; const LONG n = InterlockedCompareExchange(&padpanels::loadingTicks, 0, 0);
      if (n != last) { last = n; std::fprintf(log, "panels ticked at a loading screen %ld time(s) (no frame tick there)\n", n); } }
    browser::WriteDiagnostics(log);
    spawnedit::WriteDiagnostics(log);
    buffs::WriteDiagnostics(log);
    statsync::WriteDiagnostics(log);
    missionboard::WriteDiagnostics(log);
    upnp::WriteDiagnostics(log);
    {
        static LONG last = -1;
        const LONG sum = lobby::ticketsOk + lobby::ticketsRefused * 3 + lobby::hellosDenied * 7 + lobby::strangersDenied * 11;
        if (sum != last) {
            last = sum;
            std::fprintf(log, "join tickets checked ok=%ld refused=%ld hellos_denied=%ld strangers_denied=%ld (required now=%d)\n", lobby::ticketsOk,
                         lobby::ticketsRefused, lobby::hellosDenied, lobby::strangersDenied, browser::TicketsRequired() ? 1 : 0);
        }
    }
    enemyspeed::WriteDiagnostics(log);
    scenedamage::WriteDiagnostics(log);
    survmusic::WriteDiagnostics(log);
    respawn::WriteDiagnostics(log);
    spectate::WriteDiagnostics(log);
    clientprog::WriteDiagnostics(log);
    bugreport::WriteDiagnostics(log);
    objectives::WriteDiagnostics(log);
    zone::WriteDiagnostics(log);
    marks::WriteDiagnostics(log);
    npcwatch::WriteDiagnostics(log);
    modcredits::WriteDiagnostics(log);
    configcheck::WriteDiagnostics(log);
    mesh::WriteDiagnostics(log);
    laserdiag::WriteDiagnostics(log);
    zoneobj::WriteDiagnostics(log);
    objonce::WriteDiagnostics(log);
    mpnative::WriteDiagnostics(vlog::Or(log));
    nativelobby::WriteDiagnostics(vlog::Or(log));
    mappictures::WriteDiagnostics(log);
    loadout::WriteDiagnostics(vlog::Or(log));
    suitstats::WriteDiagnostics(vlog::Or(log));
    uiprobe::WriteDiagnostics(vlog::Or(log));
    logprobe::WriteDiagnostics(vlog::Or(log));
    versus::WriteDiagnostics(vlog::Or(log));
    progress::WriteDiagnostics(log);
    mpsuit::WriteDiagnostics(log);
    escalation::WriteDiagnostics(log);
    cursepick::WriteDiagnostics(log);
    pcmcodec::WriteDiagnostics(log);
    bankheap::WriteDiagnostics(log);
    outbreakdraw::WriteDiagnostics(log);
    lobby::WriteDiagnostics(vlog::Or(log));
    if (network)
        std::fprintf(log, "survnet queued=%ld sent=%ld received=%ld shown=%ld duplicates=%ld reward_events=%ld grants=%ld acknowledged=%ld overflow=%ld last_reward_wave=%ld capsules sent=%ld received=%ld "
                          "taken=%ld overflow=%ld zone sent=%ld received=%ld\n",
                     InterlockedCompareExchange(&survnet::queued, 0, 0), InterlockedCompareExchange(&survnet::sentPackets, 0, 0),
                     InterlockedCompareExchange(&survnet::received, 0, 0), InterlockedCompareExchange(&survnet::shown, 0, 0),
                     InterlockedCompareExchange(&survnet::duplicates, 0, 0), InterlockedCompareExchange(&survnet::rewardEvents, 0, 0),
                     InterlockedCompareExchange(&survnet::rewardGrants, 0, 0), InterlockedCompareExchange(&survnet::rewardAcked, 0, 0),
                     InterlockedCompareExchange(&survnet::rewardOverflow, 0, 0), InterlockedCompareExchange(&survnet::lastRewardWave, 0, 0), InterlockedCompareExchange(&survnet::capsuleSent, 0, 0),
                     InterlockedCompareExchange(&survnet::capsuleReceived, 0, 0), InterlockedCompareExchange(&survnet::capsuleTail, 0, 0),
                     InterlockedCompareExchange(&survnet::capsuleOverflow, 0, 0), InterlockedCompareExchange(&survnet::zoneSent, 0, 0),
                     InterlockedCompareExchange(&survnet::zoneReceived, 0, 0));
    WriteCreatorDiagnostics(log);   // necromorph recon captures
    ghost_probe::Flush(log);
    save_guard::Flush(log);
    weapon_probe::Flush(log);
    templates::Flush(log);
    npcs::Flush(log);
    if (npcs::ghostOcclusion)
        std::fprintf(log, "coop_npcs ghost_occlusion visits=%ld with_component=%ld without=%ld changed=%ld occluded_seen=%ld\n",
                     InterlockedCompareExchange(&npcs::occlusionGhosts, 0, 0), InterlockedCompareExchange(&npcs::occlusionFound, 0, 0),
                     InterlockedCompareExchange(&npcs::occlusionMissing, 0, 0), InterlockedCompareExchange(&npcs::occlusionChanged, 0, 0),
                     InterlockedCompareExchange(&npcs::occlusionOccludedSeen, 0, 0));
    hits::WriteDiagnostics(log);
    gate::WriteDiagnostics(log);
    checkpoint::WriteDiagnostics(log);
    level::WriteDiagnostics(log);
    streams::WriteDiagnostics(log);
    mirror::WriteDiagnostics(log);
    traffic::WriteDiagnostics(log);
    reghost::WriteDiagnostics(log);
    disconnect::WriteDiagnostics(log);
    matchend::WriteDiagnostics(log);
    aimguard::WriteDiagnostics(log);
    objguard::WriteDiagnostics(log);
    netrate::WriteDiagnostics(log);
    notice::WriteDiagnostics(log);
    ghosttrigger::WriteDiagnostics(log);
    guidfix::WriteDiagnostics(log);
    worldcalls::WriteDiagnostics(log);
    cutscene::WriteDiagnostics(log);
    scenepartner::WriteDiagnostics(log);
    persistguard::WriteDiagnostics(log);
    renderstall::WriteDiagnostics(log);
    tk::WriteDiagnostics(log);
    npcs::WriteTargetFilterDiagnostics(log);
    loadsync::WriteDiagnostics(log);
    ghostclock::WriteDiagnostics(log);
    crashdump::WriteDiagnostics(log);
    crashguards::WriteDiagnostics(log);
    rigcolor::WriteDiagnostics(log);
    fxcolor::WriteDiagnostics(log);
    pausefree::WriteDiagnostics(log);
    pausemenu::WriteDiagnostics(log);
    scenekind::WriteDiagnostics(log);
    teleport::WriteDiagnostics(log);
    lights::WriteDiagnostics(log);
    focusrate::WriteDiagnostics(log);
    removals::WriteDiagnostics(log);
    restsync::WriteDiagnostics(log);
    regen::WriteDiagnostics(log);
    drops::WriteDiagnostics(log);
    semis::WriteDiagnostics(log);
    helmet::WriteDiagnostics(log);
    authority::WriteDiagnostics(log);
    static LONG previousRegistrationStatus = 0;
    const LONG state = InterlockedCompareExchange(&registrationStatus, 0, 0);
    if (state != previousRegistrationStatus) {
        const char* names[] = {"idle", "no_local_player", "unreadable_callbacks", "unreadable_proxy",
                              "unexpected_callbacks", "subkey_allocation_failed", "existing_proxy", "registered", "missing_proxy_stopped"};
        std::fprintf(log, "coop registration state=%s attempts=%ld rejected=%ld\n",
                     state >= 0 && state < 9 ? names[state] : "unknown",
                     InterlockedCompareExchange(&registrationAttempts, 0, 0),
                     InterlockedCompareExchange(&registrationRejected, 0, 0));
        previousRegistrationStatus = state;
    }
    static LONG lastFault = 0;
    const LONG fault = InterlockedCompareExchange(&tickFaultAddress, 0, 0);
    if (fault != lastFault) {
        std::fprintf(log, "coop tick FAULT code=%08lX address=%08lX (rva %08lX); coop ticking stopped\n",
                     InterlockedCompareExchange(&tickFaultCode, 0, 0), fault, fault - static_cast<LONG>(base));
        std::fflush(log);
        lastFault = fault;
    }
    static LONG lastResult = 0;
    const LONG result = InterlockedCompareExchange(&startResult, 0, 0);
    if (result != lastResult) {
        static const char* names[] = {"none", "started", "no_allocator", "no_memory", "already_running"};
        std::fprintf(log, "coop start result=%s session=%08X\n", result >= 0 && result < 5 ? names[result] : "?", session);
        lastResult = result;
    }
    if (InterlockedCompareExchange(&reportReady, 1, 1) == 1) {
        std::fprintf(log, "%s\n", report);
        std::fprintf(log, "%s\n", ownership::report);
        InterlockedExchange(&reportReady, 0);
    }
}
