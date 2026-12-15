// Dead Space 2 United by Richard Hafer.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace DS2CoopConfig
{
    // The co-op, bot, survival and multiplayer switches a player is likely to change.
    // Defaults and clamps follow the plugin source (src/runtime_coop_*.inc,
    // src/survival.h); the recommended values are the repository templates.
    static class Curated
    {
        public const string Coop = "Co-op";
        public const string Bots = "Bots";
        public const string Survival = "Survival";
        public const string Curses = "Curses & Power-ups";
        public const string Multiplayer = "Multiplayer";
        public const string Extras = "Look & Extras";
        public const string Speed = "Enemy Stats";   // 0.1.3.276 (the user): was "Enemy Speed"

        static readonly Func<long, long> AsIs = v => v;

        static Option Make(string group, string section, string key, Kind kind, long def, long min, long max, string title, string desc)
        {
            return new Option
            {
                Group = group, Section = section, Key = key, Kind = kind, Min = min, Max = max,
                CodeDefault = def.ToString(CultureInfo.InvariantCulture), Title = title, Description = desc,
                CommentLines = Templates.CommentLines(section, key)
            };
        }

        // switches read as GetPrivateProfileInt(...) != 0
        static Option B(string group, string section, string key, int def, string title, string desc)
        {
            return Make(group, section, key, Kind.Bool, def, 0, 1, title, desc).Raw();
        }

        // numbers the plugin uses as they are, unless an Adjust says otherwise
        static Option N(string group, string section, string key, long def, long min, long max, string title, string desc)
        {
            return Make(group, section, key, Kind.Int, def, min, max, title, desc).Adjust(AsIs);
        }

        // numbers the plugin clamps to [min, max]
        static Option C(string group, string section, string key, long def, long min, long max, string title, string desc)
        {
            return Make(group, section, key, Kind.Int, def, min, max, title, desc);
        }

        static Option Key(string group, string section, string key, long def, string title, string desc, Func<long, long> adjust)
        {
            var o = Make(group, section, key, Kind.Int, def, 0, 255, title, desc).Adjust(adjust ?? AsIs);
            o.KeyCode = true;
            return o;
        }

        // a decimal the plugin reads with atof and clamps to [lo, hi]
        static Option Dec(string group, string section, string key, string def, double lo, double hi, string title, string desc)
        {
            return T(group, section, key, def, title, desc + " " + lo.ToString(CultureInfo.InvariantCulture) + " to " + hi.ToString(CultureInfo.InvariantCulture) + ".", v =>
            {
                if (v.Length == 0) return null;
                string bad = Validators.Decimal(v);
                if (bad != null) return bad;
                double d = double.Parse(v, CultureInfo.InvariantCulture);
                return d < lo || d > hi ? "The game uses " + lo.ToString(CultureInfo.InvariantCulture) + " to " + hi.ToString(CultureInfo.InvariantCulture) + "." : null;
            });
        }

        static Option T(string group, string section, string key, string def, string title, string desc)
            { return T(group, section, key, def, title, desc, v => null); }

        static Option T(string group, string section, string key, string def, string title, string desc, Func<string, string> validate)
        {
            var o = Make(group, section, key, Kind.Text, 0, 0, 0, title, desc);
            o.CodeDefault = def;
            return o.Validate(validate);
        }

        static Func<Model, string> Needs(string id, string text) { return m => m.On(id) ? null : text; }

        static string Address(string v)
        {
            if (v.Length == 0) return null;
            if (v.IndexOf(' ') >= 0) return "No spaces: an address and port like 100.101.102.103:27015.";
            return Validators.PlainText(v, 127);
        }

        static readonly string[] Modes = { "survival", "mercenaries", "objective", "hold the zone" };

        // src/runtime_coop_rigcolor.inc kChoices
        static readonly string[] SuitColors = { "stock", "red", "orange", "yellow", "lime", "green", "blue", "purple", "pink", "white", "gray" };

        static readonly string[] HudColors = { "stock", "red", "orange", "yellow", "lime", "green", "blue", "purple", "pink", "white", "gray" };

        // src/runtime_coop_hud.inc ParseColor
        static string HudColor(string v, bool emptyOk)
        {
            string t = v.Trim();
            if (t.Length == 0) return emptyOk ? null : "Enter stock, a colour name or a hex value like FF8A2A.";
            if (HudColors.Contains(t.ToLowerInvariant())) return null;
            string hex = t.StartsWith("#") ? t.Substring(1) : t;
            if (hex.Length == 6 && hex.All(Uri.IsHexDigit)) return null;
            return "Use one of " + string.Join(", ", HudColors) + " or a hex value like FF8A2A.";
        }

        static string ButtonPrompt(string v)
        {
            string t = v.Trim().ToLowerInvariant();
            return t == "ps3" || t == "xbox" ? null : "Use ps3 or xbox.";
        }

        static string FrontendColour(string v)
        {
            string t = v.Trim().ToLowerInvariant();
            return t == "red" || t == "stock" ? null : "Use red or stock.";
        }

        static string DementiaModes(string v)
        {
            string t = v.Trim().ToLowerInvariant();
            return t == "survival" || t == "all" ? null : "Use survival or all.";
        }

        static string SuitColor(string v)
        {
            return SuitColors.Contains(v.Trim().ToLowerInvariant()) ? null : "Use one of: " + string.Join(", ", SuitColors) + ".";
        }

        // Several warnings of one row, one per line.
        static string Lines(params string[] parts)
        {
            var kept = parts.Where(p => p != null).ToArray();
            return kept.Length == 0 ? null : string.Join(Environment.NewLine, kept);
        }

        // ---- the survival director

        // What [Survival] Map can match, ignoring case: the picker's maps
        // (src/coop_mpmap.h kMapTable) and the campaign arenas (generated_arenas.h kArenas).
        public static readonly string[] SurvivalMaps = {
            "mp_bombRun", "mp_detonate", "mp_escape", "mp_gov", "mp_solar", "pdlc_mp_mall", "pdlc_mp_school", "arena_ch01", "arena_ch03", "arena_ch03b", "arena_ch04", "arena_ch05", "arena_ch08", "arena_ch09", "arena_ch10", "arena_ch11" };

        static bool IsAny(string map) { return string.Equals(map.Trim(), "any", StringComparison.OrdinalIgnoreCase); }

        public static bool KnownMap(string map)
        {
            string name = map.Trim();
            return IsAny(name) || SurvivalMaps.Any(n => n.Equals(name, StringComparison.OrdinalIgnoreCase));
        }

        static string MapList { get { return "any, " + string.Join(", ", SurvivalMaps); } }

        // An empty Map= keeps the plugin's default (survival.h ParseConfig).
        static string SurvivalMapOf(Model m)
        {
            string map = m.Get("Survival.Map").Trim();
            return map.Length > 0 ? map : m.ById["Survival.Map"].CodeDefault;
        }

        static string SurvivalMap(string v)
        {
            if (v.Length == 0) return "Enter any or a map name.";
            return Validators.PlainText(v, 63) ?? (KnownMap(v) ? null : "No map is called that. Use one of: " + MapList + ".");
        }

        // Survival waves and the enemy pool are what every wave mode and the arenas need. With the randomizer's master switch off the
        // director still runs on its own (survival-only mode), so that switch is not checked.
        static string DirectorOff(Model m)
        {
            bool waves = m.On("Survival.Enabled"), pool = m.On("DS2Randomizer.GlobalTemplates");
            if (waves && pool) return null;
            if (!waves && !pool) return "Survival waves (Survival page) and the cross-level enemy pool (Loading page) are off. Turn both on.";
            return (waves ? "the cross-level enemy pool (Loading page)" : "Survival waves (Survival page)") + " is off. Turn it on.";
        }

        // ---- the co-op half (runtime_coop.inc Install)

        const string CoopHalfGone = "the whole co-op half stays off, with no main menu entries, multiplayer maps, bots or shop";

        static bool HostNpcsBlocked(Model m)
        {
            return m.Flag("Coop.HostNPCs", false) && (!m.Flag("Coop.MPUniformStreams", false) || m.Flag("Coop.SyncAllObjects", false));
        }

        // Why the co-op half does not install, with the fix, or null.
        public static string CoopHalfOff(Model m)
        {
            if (!m.Flag("Coop.Enabled", false)) return "[Coop] Enabled is 0 on the Expert page. Set it to 1.";
            if (HostNpcsBlocked(m)) return "[Coop] HostNPCs=1 needs MPUniformStreams=1 and SyncAllObjects=0 (Expert page). Set those, or HostNPCs=0.";
            if (!PeerListOk(m.Value("Coop.Peer"))) return "[Coop] Peer on the Expert page is not ip:port. Correct it or leave it empty.";
            return null;
        }

        static Func<Model, string> WhenCoopHalfOff(string id, string effect)
        {
            return m =>
            {
                if (id != null && !m.On(id)) return null;
                string cause = CoopHalfOff(m);
                return cause == null ? null : effect + ": " + CoopHalfGone + ". " + cause;
            };
        }

        // As ParsePeer: dotted IPv4, a colon, then a port of 1 to 65535 read by strtoul.
        public static bool PeerOk(string text)
        {
            int colon = text.IndexOf(':');
            if (colon < 0) return false;
            string[] parts = text.Substring(0, colon).Split('.');
            if (parts.Length != 4) return false;
            foreach (var p in parts)
            {
                if (p.Length == 0 || p.Length > 3 || (p.Length > 1 && p[0] == '0') || p.Any(c => c < '0' || c > '9')) return false;
                if (int.Parse(p, CultureInfo.InvariantCulture) > 255) return false;
            }
            int i = colon + 1;
            while (i < text.Length && (text[i] == ' ' || (text[i] >= '\t' && text[i] <= '\r'))) i++;
            if (i < text.Length && text[i] == '-') return false;
            if (i < text.Length && text[i] == '+') i++;
            long port = 0;
            int digits = 0;
            for (; i < text.Length && text[i] >= '0' && text[i] <= '9'; i++, digits++)
                if (port <= 65535) port = port * 10 + (text[i] - '0');
            return digits > 0 && port >= 1 && port <= 65535;
        }

        // [Coop] Peer: up to eight partners separated by semicolons, read into 64 bytes.
        public static bool PeerListOk(string list)
        {
            if (list == null) return true;
            if (list.Length > 63) list = list.Substring(0, 63);
            int dialled = 0;
            foreach (var one in list.Split(';'))
            {
                if (one.Length == 0 || dialled >= 8) continue;
                if (!PeerOk(one)) return false;
                dialled++;
            }
            return true;
        }

        const string HostNpcsText = "HostNPCs=1 needs MPUniformStreams=1 and SyncAllObjects=0. As it is, " + CoopHalfGone +
            ". Set MPUniformStreams=1 and SyncAllObjects=0, or HostNPCs=0.";

        // Warnings for Expert page rows, which come from the file and the templates.
        public static Func<Model, string> ExpertWarning(string section, string key)
        {
            switch ((section + "." + key).ToLowerInvariant())
            {
                case "coop.enabled":
                    return m => m.Flag("Coop.Enabled", false) ? null
                        : "Off: the whole co-op half stays off, with no main menu entries, multiplayer maps, bots, shop, HUD or notices. Set it to 1. Only the co-op launchers that set DS2COOP start it anyway.";
                case "coop.hostnpcs":
                case "coop.syncallobjects":
                    return m => HostNpcsBlocked(m) ? HostNpcsText : null;
                case "coop.mpuniformstreams":
                    return m => Lines(HostNpcsBlocked(m) ? HostNpcsText : null,
                        m.On("Coop.SuitSync") && !m.Flag("Coop.MPUniformStreams", false) ? "Share suits (Co-op page) is forced off without it. Set it to 1." : null);
                case "coop.peer":
                    return m => PeerListOk(m.Value("Coop.Peer")) ? null
                        : "Not ip:port: " + CoopHalfGone + ". Enter addresses like 100.101.102.103:27015, several separated by semicolons, or leave it empty.";
                case "coop.deathsync":
                    return m => m.On("Coop.MirrorDeath") && !m.Flag("Coop.DeathSync", false) ? "Off: Die together (Co-op page) is forced off. Set it to 1." : null;
                default:
                    return null;
            }
        }

        // The folder of the opened INI. In plugins\ the game folder is its parent, so the
        // Outbreak archive can be looked for; anywhere else nothing is claimed.
        public static string IniFolder;
        public static bool? OutbreakInstalled()
        {
            if (string.IsNullOrEmpty(IniFolder)) return null;
            var dir = new System.IO.DirectoryInfo(IniFolder);
            if (!dir.Name.Equals("plugins", StringComparison.OrdinalIgnoreCase) || dir.Parent == null) return null;
            if (!System.IO.File.Exists(System.IO.Path.Combine(dir.Parent.FullName, "deadspace2.exe")) &&
                !System.IO.File.Exists(System.IO.Path.Combine(dir.Parent.FullName, "DS2DAT0.DAT"))) return null;
            return System.IO.File.Exists(System.IO.Path.Combine(dir.Parent.FullName, "DS2DAT12.DAT"));
        }

        static string MapWarning(Model m)
        {
            string map = SurvivalMapOf(m);
            if (!KnownMap(map)) return "No map is called that, so no map ever gets waves. Use one of: " + MapList + ".";
            if (IsAny(map)) return null;
            if (map.Trim().StartsWith("pdlc_", StringComparison.OrdinalIgnoreCase) && OutbreakInstalled() == false)
                return map.Trim() + " is an Outbreak map, and this game has no DS2DAT12.DAT (it comes with Mark's Dead Space 2 Multiplayer). The map is not in the map picker, so no map gets waves. Set it to any, or install the Outbreak maps.";
            if (m.On("Menu.Enabled"))
                return "Only " + map + " gets waves: every other map and arena in the main menu's map picker has no enemies. Set it to any.";
            string visit = m.Get("MpMap.Map").Trim();
            if (m.On("MpMap.Enabled") && visit.Length > 0 && !visit.Equals(map, StringComparison.OrdinalIgnoreCase))
                return "The visit key loads " + visit + " (Multiplayer page), which gets no waves. Set it to any or " + visit + ".";
            return null;
        }

        static string MenuWarning(Model m)
        {
            if (!m.On("Menu.Enabled")) return null;
            string coop = CoopHalfOff(m);
            if (coop != null) return "The main menu stays as it is: " + CoopHalfGone + ". " + coop;
            if (!m.On("MpMap.Enabled")) return "Needs the multiplayer map visit (Multiplayer page); without it the main menu stays as it is. Turn it on.";
            string director = DirectorOff(m);
            return director == null ? null : "No map in the map picker gets waves while " + director;
        }

        // Bonuses that never shrink (fade 0 or a 100 % floor) and no run limit: a good
        // team never runs out of time (survival.h FadedBonusMs, MaxRunSeconds).
        static Func<Model, string> Endless(string section)
        {
            return m =>
            {
                bool fades = m.Int(section + ".BonusFadeSeconds") > 0 && m.Int(section + ".BonusFloorPercent") < 100;
                return fades || m.Int(section + ".MaxRunSeconds") > 0 ? null
                    : "Time bonuses never shrink and the run has no time limit, so a fast run can go on for ever. Set the bonus fade above 0 (with a floor below 100 %) or the longest run above 0.";
            };
        }

        // [Mercenaries] / [Zone] MaxRunSeconds: 0 = never, 1 to 119 are raised to 120.
        static Option MaxRun(string section, long def, string title)
        {
            string id = section + ".MaxRunSeconds";
            var endless = Endless(section);
            return C(Survival, section, "MaxRunSeconds", def, 0, 7200, title,
                    "The run ends after this long whatever the clock says. 0 = never; values below 120 are raised to 120.")
                .Adjust(v => v < 0 ? 0 : v > 7200 ? 7200 : v > 0 && v < 120 ? 120 : v)
                .Warn(m =>
                {
                    long v = m.Int(id);
                    return Lines(v > 0 && v < 120 ? "The plugin raises this to 120." : null, endless(m));
                });
        }

        static string ArenaWarning(Model m)
        {
            if (!m.On("Arena.Arenas")) return null;
            if (!m.On("Menu.Enabled")) return "Does nothing while Survival in the main menu is off: the arenas are picked there.";
            string director = DirectorOff(m);
            if (director != null) return "An arena locks its doors and gets no waves while " + director;
            string map = SurvivalMapOf(m);
            if (IsAny(map)) return null;
            bool arena = KnownMap(map) && map.StartsWith("arena_", StringComparison.OrdinalIgnoreCase);
            return "Survival map (above) is " + map + ", so " + (arena ? "every other arena" : "every arena") +
                " locks its doors and gets no waves. Set Survival map to any.";
        }

        public static void Add(List<Option> list)
        {
            Action<Option> add = list.Add;

            // ---- Co-op
            add(T(Coop, "Coop", "JoinAddress", "", "Join address",
                "The host's address and game port, for example a Tailscale address like 100.101.102.103:27015. The host leaves it empty. The game uses UDP on that port, port + 1000 and port + 2000.", Address)
                .Under("Connection")
                .Warn(m => m.Get("Coop.JoinAddress").Length == 0 || PeerOk(m.Get("Coop.JoinAddress")) ? null
                    : "Join co-op refuses this address: it takes an IPv4 address and the host's port, like 100.101.102.103:27015, not a host name."));
            add(Key(Coop, "Coop", "CatchUpKey", 0, "Catch-up key",
                "Puts your Isaac next to a partner when the level cut you off, for example behind a barrier built for one player. With more players each press goes to the next partner.",
                v => v < 0 || v > 255 ? 0 : v));
            add(Key(Coop, "Menu", "HelpKey", 112, "Key list",
                "Shows a page with every key of the mod, in menus and levels. The same key hides it.",
                v => v < 0 || v > 255 ? 0 : v));
            add(B(Coop, "Coop", "PauseKeepsRunning", 0, "Pause keeps the world running",
                "While a partner is connected, the pause menu does not stop the game, as in a multiplayer match.")
                .Under("Shared world"));
            add(B(Coop, "Coop", "SuitSync", 0, "Share suits",
                "Partners see the suit you wear, and your suit changes reach them. Needs [Coop] MPUniformStreams on (Expert page).")
                .Warn(m => m.On("Coop.SuitSync") && !m.Flag("Coop.MPUniformStreams", false)
                    ? "Forced off while [Coop] MPUniformStreams is off (Expert page). Set MPUniformStreams=1." : null));
            add(B(Coop, "Coop", "LoadoutSync", 0, "Share weapons",
                "A partner's Isaac carries the weapons its player carries."));
            add(B(Coop, "Coop", "HelmetSync", 1, "Share the helmet",
                "A partner's helmet folds open or closed the way its player's does."));
            add(B(Coop, "Coop", "MirrorDeath", 0, "Die together",
                "When a partner dies, everybody goes through the death and restarts at the same checkpoint, so nobody drifts apart. Needs [Coop] DeathSync on (Expert page).")
                .Warn(m => m.On("Coop.MirrorDeath") && !m.Flag("Coop.DeathSync", false)
                    ? "Forced off while [Coop] DeathSync is off (Expert page). Set DeathSync=1." : null));
            add(B(Coop, "Coop", "ShareTormentorArm", 0, "Share the Tormentor's arm",
                "In the Tormentor fight every hit on its arm counts on all machines, so the grab ends for everybody at once. Every player needs it on."));
            add(B(Coop, "Coop", "LiftWait", 0, "Lifts wait for everybody",
                "A lift button waits until every partner stands in the cabin, a minute at most, then the lift goes anyway."));
            add(B(Coop, "Menu", "CampaignCoop", 1, "Co-op campaign in the main menu",
                "Single player becomes co-op: whoever starts or loads a game hosts, and \"previously on Dead Space\" becomes join co-op. A joiner arrives at the host's next checkpoint restart; his own saves stay untouched.")
                .Under("Levels, doors and loading")
                .Warn(m => m.On("Menu.CampaignCoop") && (!m.On("Menu.Enabled") || !m.On("MpMap.Enabled"))
                    ? "Does nothing while Survival in the main menu (Survival page) or the multiplayer map visit (Multiplayer page) is off." : null));
            add(B(Coop, "Level", "FollowHost", 1, "Follow the host's level",
                "A client loads the map the host plays. After joining only a new map is followed, so crossing a checkpoint reloads nobody."));
            add(B(Coop, "Checkpoint", "FollowRestart", 1, "Restart with the host",
                "When the host restarts from a checkpoint (pause menu or death), the clients restart too."));
            add(B(Coop, "Loading", "SyncWithPartners", 0, "Start levels together",
                "A machine that finished loading keeps its loading screen up until every partner has loaded the same map, after level changes and checkpoint restarts alike."));
            add(N(Coop, "Loading", "SyncTimeoutMs", 30000, 0, 600000, "Loading wait limit (ms)",
                "After this long the level starts anyway, for example when a partner never connects."));
            add(B(Coop, "Streams", "PinPartnerStreams", 0, "Keep partners' rooms loaded",
                "When your area switches, the rooms a partner still stands in stay loaded instead of being dropped. Rooms may stay loaded a little longer."));
            add(B(Coop, "Streams", "DoorCullsFollowUs", 0, "Doors never hide your room",
                "A door a partner shut from the other side no longer hides the room you stand in."));
            add(B(Coop, "Gate", "Enabled", 1, "Nobody rides alone",
                "Progress that would take a player somewhere (a lift, a one-way door, a checkpoint) waits until every player got there, with an on-screen notice. A timeout lets it through, so progress is delayed, never lost."));
            add(B(Coop, "Mirror", "DoorsWaitForPartners", 1, "Doors wait for partners",
                "A door opens for everybody at once when every partner has reached it, as in Dead Space 3. After a long wait it opens anyway."));
            add(B(Coop, "Cutscene", "HidePartners", 1, "Hide partners in cutscenes",
                "While your Isaac plays a scripted scene, partner bodies are hidden, so each screen shows one Isaac.")
                .Under("Names and scenes"));
            add(C(Coop, "CutsceneSpeed", "Mode", 1, 0, 2, "Cutscene fast-forward",
                "0 off, 1 fast while the key or pad button below is held, 2 every cutscene plays fast. Only cinematics: an aiming part plays at normal speed, and a QTE too unless it passes by itself (below). The whole game runs faster meanwhile, spoken lines too, so they may overlap. In co-op every player in the scene runs it at the same speed, and anybody in it can hold the key."));
            add(Dec(Coop, "CutsceneSpeed", "Speed", "3", 1.25, 50, "Cutscene fast-forward speed",
                "How many times as fast (3 = three times, 30 = thirty times). Above about 10x the guard below may hold a slow frame lower."));
            add(Key(Coop, "CutsceneSpeed", "Key", 32, "Cutscene fast-forward key", "Held, it fast-forwards a cutscene (Space by default; Space is also the stomp, so a key still held when the scene ends stomps once).", null));
            add(T(Coop, "CutsceneSpeed", "Pad", "Y", "Cutscene fast-forward pad button",
                "Held on a controller, it fast-forwards a cutscene: A B X Y LB RB Back Start L3 R3 Up Down Left Right, joined with + for a combination, none for no button."));
            add(B(Coop, "CutsceneSpeed", "AllInScene", 1, "Fast-forward only with everybody in the scene",
                "Co-op: a cutscene only plays fast while every partner is in it. A partner elsewhere in the level would otherwise see the world around him run faster."));
            add(B(Coop, "CutsceneSpeed", "AutoQte", 1, "QTEs pass by themselves while fast",
                "While a cutscene plays fast, a button prompt (QTE) in it passes by itself and the scene keeps its speed. Off: the prompt plays at normal speed and you press it. A struggle or shake-off without a button prompt always plays at normal speed."));
            add(C(Coop, "CutsceneSpeed", "MaxStepMs", 1000, 0, 5000, "Fast-forward step guard (ms)",
                "One frame never hands the game more than this many milliseconds of game time (real frame time times the speed). At 60 fps 1000 allows 60x, at 30 fps 30x; a slow frame or a hitch is held lower for that moment. 0 = no guard (100 is the lowest guard). In co-op the slowest machine in the scene sets it."));
            add(C(Coop, "CutsceneSpeed", "RampMs", 300, 0, 3000, "Fast-forward ramp (ms)",
                "The speed climbs to its target over this many milliseconds when you start holding (0 = at once). It always drops back to normal at once."));
            add(B(Coop, "Nameplate", "Enabled", 1, "Nameplates",
                "Partners' and bots' names over their heads on the multiplayer maps. The campaign has none."));
            add(B(Coop, "Marks", "Enabled", 1, "Waypoints on screen",
                "The Hold the Zone zone and the Mercenaries time capsules as markers on the screen with their distance, at the edge with an arrow when out of view."));
            add(T(Coop, "Nameplate", "Name", "", "Your name",
                "The name partners see over your head, printable ASCII, 8 characters at most (a longer one, a Steam name too, is cut off). Empty: your Steam profile name on the Steam game, else PLAYER 1, PLAYER 2 and so on by seat (EA App players: type your name here).",
                v => Validators.PlainText(v, 8)));
            add(T(Extras, "Visuals", "RigColor", "stock", "RIG colour",
                "The health bar on the back of your suit, any suit: stock, red, orange, yellow, lime, green, blue, purple, pink, white or gray. Only on your screen. Read at the start of the game.",
                SuitColor)
                .Under("Colours"));
            add(B(Coop, "CameraTools", "Enabled", 0, "Trailer camera",
                "A free camera flown with a gamepad while you keep playing Isaac with keyboard and mouse, slow motion and a camera path recorder. F6 or both sticks: free camera; F5 or A: slow motion; F4 or Back: stop time; F2 or X: record a path; F3 or Y: play it. LB/RB tilt, Start+LB/RB zoom, D-pad up/down flying speed, D-pad left/right game speed (Page Up/Down and Home/End on the keyboard). Every key and pad button can be changed on the Expert page."));
            add(T(Extras, "Visuals", "StasisColor", "stock", "Stasis colour",
                "The stasis shot, its blast and the frozen glow, also the stasis canisters. Same colours as the RIG. Read at the start of the game.",
                SuitColor));
            add(T(Extras, "Visuals", "KinesisColor", "stock", "Kinesis colour",
                "The kinesis beam and its flashes. Same colours as the RIG.",
                SuitColor));
            add(B(Extras, "Visuals", "KinesisThrowTrail", 0, "Kinesis colour on thrown objects",
                "Also colours the trail of objects you throw. Enemy blades share that trail and take the colour too."));
            add(B(Extras, "Visuals", "Borderless", 0, "Borderless window",
                "The game runs windowed with its window covering the whole monitor, no frame. Also in the game: Visuals > Fullscreen > Borderless."));
            add(B(Extras, "Visuals", "RigHealthDarken", 0, "RIG health: darker, not yellow/red",
                "The RIG's health bar keeps its colour and grows darker as your health goes, instead of turning yellow and red."));
            add(B(Extras, "Visuals", "RgbCycle", 0, "Rainbow holograms",
                "The RIG menu, tutorial boxes, air timer, store message, ammo counter, laser and stasis cycle through the rainbow."));
            add(C(Extras, "Visuals", "RgbCycleSeconds", 6, 1, 120, "Rainbow: seconds per cycle", "How long the colours take to go once round."));
            add(T(Extras, "Visuals", "LaserColor", "stock", "Aiming laser colour",
                "The aiming laser of every gun. The red laser of an empty clip stays.",
                SuitColor));
            add(T(Extras, "Visuals", "WeaponColor", "stock", "Weapon effect colour",
                "Muzzle flashes, shots, beams and impacts of every gun. One key per gun on the Expert page (PlasmaCutterColor and so on) overrides it.",
                SuitColor));
            add(T(Extras, "Visuals", "BloodColor", "stock", "Blood colour",
                "Blood sprays, drips, gore chunks and decals. Green acid and orange bile stay. Blood painted into the levels and on cut limbs stays red.",
                SuitColor));
            add(T(Extras, "Visuals", "VisorColor", "stock", "Visor colour",
                "The glow of your helmet visor, with the same colours. It also tints the lens flares the visor shares with some lamps, as the TexMod colour packs do. Read at the start of the game.",
                SuitColor));
            add(B(Coop, "Coop", "BackgroundFullSpeed", 0, "Full speed in the background",
                "Windows may not slow the game down while its window is in the background. Needed when two copies run on one PC.")
                .Under("Two copies on one PC, timeouts and crashes"));
            add(B(Coop, "Coop", "FocusInputOnly", 0, "Input only in the focused window",
                "While another window has the focus, this copy ignores keyboard, pad and mouse, so two copies on one PC do not both act on every key. Without its own line it follows Full speed in the background.")
                .From("Coop.BackgroundFullSpeed"));
            add(C(Coop, "Coop", "PeerTimeoutMs", 30000, 10000, 120000, "Partner timeout (ms)",
                "A partner who sends nothing this long loses his seat and is removed. Loading screens do not count.")
                .Warn(m => m.Flag("Coop.PeerTimeout", false) ? null
                    : "Does nothing while [Coop] PeerTimeout is off (Expert page). Set PeerTimeout=1."));
            add(B(Coop, "Coop", "CrashDumps", 0, "Crash dumps",
                "A crash writes a dump and a short report, into C:\\DS2CrashDumps when that folder exists, else into the game folder. Useful for bug reports."));
            add(B(Coop, "Coop", "ConfigCheck", 1, "Compare settings with partners",
                "On joining, each machine compares this file and its plugin build with the others and says on screen whether they match; the log lists every setting that differs."));
            add(B(Coop, "Coop", "Network", 0, "Start a network session at launch (manual setup)",
                "Not needed to play together: host co-op and join co-op in the main menu start the network for that game by themselves. On: the game opens a session as soon as it starts and dials the partners listed under Peer (Expert page), the old setup for test launchers.")
                .Under("Manual setup")
                .Warn(WhenCoopHalfOff(null, "Nothing on this page works")));

            add(B(Coop, "Chat", "Enabled", 1, "Text chat",
                "The chat key opens a line at the lower left; typing goes to it, not to the game. Enter sends to everybody, Esc cancels.")
                .Under("Chat"));
            add(Key(Coop, "Chat", "Key", 89, "Chat key", "The key that opens the chat line (Y by default).", null));
            add(C(Coop, "Chat", "ShowSeconds", 10, 2, 120, "Chat lines stay (s)", "How long a chat line stays on screen before it fades."));
            add(B(Coop, "Scoreboard", "RigMissionPage", 1, "Scoreboard on the RIG's mission page",
                "The RIG menu's mission page lists every player (name and kills; up / down picks one) with the picked player's stats on the right: kills by gun, melee and kinesis, chain kills, accuracy, damage taken. The game's objectives follow as the last rows. Off: the page shows only the objectives.")
                .Under("Scoreboard"));

            // ---- Look & Extras
            add(B(Extras, "Menu", "RedInGameMenus", 1, "Red in-game menus",
                "The pause menu, settings, popups, RIG holograms and loading screens in red. Off: the game's own blue. Needs the red copies in the randomizer folder; a missing copy keeps its part blue.")
                .Under("Menus"));
            add(T(Extras, "Menu", "FrontendColours", "red", "Main menu colours",
                "red or stock. The main menu, the map picker and the suit screens in red, or the same screens in the game's own blue. Applies with the game mode row below; stock needs randomizer\\ds2coop_frontend_stock.str, else red stays.",
                FrontendColour)
                .Warn(m => m.On("Menu.NativeModeRow") ? null : "Does nothing while the game mode row is off: without it the game shows its own main menu."));
            add(B(Extras, "Menu", "NativeModeRow", 1, "Game mode row, title logo and map pictures",
                "The mod's own copy of the main menu: a game mode row above the map, the DEAD SPACE 2 UNITED logo, pictures for the campaign arenas and the extra suit screens. Needs randomizer\\ds2coop_frontend.str, which comes with the mod. Off: the game's own main menu, and the mode shows in the map row."));
            add(B(Extras, "Menu", "TextAssets", 1, "Game fonts copy",
                "The game's fonts from the mod's copy: the button prompts below, and the Unitology font loaded for a test. Read when the game starts."));
            add(T(Extras, "Menu", "ButtonPrompts", "ps3", "Controller prompts",
                "ps3 or xbox. ps3 draws the prompts as the PS3 version does; it needs the PS3 button font extracted at install, else the prompts stay Xbox. Read when the game starts.",
                ButtonPrompt)
                .Warn(m => m.On("Menu.TextAssets") ? null : "Does nothing while the game fonts copy is off."));
            add(Key(Extras, "Menu", "ButtonPromptsKey", 122, "Switch prompts key",
                "Switches the controller prompts between PS3 and Xbox while you play. Needs the PS3 button font extracted at install. The next start uses the setting above again.",
                v => v < 0 || v > 255 ? 0 : v));
            add(B(Extras, "Menu", "MapPictures", 1, "Map pictures",
                "Pictures for the campaign arenas in the map picker and the lobby. Needs the game mode row."));
            add(B(Extras, "Turret", "Enabled", 1, "Turret",
                "A turret you put down and pick up with its key. It shoots the necromorphs around you, never a player or a bot. Only you see it in co-op.")
                .Under("Turret and gadgets"));
            add(Key(Extras, "Turret", "Key", 102, "Turret key",
                "Puts the turret down and picks it up again.", v => v < 0 || v > 255 ? 0 : v));
            add(B(Extras, "Gadgets", "StasisMineEnabled", 1, "Stasis mine",
                "A mine that puts every necromorph near it into stasis when one comes close, then recharges."));
            add(Key(Extras, "Gadgets", "StasisMineKey", 103, "Stasis mine key",
                "Puts the mine down; the same key next to it takes it back.", v => v < 0 || v > 255 ? 0 : v));
            add(B(Extras, "Gadgets", "HealFieldEnabled", 1, "Heal field",
                "A field that heals you and the bots standing in it for a few seconds, then recharges."));
            add(Key(Extras, "Gadgets", "HealFieldKey", 104, "Heal field key",
                "Puts the heal field down.", v => v < 0 || v > 255 ? 0 : v));
            add(B(Extras, "Gadgets", "PadGadgets", 1, "Gadgets on the d-pad (hold A)",
                "Controller: hold A and press the d-pad to place gadgets: up = turret, left = stasis mine, right = heal field. The d-pad does not change guns while A is held."));
            add(C(Extras, "Gadgets", "DpadMenuProbe", 0, 0, 2, "Research: d-pad menu probe",
                "For the gadget menu on the game's own d-pad menu. 1: after each d-pad press the game gets (or weapon key 1..4), logs the gun in hand, the weapon slots' icons and every UI element and text the game puts up for 2 s (\"dpad probe\" lines in DS2United.log). 2: also hands the game the gun in hand's own d-pad direction when the gadget menu comes up (A held). 0: off."));
            add(B(Extras, "Gadgets", "Story", 1, "Turret and gadgets in the story",
                "Off: the turret, the stasis mine and the heal field only work in the game modes, and the campaign plays as shipped."));
            add(B(Extras, "Voices", "Enabled", 1, "Voice packs",
                "Players and bots speak recorded lines from plugins\\voices (pain, reloads, kills, low health). Without a pack in that folder nothing changes.")
                .Under("Voices"));
            add(C(Extras, "Voices", "Volume", 100, 0, 200, "Voice volume (%)",
                "Applies live while voice packs are running, on top of the game's own voice slider."));
            add(B(Extras, "Voices", "Subtitles", 1, "Voice subtitles",
                "Subtitles for upcoming voice lines. Applies live."));
            add(B(Extras, "Voices", "MuteIsaac", 1, "Mute Isaac's own voice",
                "Applies live while voice packs are running. Mutes Isaac's pain and effort sounds while a pack speaks for him. The breathing stays."));
            add(C(Extras, "Regen", "Mode", 0, 0, 2, "Ubermorph: limb regrowth",
                "Applies live. 0 = the game's rule, 1 = never, 2 = at once when a part is gone."));
            add(C(Extras, "Regen", "DelaySeconds", 0, 0, 600, "Ubermorph: regrowth delay (s)",
                "Applies live to the next regrowth check. This much time must pass after the last cut. 0 = none."));
            add(C(Extras, "Coop", "FadeBlockingAlpha", 25, 0, 95, "Players in the camera's way: opacity (%)",
                "A partner or bot between your camera and your Isaac fades to this opacity on your screen."));
            add(B(Extras, "Voip", "Enabled", 1, "Proximity voice chat",
                "Talk to your partners in co-op: you hear them from where their Isaac stands, quieter with distance and muffled behind walls. Use a headset.")
                .Under("Voice chat"));
            add(C(Extras, "Voip", "Mode", 1, 0, 2, "Voice chat: how you talk",
                "0 = listen only (your microphone stays closed), 1 = voice activation, 2 = push to talk."));
            add(C(Extras, "Voip", "TalkKey", 84, 1, 254, "Voice chat: push-to-talk key",
                "The key's Windows virtual-key code: 84 = T, 86 = V, 20 = Caps Lock, 18 = Alt."));
            add(C(Extras, "Voip", "Threshold", 700, 50, 10000, "Voice chat: activation level",
                "How loud you must be to be sent. Raise it if room noise gets through, lower it if your first words are cut."));
            add(C(Extras, "Voip", "MicGain", 100, 10, 800, "Voice chat: microphone level (%)",
                "Makes your voice louder or quieter for your partners."));
            add(C(Extras, "Voip", "Volume", 100, 0, 300, "Voice chat: partners' volume (%)",
                "On top of the game's own voice slider."));
            add(C(Extras, "Voip", "Range", 40, 0, 300, "Voice chat: range (m)",
                "Partners further away than this are not heard. 0 = everyone everywhere."));
            add(B(Extras, "Dementia", "Enabled", 0, "Dementia",
                "A sanity meter: fighting alone fills it, staying with a partner or bot drains it. Its stages bring hallucinations only you see and hear. Experimental.")
                .Under("Dementia"));
            add(T(Extras, "Dementia", "Modes", "survival", "Dementia in",
                "survival = the game modes only, all = story co-op too.", DementiaModes));
            add(B(Extras, "Dementia", "Flashes", 1, "Blackouts and white flashes",
                "Off is gentler on the eyes: no full blackouts and no white flashes."));
            add(B(Extras, "Dementia", "MarkerText", 1, "Marker script",
                "As your mind goes, the game's text starts flickering into the Markers' script: a few letters at first, half of them at the last stage."));
            add(C(Extras, "Dementia", "Pace", 100, 25, 400, "Hallucination pace (%)",
                "How often hallucinations come. 200 = twice as often."));
            add(C(Extras, "Difficulty", "Pick", 1, 0, 2, "Ask for the difficulty",
                "How the map picker asks for the difficulty of a game mode: 0 = not at all (the current one plays), 1 = the game's difficulty screen after the map, 2 = a third row in the map picker (needs the game mode row).")
                .Under("Difficulty"));
            add(B(Extras, "Difficulty", "AllowHardcore", 0, "Hard Core in the game modes",
                "Off: Hard Core stays a story difficulty."));
            add(B(Extras, "Difficulty", "LockInMatch", 1, "Keep the difficulty during a match",
                "The pause menu cannot change the difficulty while a game mode runs."));
            add(B(Extras, "Debug", "Enabled", 1, "Debug menu",
                "A menu with chapter jumps, credits, power nodes and test switches. It counts as a cheat: a run that used it pays no XP. Saves stay held after a chapter jump.")
                .Under("Debug menu"));
            add(Key(Extras, "Debug", "Key", 45, "Debug menu key",
                "Opens and closes the debug menu. 45 = Insert.", v => v < 0 || v > 255 ? 0 : v));
            add(B(Extras, "Debug", "PadHold", 1, "Hold Y opens the debug menu",
                "On a controller, holding Y opens and closes the debug menu: on the title screen, in the menus, the pause menu and at loading screens, not in play or in the settings. B closes, LB/RB change the tab, the d-pad picks, A uses. A short press still reaches the game."));
            add(B(Extras, "Debug", "DumpImage", 0, "Research: dump the game's code",
                "At the next start the game's unpacked code is written once to plugins\\DS2Image.bin (about 24 MB) for disassembly on this PC. Keep it private."));
            add(B(Extras, "Debug", "FxProbe", 0, "Research: log every effect",
                "Every effect the game starts is logged once with its owner and whether its copy has its own colour (fx probe lines in DS2United.log). Read only."));
            add(B(Extras, "Debug", "DetonatorLinkEffect", 1, "Effect test: line to Detonator mines", "While the debug effect test runs, its current effect is also drawn from Isaac's left hand to each Detonator mine."));
            add(B(Extras, "Debug", "DecompressionProbe", 0, "Research: decompression probe",
                "Logs a real window decompression in the campaign, and the first enemy of each kind a Line Gun mine catches: its decompression component and that component's methods (\"linegun: vacuum probe\" lines in DS2United.log). Needed for the mine's blown-into-vacuum animation. Read only."));
            add(C(Extras, "Debug", "PadHoldMs", 700, 200, 3000, "Controller hold time (ms)",
                "How long Y (the debug menu) or X (the server browser) must be held."));
            add(B(Extras, "Browser", "PadHold", 1, "Hold X opens the server browser",
                "On a controller, holding X opens and closes the server browser: on the title screen, in the menus, the pause menu and at loading screens, not in play or in the settings. B closes, LB/RB change the tab, X refreshes. Passwords and names still need the keyboard."));
            add(B(Extras, "Browser", "AutoPublish", 1, "Host Co-op publishes the game",
                "Picking Host Co-op in the main menu publishes the game in the server browser by itself (named after you, in the public list unless ListPublicly=0)."));
            add(B(Extras, "SpawnEditor", "Enabled", 1, "Spawn editor",
                "An overlay panel that places extra enemies (DS2ExtraSpawns.tsv) where you stand: chains of points that activate each other, random or multiplied enemies, and a chance by the seed that a point is there. Needs ExtraSpawns=1 in the randomizer to spawn them. Also the debug menu's TEST tab.")
                .Under("Spawn editor"));
            add(Key(Extras, "SpawnEditor", "Key", 111, "Spawn editor key",
                "Opens and closes the spawn editor. 111 = Numpad /; 0 = only the debug menu row.", v => v < 0 || v > 255 ? 0 : v));
            add(C(Extras, "SpawnEditor", "ShowZones", 2, 0, 2, "Spawn zones on the screen",
                "Each spawn point of this level as a ring on the floor at its radius, with its name, distance and state. 0 = never, 1 = while the spawn editor is open, 2 = also while playing with ExtraSpawns on.")
                .Adjust(v => v < 0 || v > 2 ? 2 : v));

            // ---- Bots
            add(B(Bots, "Bot", "Enabled", 0, "Companion bots",
                "Bots join a few seconds after the level stands, solo or as the host. They follow you, fight, pick up items and heal, and they cannot die.")
                .Under("Squad")
                .Warn(WhenCoopHalfOff("Bot.Enabled", "No bot joins")));
            add(C(Bots, "Bot", "Count", 1, 1, 3, "Number of bots",
                "How many bots at once. Online, every human partner takes one bot's seat (four players at most)."));
            add(B(Bots, "Bot", "Profiles", 0, "Personalities",
                "Each bot gets its own name, reaction time, aim, courage and pace (Bot 1 to Bot 3 personality, below). Off: every bot is the same and reacts at once."));
            add(B(Bots, "Bot", "AnticsEnabled", 1, "Antics",
                "Lets the bots do the playful things their profiles allow while nothing is going on. Off: none for any bot."));
            add(B(Bots, "Bot", "HideInScenes", 0, "Hide in cutscenes",
                "Bots disappear while you play a scripted sequence and come back after it. Which kinds of scenes is set on the Expert page."));
            add(Key(Bots, "Bot", "Key", 0, "Send away and call back",
                "Sends the bots away and calls them back.", null));
            add(Key(Bots, "Bot", "CallKey", 0, "Call key",
                "Brings the bots to you at once. It also ends Hold and Go there.", null));
            add(Key(Bots, "Bot", "FollowHoldKey", 97, "Follow / hold key",
                "The bots hold the spot they stand on; pressed again they follow you.", null));
            add(Key(Bots, "Bot", "GoThereKey", 98, "Go there key",
                "The bots walk to the point under your crosshair (up to 40 m) and hold there until you press follow.", null));
            add(Key(Bots, "Bot", "AttackTargetKey", 99, "Attack target key",
                "The necromorph under your crosshair is every bot's target for 20 s or until it dies.", null));
            add(Key(Bots, "Bot", "FireHoldKey", 100, "Hold fire key",
                "Holding fire, the bots only fight what attacks them or you. Pressed again: fire at will.", null));
            add(Key(Bots, "Bot", "VanguardKey", 101, "Attack formation key",
                "Switches between cover (bots behind you) and attack (bots go ahead and close in).", null));
            add(B(Bots, "Bot", "Kinesis", 0, "Kinesis throws",
                "In a fight a bot now and then grabs a loose object with kinesis and throws it at its target. Experimental.")
                .Under("Fighting"));
            add(B(Bots, "Bot", "InfiniteAmmo", 0, "Infinite ammo",
                "Every gun a bot carries keeps three clips in reserve. It still has to reload."));
            add(B(Bots, "Bot", "HumanAim", 1, "Human aim",
                "A short pause before the first shot at a new target, an aim that settles and a little wander while tracking. Off: the aim goes straight to the target."));
            add(B(Bots, "Bot", "HumanSenses", 1, "Human senses",
                "A bot sees enemies only inside its view cone with a clear line, and hears them within a few metres. Off: it sees every enemy in its line of sight at once."));
            add(N(Bots, "Bot", "HealBelowPercent", 60, 0, 100, "Heal below (%)",
                "A bot uses a med pack below this much health. A bot's profile can set its own value."));
            // 0.1.3.274 (the user: "move mortal bots to the bots catagory"; it was on the Expert page)
            add(B(Bots, "Bot", "Mortal", 0, "Mortal bots",
                "On: the bots can die. A dead bot stays down until the end of the survival wave, the next checkpoint in the story, or 'Mortal bots: back after' in modes without waves and the breaks. The host's setting counts. Off: the bots never die outside Versus and necro games."));
            add(C(Bots, "Bot", "MortalRespawnMs", 30000, 5000, 300000, "Mortal bots: back after (ms)",
                "Modes without waves and the breaks between waves: a dead bot comes back this many milliseconds after its death."));
            add(B(Bots, "Bot", "NoBotFriendlyFire", 1, "No friendly fire between bots",
                "A bot's shots, swings and stomps never hurt another bot. You can still be hit by a bot."));
            add(B(Bots, "Bot", "PlayerCollision", 1, "Bots collide with you",
                "On: you and the bots bump into each other as usual. Off: Isaacs walk through one another."));
            add(B(Bots, "Bot", "Suit", 0, "Own suits",
                "Each bot wears a suit you own (worn or in your safe), its favourites first and none that you or another bot wears. Off: the bots wear your suit.")
                .Under("Gear and credits"));
            add(B(Bots, "Bot", "Bench", 0, "Upgrade at the bench",
                "Power nodes a bot picks up are its own; when you leave a bench it spends them on its guns. The upgrade trees are shared, so your guns of that kind gain too."));
            add(B(Bots, "Bot", "Store", 0, "Shop at the store",
                "Credits a bot picks up are its own; when you leave a store it buys med packs and ammo for its guns."));
            add(B(Bots, "Bot", "UseKiosks", 0, "Walk to the kiosks",
                "After you leave a bench or a store, the bots walk up and use it one at a time with the real animation. Off: they buy straight away."));
            add(B(Bots, "Bot", "BuyGuns", 0, "Buy guns",
                "At a store visit each bot buys one gun the story has unlocked, with its own credits and its favourites first."));
            add(C(Bots, "Bot", "CreditShare", 0, 0, 200, "Credit share (%)",
                "Each bot gets this percent of every credit find of yours, and you get this percent of every find of a bot. 0 = off."));
            add(B(Bots, "Bot", "PerSaveInventory", 1, "Keep bot gear per save",
                "Each campaign save keeps the bots' credits, power nodes, guns and suit in DS2BotSaves next to the plugins, and a death restart rolls them back like you. Off: they keep it for the session only."));
            add(B(Bots, "Bot", "AutoTeleport", 0, "Catch up by teleport",
                "Bots far from you, left outside your lift or behind after a scene are put next to you.")
                .Under("Following and looting"));
            add(B(Bots, "Bot", "StompCorpses", 1, "Stomp corpses for loot",
                "After a fight the bots stomp fresh corpses near them and you until the loot drops, and pick it up. A corpse you stand at is yours."));
            add(B(Bots, "Bot", "LootContainers", 1, "Open crates and lockers",
                "When calm, the bots open supply crates and lockers near you and pick up what drops. Locked ones and those the level needs stay shut."));

            // ---- Bots: the personalities ([Bot1] to [Bot3], src/runtime_coop_bot.inc LoadProfile and BuiltInProfile)
            string[] botNames = { "Vasquez", "Novak", "Harlan" };
            string[] botLooks = { "the quick one, close and up front", "the calm marksman, a little farther out", "the careful one who watches your back" };
            for (int b = 0; b < 3; b++)
            {
                string sec = "Bot" + (b + 1), who = "Bot " + (b + 1);
                Func<Model, string> profilesOff = Needs("Bot.Profiles", "Only used with Personalities on.");
                add(T(Bots, sec, "Name", botNames[b], who + ": name", "Shown in the log and in its notices. The built-in " + who.ToLowerInvariant() + " is " + botNames[b] + ", " + botLooks[b] + ".",
                    v => Validators.PlainText(v, 31)).Under(who + " personality").Warn(profilesOff));
                add(T(Bots, sec, "FavoriteSuits", "", who + ": favourite suits",
                    "Suits it wears first, best first, comma separated, names as in the store (Security, Riot Security, Vintage, Advanced...). In the campaign only suits you own count.",
                    v => Validators.PlainText(v, 191)));
                add(T(Bots, sec, "ForceSuit", "", who + ": always this suit", "One suit it always wears, owned or not. Empty: it picks from its favourites.",
                    v => Validators.PlainText(v, 63)));
                add(T(Bots, sec, "FavoriteWeapons", "", who + ": favourite weapons",
                    "Guns it buys and keeps first, comma separated: PlasmaCutter, PulseRifle, LineGun, Javelin, Ripper, Detonator, Flamethrower, SeekerRifle, ForceGun, ContactBeam.",
                    v => Validators.PlainText(v, 95)));
                add(C(Bots, sec, "ReactionMinMs", new long[] { 180, 300, 350 }[b], 0, 10000, who + ": quickest reaction (ms)",
                    "How long at least before it notices a new enemy, starts to follow or runs for a door."));
                add(C(Bots, sec, "ReactionMaxMs", new long[] { 450, 650, 800 }[b], 0, 10000, who + ": slowest reaction (ms)",
                    "How long at most. Below the quickest one it counts as the quickest."));
                add(C(Bots, sec, "AimAcquireMs", new long[] { 180, 320, 280 }[b], 0, 10000, who + ": aim before the first shot (ms)",
                    "How long it aims at a new target before it fires."));
                add(Dec(Bots, sec, "AimSkill", new[] { "0.85", "0.92", "0.78" }[b], 0, 1, who + ": aim skill",
                    "0 sloppy to 1 sharp: how far its first aim is off, how fast that settles and how much it wanders."));
                add(Dec(Bots, sec, "AimSway", new[] { "0.06", "0.04", "0.09" }[b], 0, 0.5, who + ": aim sway (m)",
                    "How far its aim point wanders around the target, more when it is hurt or crowded."));
                add(Dec(Bots, sec, "AimSpeed", new[] { "1.15", "0.9", "0.95" }[b], 0.4, 2, who + ": aim speed",
                    "How fast it turns its aim. 1 is normal."));
                add(Dec(Bots, sec, "Courage", new[] { "0.8", "0.5", "0.3" }[b], 0, 1, who + ": courage",
                    "0 backs off early, 1 lets enemies come close before it backs off."));
                add(Dec(Bots, sec, "PreferredDistance", new[] { "4.5", "7", "6" }[b], 3, 15, who + ": fighting distance (m)",
                    "How far from its target it likes to fight."));
                add(C(Bots, sec, "HealBelowPercent", new long[] { 45, 60, 70 }[b], -1, 95, who + ": heal below (%)",
                    "Uses a med pack below this much health. -1: the squad setting."));
                add(C(Bots, sec, "KinesisChance", new long[] { 60, 35, 50 }[b], 0, 100, who + ": kinesis (%)",
                    "How likely it wants a kinesis object when an enemy comes near."));
                add(Dec(Bots, sec, "WalkPace", new[] { "1.0", "0.9", "0.85" }[b], 0.5, 1, who + ": walking pace",
                    "0.5 to 1 of the full walking speed. Running is always full speed."));
                add(Dec(Bots, sec, "FollowAngle", new[] { "60", "-70", "-125" }[b], -180, 180, who + ": place beside you (degrees)",
                    "Where it walks next to you: degrees from where you face, + right, - left, 0 in front, 180 behind."));
                add(Dec(Bots, sec, "FollowDistance", new[] { "2.4", "2.8", "3.2" }[b], 1.5, 6, who + ": distance to you (m)",
                    "How far from you it walks."));
                add(Dec(Bots, sec, "WatchAngle", new[] { "35", "-40", "180" }[b], -180, 180, who + ": watches (degrees)",
                    "The direction it keeps an eye on when nothing happens, in the same degrees."));
                add(C(Bots, sec, "CombatSide", new long[] { 1, -1, 1 }[b], -1, 1, who + ": side in a fight",
                    "1 your right, -1 your left."));
                add(Dec(Bots, sec, "CombatSideMeters", new[] { "2.0", "2.6", "3.4" }[b], 1, 5, who + ": how far out in a fight (m)",
                    "How far to its side of you it stands in a fight."));
                add(Dec(Bots, sec, "CombatBack", new[] { "0.3", "0.8", "1.2" }[b], -1, 4, who + ": how far back in a fight (m)",
                    "How far back from you, away from the enemy, it stands in a fight."));
                add(C(Bots, sec, "Antics", 0, 0, 3, who + ": antics",
                    "0 never, 1 rare, 2 now and then, 3 often: with nothing about it does something playful near you. Antics (above) turns them off for every bot."));
                add(B(Bots, sec, "HarmfulAntics", 0, who + ": stasis prank",
                    "With antics on it may, very rarely, put a stasis shot on you from a few metres away."));
            }

            // ---- Survival
            add(B(Survival, "Survival", "Enabled", 0, "Survival waves",
                "The wave director behind every wave mode and the campaign arenas. It runs only on the survival map below and needs the cross-level enemy pool (Loading page).")
                .Under("Waves")
                .Warn(m =>
                {
                    if (m.On("Survival.Enabled"))
                        return m.On("DS2Randomizer.GlobalTemplates") ? null
                            : "Every survival map loads empty while the cross-level enemy pool (Loading page) is off. Turn it on.";
                    return m.On("Menu.Enabled")
                        ? "Off: no map in the main menu's map picker gets waves. Turn it on, or turn Survival in the main menu off." : null;
                }));
            add(T(Survival, "Survival", "Map", "mp_bombRun", "Survival map",
                "Where the waves run: any for every multiplayer map, the Outbreak maps and the campaign arenas, or one of mp_bombRun, mp_detonate, mp_escape, mp_gov, mp_solar, pdlc_mp_mall (Concourse), pdlc_mp_school (Academy), arena_ch01 (tripod room), arena_ch03 (church crypt), arena_ch03b (church sanctuary), arena_ch04, arena_ch05 (Sprawl hub), arena_ch08 (Ishimura), arena_ch09 (mining entry hall), arena_ch10 and arena_ch11 (Marker floor). The best wave is kept per map.",
                SurvivalMap)
                .Warn(MapWarning));
            add(C(Survival, "Survival", "StartDelaySeconds", 20, 0, 600, "First wave after (s)",
                "The first wave starts this long after you arrive. 0: only with the start key."));
            add(Key(Survival, "Survival", "StartKey", 0, "Start key",
                "Starts the first wave at once or skips a break.", v => v < 0 ? 0 : v > 255 ? 255 : v));
            add(C(Survival, "Survival", "MaxAlive", 7, 1, 30, "Enemies alive at once",
                "For one player. A campaign arena or a wave with a lower limit of its own only lowers it. Capped at 10 while the larger pathfinding memory is off.")
                .Warn(m => m.Int("Survival.MaxAlive") > 10 && m.Int("DS2Randomizer.NavPowerPoolKiB") <= 576
                    ? "Capped at 10: Pathfinding memory (Loading page) is at the retail 576 KiB or less. Set it to 4608." : null));
            add(C(Survival, "Escalation", "MaxAlivePerPlayer", 4, 0, 30, "More per further player",
                "Every further human player adds this many to Enemies alive at once."));
            add(C(Survival, "Escalation", "MaxAlivePerBot", 4, 0, 30, "More per bot",
                "Every companion bot adds this many to Enemies alive at once. 0: bots do not count."));
            add(C(Survival, "Escalation", "MaxAliveCap", 23, 1, 30, "Never more than",
                "The most enemies alive at once, however many players and bots there are. Enemies alive at once itself is never lowered by it."));
            add(C(Survival, "Survival", "PauseSeconds", 40, 0, 600, "Break between waves (s)",
                "The pause between two waves."));
            add(B(Survival, "Survival", "BreakEndsEarly", 1, "Break ends early while nobody shops", "From the notice time a message says the break will end; from the early time the next wave starts once no player had the store open (the RIG's store page or the store panel) for the idle time."));
            add(C(Survival, "Survival", "BreakNoticeSeconds", 15, 0, 600, "Break: notice after (s)", "When the 'break ends early' message shows if nobody has the store open."));
            add(C(Survival, "Survival", "BreakEarlySeconds", 20, 0, 600, "Break: may end after (s)", "The earliest the break ends while nobody shops."));
            add(C(Survival, "Survival", "BreakIdleSeconds", 5, 1, 120, "Break: nobody shopping for (s)", "How long nobody must have had the store open."));
            add(B(Survival, "Survival", "VentSpawns", 1, "Enemies from vents",
                "Enemies may also crawl out of the map's vents.")
                .Warn(m => m.On("Survival.VentSpawns") && !m.On("DS2Randomizer.VentRebinding")
                    ? "Without Vent rebinding (Enemies & Families page) every survival enemy comes on foot. Turn it on." : null));
            add(B(Survival, "Escalation", "Enabled", 0, "Escalation",
                "On: from FromWave on every wave gets harder (speed, health, enhanced enemies, shorter breaks, prices). Off: every wave stays as hard as the first."));
            add(C(Survival, "Escalation", "FromWave", 11, 1, 1000, "Escalation from wave",
                "From this wave on every wave gets harder: tougher, faster and more enhanced enemies, shorter breaks and smaller rewards. Wave 10 is the boss wave."));
            add(B(Survival, "Escalation", "AllEnhanced", 0, "Only enhanced enemies",
                "Every enemy that has an enhanced variant comes as one, from the first wave on, instead of the regular ones."));
            add(B(Survival, "Menu", "Enabled", 0, "Survival in the main menu",
                "Multiplayer in the main menu becomes survival: it opens the map picker without the EA login, and host co-op and join co-op play it online.")
                .Under("Main menu and modes")
                .Warn(MenuWarning));
            add(B(Survival, "Menu", "Modes", 1, "Game modes in the map picker",
                "Up and down in the map picker switch between survival, mercenaries, objective and hold the zone. Off: every visit plays survival.")
                .Warn(m =>
                {
                    string director = m.On("Menu.Modes") && m.On("Menu.Enabled") ? DirectorOff(m) : null;
                    return director == null ? null : "Survival, mercenaries, objective and hold the zone have no enemies while " + director;
                }));
            add(C(Survival, "Menu", "Mode", 0, 0, 3, "Starting mode",
                "The mode the map picker starts with: 0 survival, 1 mercenaries, 2 objective, 3 hold the zone.")
                .Adjust(v => v < 0 || v > 3 ? 0 : v)
                .Hint(m =>
                {
                    if (!m.On("Menu.Enabled") || !m.On("Menu.Modes"))
                        return "Ignored while " + (m.On("Menu.Enabled") ? "Game modes in the map picker" : "Survival in the main menu") + " is off: every visit plays survival.";
                    long v = m.Int("Menu.Mode");
                    return v >= 0 && v < Modes.Length ? "Starts with " + Modes[v] + "." : null;
                }));
            add(B(Survival, "Menu", "ExtraMaps", 1, "Outbreak maps",
                "The map picker also lists Concourse and Academy when DS2DAT12.DAT is in the game folder. Co-op partners need the same file."));
            add(B(Survival, "Arena", "Arenas", 1, "Campaign arenas",
                "The recorded campaign arenas in the survival map picker. An arena keeps its rooms loaded and locks the doors out of it.")
                .Warn(ArenaWarning));
            add(B(Survival, "Arena", "Modes", 1, "Arenas in every mode",
                "An arena plays Mercenaries or Hold the Zone when picked (Objective plays survival there), a death respawns inside the arena and co-op partners join the arena with the host. Off: survival only, a death reloads the arena."));
            add(C(Survival, "Mercenaries", "StartSeconds", 150, 30, 900, "Mercenaries: starting clock (s)",
                "The time you start with. Kills and time capsules add to it; when it reaches zero the run is over.")
                .Under("Mercenaries and Hold the Zone"));
            add(C(Survival, "Mercenaries", "KillTarget", 150, 0, 10000, "Mercenaries: kills to clear",
                "This many kills end the run early as a clear, and every second left scores a bonus. 0 = only the clock."));
            add(C(Survival, "Mercenaries", "Capsules", 2, 0, 20, "Mercenaries: capsules at once",
                "How many time capsules stand on the map at once. A capsule adds time when picked up and moves elsewhere when nobody takes it. 0 = none."));
            add(C(Survival, "Mercenaries", "CapsuleTotal", 8, 0, 200, "Mercenaries: capsules per run",
                "How many capsules a run gets in all. 0 = no limit."));
            add(C(Survival, "Mercenaries", "CapsuleMinMeters", 20, 0, 150, "Mercenaries: capsule distance (m)",
                "Capsules appear at least this far from every player, at the farther spots."));
            add(C(Survival, "Mercenaries", "BonusFadeSeconds", 480, 0, 3600, "Mercenaries: bonus fade (s)",
                "Every time bonus (kills, combos, capsules) falls evenly from full at the start to the bonus floor below after this long, and stays there. 0 = bonuses never shrink.")
                .Warn(Endless("Mercenaries")));
            add(C(Survival, "Mercenaries", "BonusFloorPercent", 20, 0, 100, "Mercenaries: bonus floor (%)",
                "What is left of each time bonus once the fade is over. 100 = no fade."));
            add(MaxRun("Mercenaries", 900, "Mercenaries: longest run (s)"));
            add(C(Survival, "Zone", "CaptureSeconds", 30, 3, 300, "Hold the Zone: capture time (s)",
                "Seconds to fill a zone alone; every further player inside, bots too, makes it faster."));
            add(C(Survival, "Zone", "TargetZones", 0, 0, 1000, "Hold the Zone: zones to win",
                "0 plays until the clock runs out or the longest run below is reached."));
            add(C(Survival, "Zone", "BonusFadeSeconds", 600, 0, 3600, "Hold the Zone: bonus fade (s)",
                "The time a held zone adds falls evenly from full at the start to the bonus floor below after this long, and stays there, so the clock wins in the end. 0 = it never shrinks.")
                .Warn(Endless("Zone")));
            add(C(Survival, "Zone", "BonusFloorPercent", 20, 0, 100, "Hold the Zone: bonus floor (%)",
                "What is left of the zone bonus once the fade is over. 100 = no fade."));
            add(MaxRun("Zone", 720, "Hold the Zone: longest run (s)"));
            add(B(Survival, "Zone", "OpenObjectives", 1, "Hold the Zone: open the MP maps",
                "On the multiplayer maps every objective is completed on arrival, so all doors open; the last one never ends the round. Set it alike on all machines."));
            add(B(Survival, "Shop", "Enabled", 0, "Supply terminal",
                "A shop drawn over the game wherever survival runs, paid with your own credits: supplies, guns, upgrades and suits. Experimental.")
                .Under("Shop, respawn, music and status line"));
            add(Key(Survival, "Shop", "Key", 86, "Terminal key",
                "Opens and closes the terminal.", v => v <= 0 || v > 255 ? 86 : v));
            add(C(Survival, "Shop", "Scale", 100, 50, 250, "Terminal size (%)",
                "Size of the supply terminal's panel and text. Larger helps on big screens."));
            add(T(Survival, "Shop", "Font", "Bahnschrift SemiBold", "Font face",
                "The GDI font used for the store's text (falls back to Bahnschrift, Segoe UI Semibold, Arial)."));
            add(T(Survival, "Shop", "CustomFontFile", "", "Custom font file",
                "Path to a .ttf/.otf file, installed for this process only (nothing is added to Windows). Its own family name replaces Font while it is on; DS2United.log shows the name it read."));
            add(C(Survival, "Shop", "FontCycleSeconds", 0, 0, 60, "Custom font cycle (s)",
                "0 keeps the custom face on. Seconds (2 or more) alternate between the custom face and Font, to compare them."));
            add(C(Survival, "Shop", "PricePercent1", 60, 10, 300, "Prices with 1 player (%)", "The store's prices in percent when you play alone (bots do not count)."));
            add(C(Survival, "Shop", "PricePercent2", 70, 10, 300, "Prices with 2 players (%)", "The store's prices in percent with two human players."));
            add(C(Survival, "Shop", "PricePercent3", 80, 10, 300, "Prices with 3 players (%)", "The store's prices in percent with three human players."));
            add(C(Survival, "Shop", "PricePercent4", 100, 10, 300, "Prices with 4+ players (%)", "The store's prices in percent with four or more human players."));
            add(B(Survival, "Shop", "UpgradeNotices", 0, "Upgrade messages",
                "On: an upgrade bought in the store, a power node gained in Survival and the RIG Special filled at the bench each get a message on screen. Off: none of them; the store's own status line still says it."));
            add(B(Survival, "Shop", "DuringWaves", 1, "Shop during waves",
                "Off: the terminal opens only before the first wave and between waves."));
            add(B(Survival, "Semiconductors", "Enabled", 1, "Semiconductors pay credits",
                "A small share of the loot an enemy drops comes out as a semiconductor instead: it lies on the floor and collecting it pays RIG credits (Bronze 1,000, Gold 3,000, Ruby 10,000, Diamond 25,000). It never goes into an inventory. The four item ids are the GuidBronze/Gold/Ruby/Diamond keys in the INI; which game item is which tier is not known, and the log of the first drop says.")
                .Under("Drop chance, the tier mix and what each tier pays"));
            add(C(Survival, "Semiconductors", "DropChanceBasis", 50, 0, 10000, "Semiconductor drop chance (hundredths of %)",
                "In hundredths of a percent: 50 = 0.5% of the drops an enemy leaves, 100 = 1%, 0 = none."));
            add(C(Survival, "Semiconductors", "WeightBronze", 60, 0, 1000000, "Bronze weight",
                "The tier mix, out of the four weights added together. As published: 60 Bronze, 27 Gold, 10 Ruby, 3 Diamond per 100."));
            add(C(Survival, "Semiconductors", "WeightGold", 27, 0, 1000000, "Gold weight", "Out of the four weights added together."));
            add(C(Survival, "Semiconductors", "WeightRuby", 10, 0, 1000000, "Ruby weight", "Out of the four weights added together."));
            add(C(Survival, "Semiconductors", "WeightDiamond", 3, 0, 1000000, "Diamond weight", "Out of the four weights added together. A weight of 0 never drops that tier."));
            add(C(Survival, "Semiconductors", "CreditsBronze", 1000, 0, 99999999, "Bronze pays (credits)", "What the collecting player gets for a Bronze semiconductor."));
            add(C(Survival, "Semiconductors", "CreditsGold", 3000, 0, 99999999, "Gold pays (credits)", "What the collecting player gets for a Gold semiconductor."));
            add(C(Survival, "Semiconductors", "CreditsRuby", 10000, 0, 99999999, "Ruby pays (credits)", "What the collecting player gets for a Ruby semiconductor."));
            add(C(Survival, "Semiconductors", "CreditsDiamond", 25000, 0, 99999999, "Diamond pays (credits)", "What the collecting player gets for a Diamond semiconductor."));
            add(C(Survival, "Semiconductors", "PickupRadiusCm", 120, 10, 1000, "Collect distance (cm)",
                "How close the player has to come to collect a semiconductor."));
            add(C(Survival, "Semiconductors", "ExpireSeconds", 180, 5, 3600, "Taken off the floor after (s)",
                "A semiconductor nobody collected is deleted after this long."));
            add(B(Survival, "Respawn", "Enabled", 0, "Respawn on multiplayer maps",
                "Isaac comes back at a spawn point instead of the level restarting. When every player is down, the run starts over from wave 1. Experimental."));
            add(C(Survival, "Respawn", "Lives", 1, 0, 99, "Lives per wave",
                "Respawns per wave when you play solo; every cleared wave fills them up again.")
                .Adjust(v => v < 0 || v > 99 ? 1 : v));
            add(B(Survival, "SurvivalMusic", "Enabled", 0, "Wave music",
                "Music while a wave, a Mercenaries, Objective or Zone run is on: the original multiplayer tracks when the map has them, else the campaign's action music, which grows with the danger. A calm piece plays between the waves."));
            add(B(Survival, "Cleanup", "PickupCap", 1, "Item limit",
                "Above the limit the oldest drops on the map fade away, never ones near a player or bot and never capsules. Hundreds of items cost frame rate."));
            add(C(Survival, "Cleanup", "MaxPickups", 40, 5, 400, "Items on the map",
                "How many drops may lie around before the oldest fade away.")
                .Adjust(v => v < 5 || v > 400 ? 40 : v));
            add(B(Survival, "Hud", "BlockTutorials", 0, "Block the game's tutorials",
                "On: the game's own tutorial messages (\"Hold [Run]\" and the like) never show. The mod's boxes for waves and power-ups still do."));
            add(B(Survival, "Hud", "Enabled", 0, "Status line",
                "Wave, enemies left and the break's countdown as one small line at the top of the screen. The status line and its appearance settings apply live."));
            add(C(Survival, "Hud", "Scale", 75, 40, 200, "Status line size (%)",
                "Text size of the status line."));
            add(T(Survival, "Hud", "Color", "stock", "Status line colour",
                "stock, red, orange, yellow, lime, green, blue, purple, pink, white, gray or a hex value like FF8A2A.",
                v => HudColor(v, false)));
            add(T(Survival, "Hud", "FlashColor", "", "Event line colour",
                "The short event line under the status line, with the same choices. Empty: the status line's colour.",
                v => HudColor(v, true)));

            add(C(Survival, "Survival", "SupplyEveryWaves", 5, 1, 100, "Supplies every (waves)",
                "Supplies (ammo, med packs, credits) drop after every this many survival waves: 5 = after waves 5, 10, 15. 1 = after every wave. Mercenaries, Objective and Hold the Zone keep their own."));
            add(B(Survival, "Survival", "SupplyPattern", 1, "Supplies on 5s, supply drop and node on 0s", "Waves ending in 5: the supplies. Waves ending in 0: a supply drop (ammo per gun, medium med pack, stasis pack) with a power node and a large med pack. Other waves: the supply pack. Off: Supplies every (waves)."));
            add(B(Survival, "Survival", "SupplyPack", 1, "Supply pack on the other waves", "Every survival wave without the full supplies drops a smaller supply pack at each player: ammo for every gun carried and two med packs."));
            add(C(Survival, "Survival", "SupplyPackAmmoPerGun", 2, 0, 10, "Supply pack: ammo per gun", "Ammo pickups for every gun the player carries."));
            add(C(Survival, "Survival", "SupplyPackMedMedium", 1, 0, 10, "Supply pack: medium med packs", "Medium med packs in the pack."));
            add(C(Survival, "Survival", "SupplyPackMedSmall", 1, 0, 10, "Supply pack: small med packs", "Small med packs in the pack."));

            // ---- Curses & Power-ups (DS2Survival.ini [Curses], [Buffs], [Poison])
            add(B(Curses, "Curses", "Enabled", 1, "Cursed waves",
                "Some survival waves bring a hardship for that wave only, named when the wave starts. The host's settings decide; partners should keep the same ones.")
                .Under("Curses"));
            add(C(Curses, "Curses", "FromWave", 5, 1, 1000, "First cursed wave", "The first wave that can be cursed."));
            add(B(Curses, "Curses", "Schedule", 1, "Curses by the decade", "A wave has (wave / 10) curses, one more on waves ending in 3, 6 and 8: waves 3, 6, 8 one curse, from 10 one every wave, 13, 16, 18 two, from 20 two every wave, and so on. Off: one curse from 'First cursed wave', then every few waves."));
            add(C(Curses, "Curses", "EveryWaves", 5, 1, 1000, "Then every (waves)", "5: waves 5, 10, 15 ... 1: every wave from the first cursed one."));
            add(B(Curses, "Curses", "Levels", 1, "Curse levels", "A curse acts on a share of the enemies: 15% its first time, then 20, 25, 30%; from its 5th time it stays on in every wave at 5%, 5% more each time it comes again (50% at most). Hunted: one Ubermorph per level. Off: whole-wave curses."));
            add(C(Curses, "Curses", "LevelBasePercent", 15, 1, 100, "Curse level 1 (% of enemies)", "The share of the wave's enemies a curse takes its first time."));
            add(C(Curses, "Curses", "LevelStepPercent", 5, 0, 100, "Each further level (+%)", "How much more each later time."));
            add(C(Curses, "Curses", "PermanentFromLevel", 5, 2, 100, "Permanent from level", "From this many times a curse stays on in every wave."));
            add(C(Curses, "Curses", "PermanentStartPercent", 5, 1, 100, "Permanent: start (%)", "Its share when it becomes permanent."));
            add(C(Curses, "Curses", "PermanentStepPercent", 5, 0, 100, "Permanent: each time again (+%)", "How much more each time it comes again."));
            add(C(Curses, "Curses", "PermanentCapPercent", 50, 1, 100, "Permanent: at most (%)", "The highest share a permanent curse reaches."));
            add(C(Curses, "Curses", "HuntersCap", 6, 1, 20, "Hunted: Ubermorphs at most", "Hunted brings one Ubermorph per level, at most this many."));
            add(B(Curses, "Curses", "Campaign", 1, "Curses in the campaign", "In story levels one random curse at a time acts on a share of the enemies, a new one every few minutes (the host picks, everyone has the same). Only Frail, Thick Skin, Drought, Poverty, Stasis Jam, Phantom, Miasma and Regeneration."));
            add(C(Curses, "Curses", "CampaignMinutes", 5, 1, 120, "Campaign: minutes per curse", "How long each campaign curse lasts before the next one."));
            add(C(Curses, "Curses", "CampaignPercent", 25, 1, 100, "Campaign: share of enemies (%)", "The share of the enemies the campaign curse acts on."));
            add(B(Curses, "Curses", "CampaignPermanent", 0, "Campaign: curses can become permanent", "On: a campaign curse that came often enough stays on, as in survival. Off: never permanent."));
            add(B(Curses, "Buffs", "Campaign", 1, "Power-ups drop in the campaign", "An enemy that dies in a story level may leave a power-up, by the same chances as in a survival wave."));
            // 0.1.3.387: the campaign's chance per curse and per power-up (also on the game's Options > Extra page)
            foreach (var curse in new[] { "Frail", "ThickSkin", "Drought", "Poverty", "StasisJam", "Phantom", "Miasma", "Regeneration" })
                add(C(Curses, "Curses", "CampaignChance" + curse, 100, 0, 100, "Campaign chance: " + curse + " (%)",
                    "In the campaign, when this curse is drawn it comes with this chance; otherwise that turn has no curse. 100 = always, 0 = never. Steps of 5."));
            foreach (var buff in new[] { "EndlessMag", "SuperStasis", "DoublePoints", "Invulnerable", "Berserk", "HandCannon", "SuperKinesis", "Chaos", "SeeNoEvil", "Repellant", "StasisCoat" })
                add(C(Curses, "Buffs", "CampaignChance" + buff, 100, 0, 100, "Campaign chance: " + buff + " (%)",
                    "In the campaign, when this power-up is picked it drops with this chance; otherwise nothing drops. 100 = always, 0 = never. Steps of 5."));
            add(C(Curses, "Curses", "Frail", 1, 0, 100, "Frail (weight)", "How often this curse comes against the others. 0 = never. The players take more damage."));
            add(C(Curses, "Curses", "ThickSkin", 1, 0, 100, "Thick Skin (weight)", "How often this curse comes against the others. 0 = never. The enemies take less damage."));
            add(C(Curses, "Curses", "Drought", 1, 0, 100, "Drought (weight)", "How often this curse comes against the others. 0 = never. No power-ups drop."));
            add(C(Curses, "Curses", "Poverty", 1, 0, 100, "Poverty (weight)", "How often this curse comes against the others. 0 = never. The store costs more."));
            add(C(Curses, "Curses", "StasisJam", 1, 0, 100, "Stasis Jam (weight)", "How often this curse comes against the others. 0 = never. Stasis barely holds."));
            add(C(Curses, "Curses", "Horde", 1, 0, 100, "Horde (weight)", "How often this curse comes against the others. 0 = never. More enemies come."));
            add(C(Curses, "Curses", "Phantom", 1, 0, 100, "Phantom (weight)", "How often this curse comes against the others. 0 = never. The enemies flicker in and out of sight."));
            add(C(Curses, "Curses", "Twitchy", 1, 0, 100, "Twitchy (weight)", "How often this curse comes against the others. 0 = never. Enemies burst into sudden speed."));
            add(C(Curses, "Curses", "PlayTime", 1, 0, 100, "Play Time! (weight)", "How often this curse comes against the others. 0 = never. Only packs, and more of them."));
            add(C(Curses, "Curses", "Pop", 1, 0, 100, "POP! (weight)", "How often this curse comes against the others. 0 = never. Its share of the enemies carry a crawler on a limb."));
            add(C(Curses, "Curses", "Hunted", 1, 0, 100, "Hunted (weight)", "How often this curse comes against the others. 0 = never. The Ubermorph only comes in a Hunted wave."));
            add(C(Curses, "Curses", "Miasma", 0, 0, 100, "Miasma (weight)", "How often this curse comes against the others. 0 = never. Some enemies carry a poison cloud that hurts you near them."));
            add(C(Curses, "Curses", "MiasmaPercent", 10, 0, 100, "Miasma: poisonous enemies (%)", "How many of the wave's enemies carry the poison cloud."));
            add(C(Curses, "Curses", "Regeneration", 1, 0, 100, "Regeneration (weight)", "How often this curse comes against the others. 0 = never. Some enemies will not stay down and regrow their limbs."));
            add(C(Curses, "Curses", "RegenerationPercent", 10, 0, 100, "Regeneration: enemies that come back (%)", "How many of the wave's enemies regrow instead of dying."));
            add(C(Curses, "Curses", "RegenerationLives", 2, 1, 10, "Regeneration: times they come back", "How many times such an enemy regrows before it dies for good."));
            add(C(Curses, "Curses", "FrailDamage", 200, 100, 1000, "Frail: damage taken (%)", "200 = twice the damage."));
            add(C(Curses, "Curses", "ThickSkinDamage", 50, 5, 100, "Thick Skin: damage dealt (%)", "50 = half the damage."));
            add(C(Curses, "Curses", "PovertyPrices", 200, 100, 1000, "Poverty: prices (%)", "200 = twice the price."));
            add(C(Curses, "Curses", "StasisJamPercent", 25, 0, 100, "Stasis Jam: stasis length (%)", "25 = a quarter as long."));
            add(C(Curses, "Curses", "HordeExtra", 50, 0, 300, "Horde: extra enemies (%)", "50 = half as many again."));
            add(C(Curses, "Curses", "PlayTimePercent", 200, 100, 500, "Play Time!: packs (%)", "Packs in percent of the wave's normal count. 200 = twice."));
            add(C(Curses, "Curses", "TwitchySpeed", 250, 110, 1000, "Twitchy: burst speed (%)", "An enemy's speed in a burst. 250 = two and a half times.").Under("Twitchy"));
            add(C(Curses, "Curses", "TwitchySpeedSpread", 20, 0, 90, "Twitchy: speed spread (%)", "Each burst's speed varies this much either way. 0 = always the same."));
            add(C(Curses, "Curses", "TwitchyBurstMinMs", 250, 50, 10000, "Twitchy: burst at least (ms)", "The shortest burst."));
            add(C(Curses, "Curses", "TwitchyBurstMaxMs", 1100, 50, 10000, "Twitchy: burst at most (ms)", "The longest burst."));
            add(C(Curses, "Curses", "TwitchyGapMinMs", 1800, 50, 60000, "Twitchy: pause at least (ms)", "The shortest pause before an enemy's next burst."));
            add(C(Curses, "Curses", "TwitchyGapMaxMs", 6000, 50, 60000, "Twitchy: pause at most (ms)", "The longest pause before an enemy's next burst."));
            add(C(Curses, "Curses", "TwitchyQuickChance", 25, 0, 100, "Twitchy: quick repeat (%)", "The chance that the next burst comes soon instead of after the pause."));
            add(C(Curses, "Curses", "TwitchyQuickMinMs", 500, 50, 60000, "Twitchy: quick repeat at least (ms)", "How soon a quick repeat comes, at least."));
            add(C(Curses, "Curses", "TwitchyQuickMaxMs", 1200, 50, 60000, "Twitchy: quick repeat at most (ms)", "How soon a quick repeat comes, at most."));
            add(C(Curses, "Curses", "TwitchyFirstMinMs", 800, 50, 60000, "Twitchy: first burst at least (ms)", "A new enemy's first burst, at the earliest."));
            add(C(Curses, "Curses", "TwitchyFirstMaxMs", 4500, 50, 60000, "Twitchy: first burst at most (ms)", "A new enemy's first burst, at the latest."));
            add(C(Curses, "Curses", "TwitchyCalmMeters", 3, 0, 30, "Twitchy: weaker within (m)", "An enemy is weaker while a player is this close. 0 = never."));
            add(C(Curses, "Curses", "TwitchyNearPercent", 40, 0, 100, "Twitchy: strength up close (%)", "Close to a player its bursts keep this share of their extra speed and come less often. 0 = normal up close, 100 = full."));
            add(C(Curses, "Curses", "TwitchyCalmAfterHitMs", 2000, 0, 30000, "Twitchy: calm after a hit (ms)", "An enemy moves normally this long after it is hit. 0 = never."));
            add(B(Curses, "Curses", "PhantomFade", 1, "Phantom: fade instead of blink", "The enemies fade in and out smoothly and stay hittable. Off: they blink out of sight."));
            add(C(Curses, "Curses", "PhantomFadeLow", 6, 0, 90, "Phantom: faintest (%)", "How see-through the enemies get at their faintest."));
            add(C(Curses, "Curses", "PhantomNearPercent", 40, 0, 100, "Phantom: strength up close (%)", "Within 3 m of you an enemy is gone for shorter and seen for longer. 0 = solid up close, 100 = full. Exploders and crawlers never phase; a hit makes an enemy solid for 2 s.").Under("Phantom"));
            add(B(Curses, "Buffs", "Enabled", 1, "Power-ups",
                "A player's kill may leave a power-up where the enemy fell; walk into its beacon to take it.")
                .Under("Power-ups"));
            add(C(Curses, "Buffs", "DropChance", 3, 0, 100, "Drop chance per kill (%)", "The chance that a kill leaves a power-up."));
            add(C(Curses, "Buffs", "DurationSeconds", 30, 1, 600, "Power-up length (s)", "How long Double Points, Berserk and Super Kinesis last."));
            add(C(Curses, "Buffs", "EndlessMag", 2, 0, 100, "Endless Mag (weight)", "How often this power-up drops against the others. 0 = never. Your mag does not go down while it runs; an empty one gets a shot."));
            add(B(Curses, "Buffs", "BeaconMarker", 1, "Power-up beacon: the menu Marker", "Each power-up drop shows the main menu's Marker, see-through and glowing in the power-up's colour (needs randomizer\\ds2coop_marker.str). Off: the drawn beacons."));
            add(C(Curses, "Buffs", "BeaconMarkerAlpha", 45, 5, 100, "Beacon Marker: opacity %", "How solid the Marker beacon is."));
            add(C(Curses, "Buffs", "BeaconMarkerScale", 100, 10, 400, "Beacon Marker: size %", "Its size against the menu's Marker (visual only)."));
            add(C(Curses, "Buffs", "BeaconMarkerLiftCm", 0, -300, 300, "Beacon Marker: lift (cm)", "Raised or lowered over the drop."));
            add(B(Curses, "Curses", "Announcements", 0, "Curse announcements", "On: a curse coming (a cursed Survival wave, the permanent curses, the campaign's curse) gets a box of its own with its icons. Off: no box and no icons; the wave's own box and the wave line still show, and the curses work the same."));
            add(B(Curses, "Buffs", "CurseIcons", 1, "Curse icons on cards", "Shows the active curse icons with the Survival wave and campaign curse announcements."));
            add(C(Curses, "Buffs", "SuperStasis", 2, 0, 100, "Super Stasis (weight)", "How often this power-up drops against the others. 0 = never. While it runs, every player's own stasis freezes enemies completely, for longer and over a wider area."));
            add(C(Curses, "Buffs", "SuperStasisSeconds", 20, 3, 120, "Super Stasis: seconds", "How long the power-up lasts. A freeze started in it runs its full length."));
            add(C(Curses, "Buffs", "SuperStasisLengthPercent", 300, 100, 1000, "Super Stasis: freeze length %", "How long a freeze lasts, in percent of what your stasis normally gives that enemy (300 = three times as long, at most 120 s)."));
            add(C(Curses, "Buffs", "SuperStasisRadiusMeters", 6, 0, 15, "Super Stasis: reach (m)", "How far each stasis shot reaches around the first enemy it hits (6 = three times the game's own burst)."));
            add(C(Curses, "Buffs", "DoublePoints", 3, 0, 100, "Double Points (weight)", "How often this power-up drops against the others. 0 = never. Kills pay twice."));
            add(C(Curses, "Buffs", "Invulnerable", 0, 0, 100, "Invulnerable (weight)", "How often this power-up drops against the others. 0 = never. Nothing can hurt the players."));
            add(C(Curses, "Buffs", "Berserk", 2, 0, 100, "Berserk (weight)", "How often this power-up drops against the others. 0 = never. Melee hits much harder."));
            add(C(Curses, "Buffs", "HandCannon", 2, 0, 100, "Hand Cannon (weight)", "How often this power-up drops against the others. 0 = never. One shot, one kill."));
            add(C(Curses, "Buffs", "SuperKinesis", 2, 0, 100, "Super Kinesis (weight)", "How often this power-up drops against the others. 0 = never. Kinesis throws hit much harder."));
            add(C(Curses, "Buffs", "Chaos", 2, 0, 100, "Chaos (weight)", "How often this power-up drops against the others. 0 = never. The enemies hunt each other instead of the players."));
            add(C(Curses, "Buffs", "SeeNoEvil", 2, 0, 100, "See No Evil (weight)", "How often this power-up drops against the others. 0 = never. The enemies cannot see the players while it runs."));
            add(C(Curses, "Buffs", "Repellant", 2, 0, 100, "Repellant (weight)", "How often this power-up drops against the others. 0 = never. Every enemy that comes close to the taker dies, thrown off as by kinesis."));
            add(C(Curses, "Buffs", "RepellantMeters", 4, 1, 200, "Repellant: radius (m)", "How close an enemy may come to the taker's Isaac while Repellant runs."));
            add(C(Curses, "Buffs", "RepellantForce", 40, 1, 200, "Repellant: throw force", "How hard the killing hit throws the body. 5 is about a gun shot's."));
            add(C(Curses, "Buffs", "RepellantHitMs", 700, 100, 10000, "Repellant: hit every (ms)", "How often Repellant's kinesis hits each enemy it pushes: each hit staggers it and deals Repellant hit damage."));
            add(C(Curses, "Buffs", "RepellantHitDamage", 5, 0, 1000, "Repellant: hit damage", "Damage of each Repellant kinesis hit. A hit that kills throws the body away with the throw force."));
            add(B(Curses, "Buffs", "KinesisLookOnPush", 1, "Kinesis look on pushed enemies", "Enemies that Repellant pushes show a kinesis effect (the effect test's effect 6)."));
            add(B(Curses, "Buffs", "BeaconFloorEffect", 1, "Glow under power-up Markers", "A glow under each power-up's Marker, in the power-up's colour."));
            add(B(Curses, "Buffs", "KinesisSoundOnPush", 1, "Kinesis sound on pushed/pulled enemies", "Enemies that Repellant pushes or a Line Gun mine pulls make the kinesis hold sound. Learned from your own kinesis grabs."));
            add(C(Curses, "Buffs", "MarkerSkin", 0, 0, 2, "Marker script on Isaac", "While a power-up runs, Marker glyphs crawl over Isaac in its colour. 0 = off, 2 = always."));
            add(B(Curses, "Buffs", "ChaosBrawl", 1, "Chaos: enemies land their blows", "Under Chaos an enemy next to the enemy it targets hurts it about once a second (without this they only posture)."));
            add(C(Curses, "Buffs", "SuperKinesisRed", 1, 0, 1, "Super Kinesis: red kinesis", "1 = the taker's own kinesis effects turn red while Super Kinesis runs; other players' kinesis keeps its colour. 0 = off."));
            add(C(Curses, "Buffs", "SuperKinesisTearPercent", 100, 0, 1000, "Super Kinesis: tear damage (% of limb health)", "A limb torn off by Super Kinesis hurts the enemy by this share of that limb's own health, so tougher limbs hurt more. Never the last point of health."));
            add(B(Curses, "Buffs", "SuperKinesisPullFullHit", 1, "Super Kinesis: pull as a full gun hit", "1 = a limb pull carries every plain value of your last gun hit, so the enemy may flinch as when a limb is shot off. 0 = the smaller hit used before 0.215."));
            add(C(Curses, "Buffs", "BerserkMeleeSpeedPercent", 300, 50, 600, "Berserk: melee speed (%)", "Isaac's swings and stomps play this fast while Berserk runs. 100 = normal."));
            add(C(Curses, "Buffs", "BerserkKillHealPercent", 25, 0, 100, "Berserk: heal per melee kill (%)", "Each melee kill under Berserk gives back this much health. 25 = a small med pack, 0 = none."));
            add(C(Curses, "Buffs", "BerserkMeleeDamage", 8, 1, 20, "Berserk: melee damage (x)", "How many times the melee damage under Berserk."));
            add(C(Curses, "Buffs", "BerserkKillSeconds", 2, 0, 30, "Berserk: seconds per melee kill", "Each melee kill under Berserk adds this many seconds. 0 = none."));
            add(C(Curses, "Buffs", "SuperKinesisGrabDelayMs", 300, 0, 5000, "Super Kinesis: grab delay (ms)", "How long after Super Kinesis kills an enemy or tears off a part the grab takes the body or the part. 300 = 0.3 s."));
            add(C(Curses, "Buffs", "SuperKinesisDamage", 8, 1, 20, "Super Kinesis: damage (x)", "How many times the damage of a kinesis throw under Super Kinesis."));
            add(C(Curses, "Buffs", "PreferBlades", 1, 0, 1, "Kinesis: blades first", "1 = kinesis grabs blades, spikes and loose exploder sacs before boxes in the same aim, on every grab (not only with Super Kinesis). 0 = the game's own choice."));
            add(C(Curses, "Buffs", "PreferCanisters", 1, 0, 1, "Kinesis: canisters first", "1 = kinesis grabs explosive and stasis canisters before boxes in the same aim, as blades, on every grab. 0 = the game's own choice."));
            add(C(Curses, "Buffs", "PreferBladeDamage", 40, 1, 500, "Kinesis: blade threshold", "An object counts as a blade when its kinesis launch damage is at least this much."));
            add(B(Curses, "Buffs", "SuperKinesisGrabLiving", 1, "Super Kinesis: target living Crawlers and Pack", "Available solo and as the co-op host. With SuperKinesisKillSmall enabled, the mod kills only after a confirmed live hold and retries once if death detaches the body. When the game accepts the grab, fire to throw or release aim to drop."));
            add(B(Curses, "Buffs", "TwitchyStasisSpot", 1, "Twitchy: blue stasis spot", "Enemies of the Twitchy curse carry a blue glowing spot on one limb; shooting it puts the enemy in stasis."));
            add(C(Curses, "Buffs", "TwitchyStasisSpotSeconds", 4, 1, 30, "Twitchy spot: stasis (s)", "How long the spot's stasis holds the enemy."));
            add(C(Curses, "Buffs", "TwitchyStasisSpotRearmSeconds", 10, 0, 120, "Twitchy spot: back after (s)", "How long until a used spot comes back on the enemy."));
            add(B(Curses, "Buffs", "SuperKinesisKillGrabbed", 1, "Super Kinesis: kill what it pulled from", "Under Super Kinesis, the enemy the press took a part from dies too (your kinesis kill): the blade, arm or head still goes into your kinesis and its body lies where it stood, dead for the next press. A part whose pull already killed it is not counted twice. 0 = the limb pulls only."));
            add(C(Curses, "Buffs", "MeleeDropBoost", 3, 1, 20, "Melee kill drop boost (x)", "A melee kill drops a power-up this many times as often (not a berserker's)."));
            add(B(Curses, "Buffs", "NameCard", 1, "Power-up name card", "A power-up taken shows its name and what it does on a tutorial card."));
            add(C(Curses, "Buffs", "AirTimerFlashSeconds", 5, 0, 60, "Timer box: flash for the last (s)", "The power-up and break timer box flashes its last seconds, faster toward zero. 0 = no flash."));
            add(T(Curses, "Buffs", "AirTimerFlashColours", "FFFFFF", "Timer box: flash colours",
                "The colours it flashes through besides its own, as hex RGB, comma separated: FFFFFF white, FF3030 red, 30FF60 green, 3080FF blue, FFD23A yellow, A06CFF purple.",
                v => System.Text.RegularExpressions.Regex.IsMatch(v.Trim(), @"^([0-9A-Fa-f]{6})(\s*,\s*[0-9A-Fa-f]{6}){0,7}$") ? null : "Up to 8 colours as six hex digits each, comma separated (FFFFFF,FF3030)."));
            add(B(Curses, "Poison", "Enabled", 0, "Poison enemies",
                "Some enemies of a survival wave carry a poison cloud: standing close to a living one costs health (never below 1).")
                .Under("Poison enemies"));
            add(C(Curses, "Poison", "Percent", 10, 0, 100, "Poison enemies (%)", "How many of the enemies are poisonous."));
            add(C(Curses, "Poison", "Meters", 3, 1, 20, "Poison reach (m)", "How close to a poisonous enemy hurts."));
            add(C(Curses, "Poison", "DamagePerSecond", 5, 0, 100, "Poison damage per second", "Health lost each second inside the cloud."));

            // ---- Multiplayer
            add(B(Multiplayer, "Necro", "Enabled", 0, "Necromorph players",
                "Story co-op with necromorph players (invasion): a player joins as a necromorph from the story screen's join row or with the necro key, picks a type and comes out of a vent near the humans. Experimental.")
                .Under("Necromorph players"));
            add(B(Multiplayer, "Necro", "Invasion", 1, "Invasion rules",
                "With necromorph players in story co-op: a living necro goes back into the vents while a human plays a scene, the ghost camera stays near the humans, and a necro opens the door it stands at. Off: necro players without those rules.")
                .Warn(m => m.On("Necro.Invasion") || !m.On("Necro.Enabled") ? null : "Off with necromorph players on: a necro can stand in a human's scene and the ghost camera does not follow the humans."));
            add(B(Multiplayer, "NativeLobby", "Enabled", 0, "Pre-game lobby",
                "The game's own lobby screen for host co-op, with every player's level and signal. Experimental.")
                .Under("Lobby and character setup")
                .Warn(m => m.On("NativeLobby.Enabled") && !m.On("Menu.Enabled") ? "Needs Survival in the main menu (Survival page)." : null));
            add(B(Multiplayer, "NativeLobby", "LaunchButton", 1, "Host LAUNCH button",
                "The host starts the match with LAUNCH on the lobby's help bar (click) or select (A, Enter). Off: select only."));
            add(C(Multiplayer, "NativeLobby", "LaunchSeconds", 3, 1, 10, "Launch countdown (s)",
                "Seconds from the host's launch to the start."));
            add(C(Multiplayer, "NativeLobby", "AutoStartSeconds", 0, 0, 5999, "Start by itself after (s)",
                "0: the lobby waits until the host launches. Above 0: the countdown also starts by itself once enough players are in."));
            add(C(Multiplayer, "NativeLobby", "MinPlayers", 2, 1, 8, "Players to start",
                "With a start by itself: the countdown starts once this many players are in."));
            add(B(Multiplayer, "Loadout", "Enabled", 0, "Character setup",
                "The original multiplayer weapon and suit select for Mercenaries, from the Multiplayer screen and the lobby. The pick is kept in DS2Profile.ini. Experimental.")
                .Warn(m => m.On("Loadout.Enabled") && !m.On("Menu.Enabled") ? "Needs Survival in the main menu (Survival page)." : null));
            add(B(Multiplayer, "Loadout", "Unlocks", 1, "Everything unlocked",
                "On: level 60 with every item. Off: the locks follow your own XP."));
            add(B(Multiplayer, "Loadout", "SpecialSuits", 1, "Special suits",
                "Unlocks the collector's edition, Dr Pepper, viral and developer suits."));
            add(B(Multiplayer, "Loadout", "RivetGun", 1, "Rivet Gun",
                "Unlocks the Rivet Gun."));
            add(B(Multiplayer, "Loadout", "RivetFullAuto", 1, "Rivet Gun full auto",
                "Hold the Rivet Gun's trigger and it keeps firing. Only while the gun is in hand; Super Kinesis' carry still wins. In single-player story it is the Rivet Gun bench's Special upgrade (fill that cell first); elsewhere this setting alone drives it."));
            add(C(Multiplayer, "Loadout", "RivetFullAutoMs", 120, 60, 400, "Rivet full-auto rate (ms)",
                "How often a fresh press is made while the trigger is held. Lower fires faster."));
            add(B(Multiplayer, "Loadout", "RivetShotgun", 1, "Rivet Gun shotgun alt fire",
                "Hold alt fire while aiming the Rivet Gun to charge a shotgun burst. Off: alt fire sets off the stuck rivets as in the game. Also on the game's Options > Extra page."));
            add(B(Multiplayer, "Loadout", "DetonatorProximityMines", 1, "Detonator proximity mines",
                "Alt fire with the Detonator lays a proximity mine. Off: the game's own alt fire. Also on the game's Options > Extra page."));
            add(B(Multiplayer, "Loadout", "LineGunMineLasers", 1, "Line Gun mine lasers",
                "With the Line Gun bench's new Special upgrade filled, glowing dots link each placed Line Gun mine to its nearest other mine. The first run learns which game object a placed mine is (plugins\\DS2LineGunMine.txt); watch the log for \"linegun:\"."));
            add(B(Multiplayer, "Loadout", "LineGunVacuum", 1, "Line Gun mine: vacuum pull animation",
                "Enemies a Line Gun mine catches play the game's own decompression pull (the blown-out-into-vacuum struggle) toward the mine, as if it were a broken window. Off = the plain drag and stagger."));
            add(C(Multiplayer, "Loadout", "LineGunVacuumMs", 4000, 500, 30000, "Line Gun mine: vacuum pull time (ms)",
                "How long one vacuum pull lasts before the enemy is let go (then a 3 s rest)."));
            add(B(Multiplayer, "Loadout", "LineGunDurationRadius", 1, "Line Gun mine: Duration upgrade widens the reach",
                "The Line Gun bench's Duration nodes widen the mines' pull reach instead of shortening their fuse (fully upgraded: twice the reach); every mine keeps the 5 s fuse. Off = the game's own Duration upgrade."));
            add(B(Multiplayer, "Loadout", "LineGunDurationLife", 1, "Line Gun mine: Duration upgrade makes mines last longer",
                "With the bench Special filled, the Line Gun bench's Duration nodes make every mine last longer: a 5 s fuse with no node, the half and full lives below when half and fully upgraded, and the 10 s after planting in which nothing sets it off grows by the same factor. Off = every mine keeps 5 s and 10 s (or the game's own Duration when the reach option is off too)."));
            add(C(Multiplayer, "Loadout", "LineGunMineLifeHalf", 8, 5, 120, "Line Gun mine: life half upgraded (s)",
                "How long a mine lasts with half the Duration nodes filled."));
            add(C(Multiplayer, "Loadout", "LineGunMineLifeFull", 12, 5, 120, "Line Gun mine: life fully upgraded (s)",
                "How long a mine lasts with the Duration nodes all filled."));
            add(B(Multiplayer, "Loadout", "LineGunField", 1, "Line Gun mine lasers: three mines make a field",
                "With the bench Special filled, two linked mines make a damage wall between them; three or more make a damage field over the floor between them. Off = walls only."));
            add(Dec(Multiplayer, "Loadout", "LineGunFieldHeight", "1.5", 0, 5, "Line Gun mine lasers: wall height (m)",
                "How far the walls and fields reach above the mines' base (the top of their lightning ball)."));
            add(B(Multiplayer, "Loadout", "LineGunPullItems", 1, "Line Gun mine: draws in items", "Loose pickups and kinesis props within a mine's pull radius are drawn to the mine."));
            add(B(Multiplayer, "Loadout", "DetonatorKinesisBeam", 1, "Detonator mines: kinesis beam to Isaac", "Each Detonator mine shows the kinesis beam pointing at Isaac's left hand."));
            add(B(Multiplayer, "Loadout", "MineEffects", 1, "Mine effects", "A Line Gun mine shows an effect while it holds an enemy."));
            add(B(Multiplayer, "MpMap", "Enabled", 0, "Multiplayer map visit",
                "Plays a multiplayer map in single player: press the key below twice within 3 seconds in the campaign, and again on the map to go back to your checkpoint. Survival and the main menu entries build on it. Back up your save first.")
                .Under("Multiplayer map visit")
                .Warn(WhenCoopHalfOff("MpMap.Enabled", "The visit key does nothing")));
            add(Key(Multiplayer, "MpMap", "Key", 110, "Visit key",
                "Press it twice. Numpad keys need NumLock on.", v => v < 0 || v > 255 ? 0 : v));
            add(T(Multiplayer, "MpMap", "Map", "mp_bombRun", "Visit map",
                "The map the key loads: mp_bombRun, mp_detonate, mp_escape, mp_gov or mp_solar.",
                v => v.Length == 0 ? "Enter a map name." : Validators.PlainText(v, 63)));
        }
    }
}
