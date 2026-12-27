/*
 * FRANK Quest
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 *
 * Derived from Cabal (https://github.com/project-cabal/cabal).
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The games: each engine's launcher, and the loop round them: the game
 * list, the game, then every trace of it gone (ScummVM's singletons, the
 * OSystem, the game's heap) and the list again, without a reboot.
 */

#include "backends/platform/rp2350/rp2350-system.h"
#include "frank_quest_fs.h"
#include "frank_quest_games.h"

extern "C" {
#include "fq_platform.h"
#include "quest_ui.h"
#include "frank/platform.h"
}

#include "common/system.h"
#include "common/config-manager.h"
#include "graphics/surface.h"

// AGI Engine includes
#include "agi/agi.h"
#include "engines/advancedDetector.h"
#include "base/plugins.h"
#include "common/fs.h"
#include "common/archive.h"
#include "common/memstream.h"

// GOB Engine includes
#include "gob/gob.h"

// Kyrandia Engine includes
#include "kyra/kyra_lok.h"
#include "kyra/kyra_hof.h"

// SCI Engine includes
#include "sci/sci.h"

// SCUMM Engine includes (v1-v6 only — v7/v8 disabled, Full Throttle/Dig/COMI not built)
#include "scumm/scumm.h"
#include "scumm/scumm_v4.h"
#include "scumm/scumm_v5.h"
#include "scumm/scumm_v6.h"
#include "scumm/scumm_v7.h"
#include "scumm/detection.h"

// Forward declare AGIGameDescription since it's defined in detection.cpp
namespace Agi {
struct AGIGameDescription {
    ADGameDescription desc;
    int gameID;
    int gameType;
    uint32 features;
    uint16 version;
};
}

// Forward declare GOBGameDescription
namespace Gob {
struct GOBGameDescription {
    ADGameDescription desc;
    GameType gameType;
    int32 features;
    const char *startStkBase;
    const char *startTotBase;
    uint32 demoIndex;
};
}

// Forward declare KYRAGameDescription
struct KYRAGameDescription {
    ADGameDescription desc;
    Kyra::GameFlags flags;
};

#include <stdio.h>
#include <string.h>

// Global OSystem instance (declared in common/system.h)
extern OSystem *g_system;

// The game's ScummVM target, from its folder ("/quest/dott" -> "quest-dott"):
// the saves are named after it (quest-dott.s01), one set per game.
static const char *gameDomain(const char *gamePath) {
    static char domain[48];
    const char *slash = strrchr(gamePath, '/');
    snprintf(domain, sizeof(domain), "quest-%s", slash ? slash + 1 : gamePath);
    return domain;
}

// Detect which Gobliiins game version is present
// Returns: 1 = Gob1, 2 = Gob2, 3 = Gob3, 0 = unknown
static int detectGOBVersion(const char *gamePath) {
    char pathBuf[256];

    printf("GOB Detection: Checking files in %s\n", gamePath);

    // Check for Gobliiins 3 specific files
    snprintf(pathBuf, sizeof(pathBuf), "%s/gob3.stk", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found gob3.stk -> Gobliiins 3\n");
        return 3;
    }
    snprintf(pathBuf, sizeof(pathBuf), "%s/gob3cd.stk", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found gob3cd.stk -> Gobliiins 3\n");
        return 3;
    }

    // Check for Gobliiins 2 specific files
    snprintf(pathBuf, sizeof(pathBuf), "%s/gob2.stk", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found gob2.stk -> Gobliiins 2\n");
        return 2;
    }
    snprintf(pathBuf, sizeof(pathBuf), "%s/gob2cd.stk", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found gob2cd.stk -> Gobliiins 2\n");
        return 2;
    }
    snprintf(pathBuf, sizeof(pathBuf), "%s/mus_gob2.stk", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found mus_gob2.stk -> Gobliiins 2\n");
        return 2;
    }
    // Gobliiins 2 often has "track1.mp3" for CD audio
    snprintf(pathBuf, sizeof(pathBuf), "%s/track1.mp3", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found track1.mp3 -> Gobliiins 2 CD\n");
        return 2;
    }

    // Check for Gobliiins 1 specific file (gob.lic is Gob1 license file)
    snprintf(pathBuf, sizeof(pathBuf), "%s/gob.lic", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found gob.lic -> Gobliiins 1\n");
        return 1;
    }

    // Default check - intro.stk exists in all versions
    snprintf(pathBuf, sizeof(pathBuf), "%s/intro.stk", gamePath);
    if (cabal_path_exists(pathBuf)) {
        printf("GOB Detection: Found intro.stk, defaulting to Gobliiins 1\n");
        return 1;
    }

    printf("GOB Detection: No known files found\n");
    return 0;  // Unknown
}

// Forward declaration
static bool launchGOBGameWithVersion(const char *gamePath, int gobVersion);

// GOB (Gobliins) game launcher with auto-detection
// Returns true if a game was found and launched
static bool launchGOBGame(const char *gamePath) {
    printf("GOB: Attempting to launch game from %s\n", gamePath);

    // Detect which GOB game version
    int gobVersion = detectGOBVersion(gamePath);
    printf("GOB: Detected game version: Gobliiins %d\n", gobVersion);

    if (gobVersion == 0) {
        printf("GOB: Could not detect game version, defaulting to Gobliiins 1\n");
        gobVersion = 1;
    }

    return launchGOBGameWithVersion(gamePath, gobVersion);
}

// GOB (Gobliins) game launcher with explicit version
// Returns true if a game was found and launched
static bool launchGOBGameWithVersion(const char *gamePath, int gobVersion) {
    printf("GOB: Launching game from %s as Gobliiins %d\n", gamePath, gobVersion);

    // Set up the game path in config manager
    ConfMan.set("path", gamePath);
    ConfMan.setActiveDomain(gameDomain(gamePath));

    // Set default audio/config values that Engine::syncSoundSettings() expects
    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("mute", false);
    ConfMan.setBool("speech_mute", false);
    ConfMan.setBool("sfx_mute", false);
    ConfMan.setBool("music_mute", false);
    ConfMan.setInt("autosave_period", 0);  // Disable autosave on embedded
    ConfMan.setBool("enable_unsupported_game_warning", false);

    // Set music driver to AdLib for OPL emulation
    ConfMan.set("music_driver", "adlib");
    ConfMan.set("gm_device", "null");
    ConfMan.set("mt32_device", "null");
    ConfMan.setBool("native_mt32", false);
    ConfMan.setBool("enable_gs", false);
    ConfMan.setBool("multi_midi", false);
    ConfMan.setInt("midi_gain", 100);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);

    // GOB-specific settings
    ConfMan.setBool("copy_protection", false);  // Skip copy protection
    ConfMan.set("language", "en");
    ConfMan.set("opl_driver", "auto");

    // Graphics settings
    ConfMan.set("gfx_mode", "normal");
    ConfMan.setBool("aspect_ratio", false);
    ConfMan.setBool("fullscreen", false);
    ConfMan.setBool("filtering", false);

    // Load all plugins (engine and music) before creating the engine
    printf("GOB: Loading plugins...\n");
    PluginManager::instance().loadAllPlugins();
    printf("GOB: Plugins loaded.\n");

    // Add game directory to SearchManager so engine can find files
    printf("GOB: Setting up search path...\n");
    Common::FSNode gameDir(gamePath);
    if (gameDir.exists() && gameDir.isDirectory()) {
        SearchMan.addDirectory(gamePath, gameDir, 0, 4);
        printf("GOB: Added %s to search path\n", gamePath);

        // List files in the directory for debugging
        Common::FSList files;
        if (gameDir.getChildren(files, Common::FSNode::kListFilesOnly)) {
            printf("GOB: Found %d files in game directory:\n", (int)files.size());
            for (Common::FSList::iterator it = files.begin(); it != files.end(); ++it) {
                printf("  - %s\n", it->getName().c_str());
            }
        }
    } else {
        printf("GOB: WARNING - Game directory not found or not accessible!\n");
    }

    // Create a minimal GOB game description
    static Gob::GOBGameDescription gameDesc;
    memset(&gameDesc, 0, sizeof(gameDesc));

    // Set up the ADGameDescription part based on detected version
    if (gobVersion == 3) {
        gameDesc.desc.gameid = "gob3";
        gameDesc.desc.extra = "VGA";
        gameDesc.gameType = Gob::kGameTypeGob3;
        gameDesc.features = Gob::kFeaturesAdLib;
        printf("GOB: Configuring for Gobliiins 3 (VGA)\n");
    } else if (gobVersion == 2) {
        gameDesc.desc.gameid = "gob2";
        gameDesc.desc.extra = "VGA";
        gameDesc.gameType = Gob::kGameTypeGob2;
        gameDesc.features = Gob::kFeaturesAdLib;
        printf("GOB: Configuring for Gobliiins 2 (VGA)\n");
    } else {
        gameDesc.desc.gameid = "gob1";
        gameDesc.desc.extra = "EGA";
        gameDesc.gameType = Gob::kGameTypeGob1;
        gameDesc.features = Gob::kFeaturesEGA | Gob::kFeaturesAdLib;
        printf("GOB: Configuring for Gobliiins 1 (EGA)\n");
    }

    gameDesc.desc.language = Common::EN_ANY;
    gameDesc.desc.platform = Common::kPlatformDOS;
    gameDesc.desc.flags = ADGF_NO_FLAGS;
    gameDesc.desc.guioptions = "";
    gameDesc.startStkBase = 0;
    gameDesc.startTotBase = 0;
    gameDesc.demoIndex = 0;

    printf("GOB: Creating engine instance...\n");

    // Create the engine - GOB uses a two-step init process
    Gob::GobEngine *gobEngine = new Gob::GobEngine(g_system);
    gobEngine->initGame(&gameDesc);

    // Cast to Engine* to access public run() method
    ::Engine *engine = gobEngine;

    printf("GOB: Running game...\n");

    // Run the engine (this calls init() + go() internally)
    Common::Error err = engine->run();

    printf("GOB: Game finished with code %d (%s)\n", err.getCode(), err.getDesc().c_str());
    delete engine;
    return (err.getCode() == Common::kNoError);
}

// AGI game launcher
// Returns true if a game was found and launched
static bool launchAGIGame(const char *gamePath) {
    printf("AGI: Attempting to launch game from %s\n", gamePath);

    // Set up the game path in config manager
    ConfMan.set("path", gamePath);
    ConfMan.setActiveDomain(gameDomain(gamePath));

    // Set default audio/config values that Engine::syncSoundSettings() expects
    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("mute", false);
    ConfMan.setBool("speech_mute", false);
    ConfMan.setInt("autosave_period", 0);  // Disable autosave on embedded
    ConfMan.setBool("enable_unsupported_game_warning", false);

    // Set music driver to AdLib for OPL emulation
    ConfMan.set("music_driver", "adlib");
    ConfMan.set("gm_device", "null");
    ConfMan.set("mt32_device", "null");
    ConfMan.setBool("native_mt32", false);
    ConfMan.setBool("enable_gs", false);
    ConfMan.setBool("multi_midi", false);
    ConfMan.setInt("midi_gain", 100);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);

    // Load all plugins (engine and music) before creating the engine
    printf("AGI: Loading plugins...\n");
    PluginManager::instance().loadAllPlugins();
    printf("AGI: Plugins loaded.\n");

    // Add game directory to SearchManager so engine can find files
    printf("AGI: Setting up search path...\n");
    Common::FSNode gameDir(gamePath);
    if (gameDir.exists() && gameDir.isDirectory()) {
        SearchMan.addDirectory(gamePath, gameDir, 0, 4);
        printf("AGI: Added %s to search path\n", gamePath);

        // List files in the directory for debugging
        Common::FSList files;
        if (gameDir.getChildren(files, Common::FSNode::kListFilesOnly)) {
            printf("AGI: Found %d files in game directory:\n", (int)files.size());
            for (Common::FSList::iterator it = files.begin(); it != files.end(); ++it) {
                printf("  - %s\n", it->getName().c_str());
            }
        }
    } else {
        printf("AGI: WARNING - Game directory not found or not accessible!\n");
    }

    // Create a minimal AGI game description for AGI v2 games
    // This is for King's Quest, Space Quest, etc.
    static Agi::AGIGameDescription gameDesc;
    memset(&gameDesc, 0, sizeof(gameDesc));

    // Set up the ADGameDescription part
    gameDesc.desc.gameid = "agi-fanmade";  // Generic AGI
    gameDesc.desc.extra = "";
    gameDesc.desc.language = Common::EN_ANY;
    gameDesc.desc.platform = Common::kPlatformDOS;
    gameDesc.desc.flags = ADGF_NO_FLAGS;
    gameDesc.desc.guioptions = "";

    // Set AGI-specific fields
    gameDesc.gameID = Agi::GID_FANMADE;
    gameDesc.gameType = Agi::GType_V2;  // Most common AGI games are v2
    gameDesc.features = 0;
    gameDesc.version = 0x2917;  // AGI 2.917

    printf("AGI: Creating engine instance...\n");

    // Create the engine (use Engine pointer to access public run())
    ::Engine *engine = new Agi::AgiEngine(g_system, &gameDesc);

    printf("AGI: Running game...\n");

    // Run the engine (this calls init() + go() internally)
    Common::Error err = engine->run();

    printf("AGI: Game finished with code %d\n", err.getCode());
    delete engine;
    return (err.getCode() == Common::kNoError);
}

// Kyrandia game launcher
// gameId: 0 = Kyrandia 1 (Legend of Kyrandia), 1 = Kyrandia 2 (Hand of Fate).
static bool launchKyrandiaGame(const char *gamePath, int gameId) {
    printf("KYRA: Launching %s from %s\n",
           gameId == 1 ? "Kyrandia 2 (Hand of Fate)" : "Kyrandia 1 (Legend of Kyrandia)",
           gamePath);

    ConfMan.set("path", gamePath);
    ConfMan.setActiveDomain(gameDomain(gamePath));

    // Audio/config defaults
    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("mute", false);
    ConfMan.setBool("speech_mute", false);
    ConfMan.setBool("sfx_mute", false);
    ConfMan.setBool("music_mute", false);
    ConfMan.setInt("autosave_period", 0);
    ConfMan.setBool("enable_unsupported_game_warning", false);
    ConfMan.set("music_driver", "adlib");
    ConfMan.set("gm_device", "null");
    ConfMan.set("mt32_device", "null");
    ConfMan.setBool("native_mt32", false);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);
    ConfMan.set("language", "en");
    ConfMan.set("gfx_mode", "normal");
    ConfMan.setBool("aspect_ratio", false);

    printf("KYRA: Loading plugins...\n");
    PluginManager::instance().loadAllPlugins();

    // Add game directory to search path
    Common::FSNode gameDir(gamePath);
    if (gameDir.exists() && gameDir.isDirectory()) {
        SearchMan.addDirectory(gamePath, gameDir, 0, 4);
        printf("KYRA: Added %s to search path\n", gamePath);
    }

    static KYRAGameDescription gameDesc;
    memset(&gameDesc, 0, sizeof(gameDesc));

    gameDesc.desc.gameid    = (gameId == 1) ? "kyra2" : "kyra1";
    gameDesc.desc.extra     = "Floppy";
    gameDesc.desc.language  = Common::EN_ANY;
    gameDesc.desc.platform  = Common::kPlatformDOS;
    gameDesc.desc.flags     = ADGF_NO_FLAGS;
    gameDesc.desc.guioptions = "";

    gameDesc.flags.gameID      = (gameId == 1) ? Kyra::GI_KYRA2 : Kyra::GI_KYRA1;
    gameDesc.flags.lang        = Common::EN_ANY;
    gameDesc.flags.platform    = Common::kPlatformDOS;
    gameDesc.flags.isTalkie    = false;
    gameDesc.flags.isDemo      = false;
    gameDesc.flags.useHiRes    = false;
    gameDesc.flags.useDigSound = false;

    printf("KYRA: Creating engine...\n");
    ::Engine *engine = (gameId == 1)
        ? (::Engine *)new Kyra::KyraEngine_HoF(g_system, gameDesc.flags)
        : (::Engine *)new Kyra::KyraEngine_LoK(g_system, gameDesc.flags);

    printf("KYRA: Running game...\n");
    Common::Error err = engine->run();

    printf("KYRA: Game finished with code %d\n", err.getCode());
    delete engine;
    return (err.getCode() == Common::kNoError);
}

// Full Throttle (SCUMM v7) launcher temporarily disabled.

// Map a common SCI game id string (from the directory name or manual hint)
// to the engine's SciGameId enum. Only covers SCI0/SCI1/SCI1.1 floppy and
// low-res CD games — SCI32 titles intentionally not listed.
static Sci::SciGameId detectSciGameId(const char *gamePath) {
    const char *slash = strrchr(gamePath, '/');
    const char *name = slash ? slash + 1 : gamePath;

    struct Entry { const char *prefix; Sci::SciGameId id; };
    static const Entry table[] = {
        {"kq1",        Sci::GID_KQ1},
        {"kq4",        Sci::GID_KQ4},
        {"kq5",        Sci::GID_KQ5},
        {"kq6",        Sci::GID_KQ6},
        {"lsl1",       Sci::GID_LSL1},
        {"lsl2",       Sci::GID_LSL2},
        {"lsl3",       Sci::GID_LSL3},
        {"lsl5",       Sci::GID_LSL5},
        {"lsl6",       Sci::GID_LSL6},
        {"sq1",        Sci::GID_SQ1},
        {"sq3",        Sci::GID_SQ3},
        {"sq4",        Sci::GID_SQ4},
        {"sq5",        Sci::GID_SQ5},
        {"pq1",        Sci::GID_PQ1},
        {"pq2",        Sci::GID_PQ2},
        {"pq3",        Sci::GID_PQ3},
        {"qfg1vga",    Sci::GID_QFG1VGA},
        {"qfg1",       Sci::GID_QFG1},
        {"qfg2",       Sci::GID_QFG2},
        {"qfg3",       Sci::GID_QFG3},
        {"iceman",     Sci::GID_ICEMAN},
        {"laurabow2",  Sci::GID_LAURABOW2},
        {"laurabow",   Sci::GID_LAURABOW},
        {"longbow",    Sci::GID_LONGBOW},
        {"ecoquest2",  Sci::GID_ECOQUEST2},
        {"ecoquest",   Sci::GID_ECOQUEST},
        {"freddy",     Sci::GID_FREDDYPHARKAS},
        {"hoyle1",     Sci::GID_HOYLE1},
        {"hoyle2",     Sci::GID_HOYLE2},
        {"hoyle3",     Sci::GID_HOYLE3},
        {"hoyle4",     Sci::GID_HOYLE4},
        {"jones",      Sci::GID_JONES},
        {"pepper",     Sci::GID_PEPPER},
        {"slater",     Sci::GID_SLATER},
        {"castlebrain",Sci::GID_CASTLEBRAIN},
        {"islandbrain",Sci::GID_ISLANDBRAIN},
        {"mothergoose",Sci::GID_MOTHERGOOSE},
        {"camelot",    Sci::GID_CAMELOT},
    };

    for (const auto &e : table) {
        if (strncmp(name, e.prefix, strlen(e.prefix)) == 0) {
            printf("SCI Detection: %s -> game id %s\n", name, e.prefix);
            return e.id;
        }
    }
    printf("SCI Detection: %s not recognized, falling back to fanmade\n", name);
    return Sci::GID_FANMADE;
}

// Sierra SCI game launcher (SCI0 / SCI1 / SCI1.1)
static bool launchSciGame(const char *gamePath, const char *gameIdStr) {
    printf("SCI: Launching game from %s (id=%s)\n", gamePath,
           gameIdStr ? gameIdStr : "(auto)");

    ConfMan.set("path", gamePath);
    ConfMan.setActiveDomain(gameDomain(gamePath));

    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("mute", false);
    ConfMan.setBool("speech_mute", false);
    ConfMan.setBool("sfx_mute", false);
    ConfMan.setBool("music_mute", false);
    ConfMan.setInt("autosave_period", 0);
    ConfMan.setBool("enable_unsupported_game_warning", false);
    ConfMan.set("music_driver", "adlib");
    ConfMan.set("gm_device", "null");
    ConfMan.set("mt32_device", "null");
    ConfMan.setBool("native_mt32", false);
    ConfMan.setBool("enable_gs", false);
    ConfMan.setBool("multi_midi", false);
    ConfMan.setInt("midi_gain", 100);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);
    ConfMan.set("language", "en");
    ConfMan.set("gfx_mode", "normal");
    ConfMan.setBool("aspect_ratio", false);

    // SCI-specific prefs
    ConfMan.setBool("copy_protection", false);
    ConfMan.setBool("prefer_digitalsfx", false);
    ConfMan.setBool("originalsaveload", false);
    ConfMan.setBool("enable_black_lined_video", false);
    ConfMan.setBool("windows_cursors", false);
    ConfMan.setBool("silver_cursors", false);
    ConfMan.setBool("enable_high_resolution_graphics", false);
    ConfMan.setBool("disable_dithering", false);
    ConfMan.setBool("native_fb01", false);
    ConfMan.setBool("use_cdaudio", false);
    ConfMan.setInt("save_slot", -1);
    ConfMan.set("render_mode", "");

    printf("SCI: Loading plugins...\n");
    PluginManager::instance().loadAllPlugins();

    Common::FSNode gameDir(gamePath);
    if (gameDir.exists() && gameDir.isDirectory()) {
        SearchMan.addDirectory(gamePath, gameDir, 0, 4);
        printf("SCI: Added %s to search path\n", gamePath);
    } else {
        printf("SCI: WARNING - %s not accessible\n", gamePath);
        return false;
    }

    Sci::SciGameId gameId = detectSciGameId(gamePath);

    static ADGameDescription gameDesc;
    memset(&gameDesc, 0, sizeof(gameDesc));
    gameDesc.gameid = gameIdStr ? gameIdStr : "sci";
    gameDesc.extra = "";
    gameDesc.language = Common::EN_ANY;
    gameDesc.platform = Common::kPlatformDOS;
    gameDesc.flags = ADGF_NO_FLAGS;
    gameDesc.guioptions = GUIO_NONE;

    ConfMan.set("gameid", gameDesc.gameid);

    printf("SCI: Creating engine instance...\n");
    ::Engine *engine = new Sci::SciEngine(g_system, &gameDesc, gameId);

    printf("SCI: Running game...\n");
    Common::Error err = engine->run();

    printf("SCI: Game finished with code %d (%s)\n",
           err.getCode(), err.getDesc().c_str());
    delete engine;
    return (err.getCode() == Common::kNoError);
}

// LucasArts SCUMM v1-v6 game launcher. Covers MI1/MI2/DOTT/Sam&Max/
// FOA/LOOM and other classic v1-v6 titles. SCUMM v7/v8 (Full Throttle /
// The Dig / COMI / MI3+MI4) isn't built in this configuration.
struct ScummGameInfo {
    const char *dirName;           // matched against the trailing path component
    const char *gameid;            // ScummVM internal game id
    const char *pattern;           // filename pattern for resource files
    Scumm::FilenameGenMethod genMethod;
    Scumm::ScummGameId id;
    uint8_t version;               // 4 or 5 or 6
    const char *extra;             // "", "CD", "VGA", "Floppy", etc.
    uint32_t midi;                 // MDT_* bitmask, 0 for defaults
    uint32_t features;             // GF_* bitmask (GF_USE_KEY etc.)
};

// GF_* values from engines/scumm/scumm.h; reproduced so this file doesn't
// need scumm.h for the table definition.
#define CABAL_GF_USE_KEY (1u << 4)

// MIDI bitmask shorthands mirror values from engines/scumm/detection_tables.h.
// MDT_* are defined in audio/mididrv.h; reproduced here so we don't need to
// include that header in this translation unit.
#define CABAL_MDT_PCSPK       (1 << 0)
#define CABAL_MDT_CMS         (1 << 1)
#define CABAL_MDT_PCJR        (1 << 2)
#define CABAL_MDT_ADLIB       (1 << 3)
#define CABAL_MDT_MIDI        (1 << 9)
#define CABAL_MDT_PREFER_MT32 (1 << 10)
#define CABAL_MDT_PREFER_GM   (1 << 11)

#define CABAL_MIDI_MI1_VGA  (CABAL_MDT_PCSPK | CABAL_MDT_PCJR | CABAL_MDT_CMS | CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_MT32)
#define CABAL_MIDI_MI1_EGA  (CABAL_MDT_PCSPK | CABAL_MDT_PCJR | CABAL_MDT_CMS | CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_MT32)
#define CABAL_MIDI_MI1_CD   (CABAL_MDT_ADLIB)
#define CABAL_MIDI_MI2      (CABAL_MDT_PCSPK | CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_MT32)
#define CABAL_MIDI_INDY4    (CABAL_MDT_PCSPK | CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_MT32)
#define CABAL_MIDI_LOOM     (CABAL_MDT_PCSPK | CABAL_MDT_PCJR | CABAL_MDT_CMS | CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_MT32)
#define CABAL_MIDI_DOTT     (CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_GM)
#define CABAL_MIDI_SAMNMAX  (CABAL_MDT_ADLIB | CABAL_MDT_MIDI | CABAL_MDT_PREFER_GM)
// Full Throttle is digital-only (iMUSE Digital); it doesn't use the classic
// MIDI synth chain and the detection table marks it MDT_NONE.
#define CABAL_MIDI_FT       (0)

static const ScummGameInfo kScummGames[] = {
    // --- SCUMM v4 (floppy, .LFL + DISK*.LEC) ---
    {"mi1",      "monkey",  "%03d.LFL",      Scumm::kGenRoomNum, Scumm::GID_MONKEY_VGA, 4, "VGA", CABAL_MIDI_MI1_VGA, 0},
    {"mi1ega",   "monkey",  "%03d.LFL",      Scumm::kGenRoomNum, Scumm::GID_MONKEY_EGA, 4, "EGA", CABAL_MIDI_MI1_EGA, 0},
    {"loom",     "loom",    "%03d.LFL",      Scumm::kGenRoomNum, Scumm::GID_LOOM,       4, "VGA", CABAL_MIDI_LOOM,    0},
    // --- SCUMM v5 (monkey.000 / monkey2.000 / atlantis.000) ---
    {"mi1cd",    "monkey",  "monkey.%03d",   Scumm::kGenDiskNum, Scumm::GID_MONKEY,     5, "CD",  CABAL_MIDI_MI1_CD,  0},
    {"monkey",   "monkey",  "monkey.%03d",   Scumm::kGenDiskNum, Scumm::GID_MONKEY,     5, "CD",  CABAL_MIDI_MI1_CD,  0},
    {"mi2",      "monkey2", "monkey2.%03d",  Scumm::kGenDiskNum, Scumm::GID_MONKEY2,    5, "",    CABAL_MIDI_MI2,     0},
    {"monkey2",  "monkey2", "monkey2.%03d",  Scumm::kGenDiskNum, Scumm::GID_MONKEY2,    5, "",    CABAL_MIDI_MI2,     0},
    {"atlantis", "atlantis","atlantis.%03d", Scumm::kGenDiskNum, Scumm::GID_INDY4,      5, "",    CABAL_MIDI_INDY4,   0},
    {"indy4",    "atlantis","atlantis.%03d", Scumm::kGenDiskNum, Scumm::GID_INDY4,      5, "",    CABAL_MIDI_INDY4,   0},
    // --- SCUMM v6 (tentacle.000 / samnmax.000) — need GF_USE_KEY (0x69 XOR) ---
    {"dott",     "tentacle","tentacle.%03d", Scumm::kGenDiskNum, Scumm::GID_TENTACLE,   6, "",    CABAL_MIDI_DOTT,    CABAL_GF_USE_KEY},
    {"tentacle", "tentacle","tentacle.%03d", Scumm::kGenDiskNum, Scumm::GID_TENTACLE,   6, "",    CABAL_MIDI_DOTT,    CABAL_GF_USE_KEY},
    {"samnmax",  "samnmax", "samnmax.%03d",  Scumm::kGenDiskNum, Scumm::GID_SAMNMAX,    6, "",    CABAL_MIDI_SAMNMAX, CABAL_GF_USE_KEY},
    {"sam",      "samnmax", "samnmax.%03d",  Scumm::kGenDiskNum, Scumm::GID_SAMNMAX,    6, "",    CABAL_MIDI_SAMNMAX, CABAL_GF_USE_KEY},
    // --- SCUMM v7 (ft.la%d / dig.la%d) — digital audio + SMUSH video ---
    {"ft",       "ft",      "ft.la%d",       Scumm::kGenDiskNum, Scumm::GID_FT,         7, "",    CABAL_MIDI_FT,      0},
    {"fulltp",   "ft",      "ft.la%d",       Scumm::kGenDiskNum, Scumm::GID_FT,         7, "",    CABAL_MIDI_FT,      0},
};

static const ScummGameInfo *findScummGame(const char *gamePath) {
    const char *slash = strrchr(gamePath, '/');
    const char *name = slash ? slash + 1 : gamePath;
    for (const auto &g : kScummGames) {
        if (strcmp(name, g.dirName) == 0) return &g;
    }
    return nullptr;
}

static bool launchScummGame(const char *gamePath) {
    const ScummGameInfo *info = findScummGame(gamePath);
    if (!info) {
        printf("SCUMM: %s not recognized as a SCUMM v1-v6 game directory\n", gamePath);
        return false;
    }

    printf("SCUMM: Launching %s (v%d, id=%s) from %s\n",
           info->gameid, info->version, info->gameid, gamePath);

    ConfMan.set("path", gamePath);
    ConfMan.setActiveDomain(gameDomain(gamePath));

    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("mute", false);
    ConfMan.setBool("speech_mute", false);
    ConfMan.setBool("sfx_mute", false);
    ConfMan.setBool("music_mute", false);
    ConfMan.setInt("autosave_period", 0);
    ConfMan.setBool("enable_unsupported_game_warning", false);
    ConfMan.set("music_driver", "adlib");
    ConfMan.set("gm_device", "null");
    ConfMan.set("mt32_device", "null");
    ConfMan.setBool("native_mt32", false);
    ConfMan.setBool("enable_gs", false);
    ConfMan.setBool("multi_midi", false);
    ConfMan.setInt("midi_gain", 100);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);
    ConfMan.set("language", "en");
    ConfMan.set("gfx_mode", "normal");
    ConfMan.setBool("aspect_ratio", false);

    // SCUMM-specific knobs
    ConfMan.set("gameid", info->gameid);
    ConfMan.set("original_gui", "false");
    ConfMan.setBool("dump_scripts", false);
    ConfMan.setBool("copy_protection", false);
    ConfMan.setBool("demo_mode", false);
    ConfMan.setBool("nosubtitles", false);
    ConfMan.setBool("confirm_exit", false);
    ConfMan.setBool("object_labels", true);
    ConfMan.setBool("filtering", false);
    ConfMan.setBool("fullscreen", false);
    ConfMan.setInt("boot_param", 0);
    ConfMan.setInt("save_slot", -1);
    ConfMan.setInt("dimuse_tempo", 10);
    ConfMan.setInt("tempo", 0);
    ConfMan.set("render_mode", "");
    ConfMan.set("easter_egg", "");

    printf("SCUMM: Loading plugins...\n");
    PluginManager::instance().loadAllPlugins();

    Common::FSNode gameDir(gamePath);
    if (gameDir.exists() && gameDir.isDirectory()) {
        SearchMan.addDirectory(gamePath, gameDir, 0, 4);
        printf("SCUMM: Added %s to search path\n", gamePath);
    } else {
        printf("SCUMM: WARNING - %s not accessible\n", gamePath);
        return false;
    }

    // The CD/talkie release of Sam & Max ships `samnmax.sm0/.sm1` instead of
    // the floppy-style `samnmax.000/.001` naming. Probe for the primary file
    // with the table-default pattern and fall back to the `sm%d` variant if
    // it is missing.
    const char *pattern = info->pattern;
    {
        char probe[64];
        snprintf(probe, sizeof(probe), "%s/", gamePath);
        int baseLen = (int)strlen(probe);
        snprintf(probe + baseLen, sizeof(probe) - baseLen, pattern, 0);
        if (!cabal_path_exists(probe) && info->id == Scumm::GID_SAMNMAX) {
            snprintf(probe + baseLen, sizeof(probe) - baseLen, "samnmax.sm%d", 0);
            if (cabal_path_exists(probe)) {
                printf("SCUMM: samnmax.000 not found; using samnmax.sm%%d (CD talkie layout)\n");
                pattern = "samnmax.sm%d";
            }
        }
    }

    // Build a minimal DetectorResult matching detection_tables.h entries.
    Scumm::DetectorResult dr;
    memset(&dr, 0, sizeof(dr));
    dr.fp.pattern = pattern;
    dr.fp.genMethod = info->genMethod;
    dr.game.gameid = info->gameid;
    dr.game.variant = 0;
    dr.game.preferredTag = 0;
    dr.game.id = info->id;
    dr.game.version = info->version;
    dr.game.heversion = 0;
    dr.game.midi = info->midi;
    dr.game.features = info->features;
    // Defensive: v6 SCUMM data files are always XOR-encrypted with 0x69,
    // so force GF_USE_KEY on every v6 launch regardless of the table entry.
    if (info->version == 6) {
        dr.game.features |= CABAL_GF_USE_KEY;
    }
    dr.game.platform = Common::kPlatformDOS;
    dr.game.guioptions = "";
    dr.language = Common::EN_ANY;
    dr.extra = info->extra;

    ::Engine *engine = nullptr;
    switch (info->version) {
    case 4:
        printf("SCUMM: Creating v4 engine...\n");
        engine = new Scumm::ScummEngine_v4(g_system, dr);
        break;
    case 5:
        printf("SCUMM: Creating v5 engine...\n");
        engine = new Scumm::ScummEngine_v5(g_system, dr);
        break;
    case 6:
        printf("SCUMM: Creating v6 engine...\n");
        engine = new Scumm::ScummEngine_v6(g_system, dr);
        break;
    case 7:
        printf("SCUMM: Creating v7 engine...\n");
        engine = new Scumm::ScummEngine_v7(g_system, dr);
        break;
    default:
        printf("SCUMM: unsupported version %d\n", info->version);
        return false;
    }

    printf("SCUMM: Running game...\n");
    Common::Error err = engine->run();
    printf("SCUMM: Game finished with code %d (%s)\n",
           err.getCode(), err.getDesc().c_str());
    delete engine;
    return (err.getCode() == Common::kNoError);
}


// Minimum ConfMan defaults every engine expects to exist. The per-launcher
// functions override some of these, but the EVENT_QUIT handler in
// backends/events/default-events.cpp reads keys (like confirm_exit) whose
// absence triggers an error, so every key the engine loop itself consumes
// is set here, whichever launcher runs next.
static void registerConfManDefaults() {
    ConfMan.registerDefault("confirm_exit",                    false);
    ConfMan.registerDefault("autosave_period",                 0);
    ConfMan.registerDefault("enable_unsupported_game_warning", false);
    ConfMan.registerDefault("mute",                            false);
    ConfMan.registerDefault("music_mute",                      false);
    ConfMan.registerDefault("sfx_mute",                        false);
    ConfMan.registerDefault("speech_mute",                     false);
    ConfMan.registerDefault("music_volume",                    fq_cfg.music);
    ConfMan.registerDefault("sfx_volume",                      fq_cfg.sfx);
    ConfMan.registerDefault("speech_volume",                   fq_cfg.speech);
    ConfMan.registerDefault("subtitles",                       fq_cfg.subtitles != 0);
    ConfMan.registerDefault("talkspeed",                       fq_cfg.talkspeed);
    ConfMan.registerDefault("midi_gain",                       100);
    ConfMan.registerDefault("native_mt32",                     false);
    ConfMan.registerDefault("enable_gs",                       false);
    ConfMan.registerDefault("multi_midi",                      false);
    ConfMan.registerDefault("aspect_ratio",                    false);
    ConfMan.registerDefault("fullscreen",                      false);
    ConfMan.registerDefault("filtering",                       false);
    ConfMan.registerDefault("copy_protection",                 false);
    ConfMan.registerDefault("music_driver",                    "adlib");
    ConfMan.registerDefault("gm_device",                       "null");
    ConfMan.registerDefault("mt32_device",                     "null");
    ConfMan.registerDefault("language",                        "en");
    ConfMan.registerDefault("gfx_mode",                        "normal");
    ConfMan.registerDefault("render_mode",                     "");
}

// Dispatch a QuestGame to the engine launcher it belongs to. Returns true
// if the engine reported success.
static bool launchDetected(const QuestGame &g);

static bool dispatchGame(const QuestGame &g) {
    if (g.detected) return launchDetected(g);
    switch (g.engine) {
    case QuestEngine::Scumm:
        return launchScummGame(g.dirPath);
    case QuestEngine::Sci:
        return launchSciGame(g.dirPath, nullptr);
    case QuestEngine::Kyra:
        return launchKyrandiaGame(g.dirPath, (int)g.engineSubtype);
    case QuestEngine::Gob:
        if (g.engineSubtype == 0) return launchGOBGame(g.dirPath);
        return launchGOBGameWithVersion(g.dirPath, (int)g.engineSubtype);
    case QuestEngine::Agi:
        return launchAGIGame(g.dirPath);
    default: break;   // detected ones only
    }
    return false;
}

// ScummVM singleton teardown: the destroy sequence at the end of
// scummvm_main() in src/base/main.cpp, so the next game starts from the
// shape a fresh boot has.
#include "base/plugins.h"
#include "common/debug-channels.h"
#include "common/memorypool.h"
#include "audio/musicplugin.h"
#include "audio/audiodev/pcspk.h"
#include "graphics/cursorman.h"
#include "graphics/yuv_to_rgb.h"
#include "backends/fs/rp2350/rp2350-fs-factory.h"

// Common::String's refcount memory pool is a file-static global in
// src/common/str.cpp, allocated on first use and never freed; it lives in
// the game's heap, which goes when the game ends.
namespace Common {
extern MemoryPool *g_refCountPool;
}

static void teardownSingletons() {
    if (g_system) g_system->getEventManager()->resetRTL();
    PluginManager::instance().unloadAllPlugins();
    PluginManager::destroy();
    Common::ConfigManager::destroy();
    Common::DebugManager::destroy();
    Common::SearchManager::destroy();
    MusicManager::destroy();
    EngineManager::destroy();
    // the helper singletons that allocate lazily into the game's heap: each
    // static _singleton pointer would dangle once the heap is made anew
    Graphics::CursorManager::destroy();
    Graphics::YUVToRGBManager::destroy();
    Audio::PCSpeakerFactoryManager::destroy();
#ifdef USE_TRANSLATION
    Common::TranslationManager::destroy();
#endif
}



// The OSystem and ScummVM's settings for one game, in the game's heap.
// frank-sdk's crumbs: where a hang happened, reported by safe mode
enum { CRUMB_LAUNCHER = 1, CRUMB_SESSION, CRUMB_GAME, CRUMB_TEARDOWN, CRUMB_OSYSTEM, CRUMB_HEAP };

/* ---- ScummVM's tables, built in (engine_data.S) ---- */

#ifdef FQ_FREEWARE   // not on the boards with 4 MB of flash
#define TABLE(n) extern "C" const byte n[], n##_end[]
TABLE(fq_kyra_dat);
TABLE(fq_queen_tbl);
TABLE(fq_lure_dat);
TABLE(fq_drascula_dat);

static const struct { const char *name; const byte *p, *end; } kTables[] = {
    {"kyra.dat", fq_kyra_dat, fq_kyra_dat_end}, {"queen.tbl", fq_queen_tbl, fq_queen_tbl_end},
    {"lure.dat", fq_lure_dat, fq_lure_dat_end}, {"drascula.dat", fq_drascula_dat, fq_drascula_dat_end}};

class TablesArchive : public Common::Archive {
    static int find(const Common::String &name) {
        for (int i = 0; i < ARRAYSIZE(kTables); i++)
            if (name.equalsIgnoreCase(kTables[i].name)) return i;
        return -1;
    }
public:
    bool hasFile(const Common::String &name) const { return find(name) >= 0; }
    int listMembers(Common::ArchiveMemberList &list) const {
        for (int i = 0; i < ARRAYSIZE(kTables); i++)
            list.push_back(Common::ArchiveMemberPtr(new Common::GenericArchiveMember(kTables[i].name, this)));
        return ARRAYSIZE(kTables);
    }
    const Common::ArchiveMemberPtr getMember(const Common::String &name) const {
        return Common::ArchiveMemberPtr(new Common::GenericArchiveMember(name, this));
    }
    Common::SeekableReadStream *createReadStreamForMember(const Common::String &name) const {
        const int i = find(name);
        return i < 0 ? nullptr : new Common::MemoryReadStream(kTables[i].p, (uint32)(kTables[i].end - kTables[i].p));
    }
};
#endif

static void sessionBegin() {
    frank_crumb(CRUMB_SESSION, 0);
    fq_heap_session(true);
    g_system = new OSystem_RP2350();
    g_system->initBackend();
    g_system->initSize(320, 200, nullptr);
    registerConfManDefaults();
#ifdef FQ_FREEWARE
    SearchMan.add("frank-tables", new TablesArchive, -10);   // a game folder's own file comes first
#endif
}

// Every trace of the game gone: the singletons, the OSystem, then the whole
// heap of the game; the SD card's handles the game left open closed.
static void sessionEnd() {
    frank_crumb(CRUMB_TEARDOWN, 0);
    teardownSingletons();
    frank_crumb(CRUMB_OSYSTEM, 0);
    delete static_cast<OSystem_RP2350 *>(g_system);
    g_system = nullptr;
    Common::g_refCountPool = nullptr;
    RP2350FilesystemFactory::destroy();
    frank_crumb(CRUMB_HEAP, 0);
    fq_heap_game_reset();
    cabal_fs_session_reset();
    fq_input_flush();
}

/* ---- the games ScummVM's own tables know: any folder name ----
 *
 * What a folder holds is kept in /quest/frank-quest.lst (folder|engine|
 * gameid|title), so only a new folder is looked at. One with no game in it
 * is kept as engine 0, with this version and the number of its files: looked
 * at again when either changes. */

struct Known {
    char dir[48], gameid[16], title[48];
    uint8_t engine;   // QuestEngine; 0: nothing found (gameid: filesMark())
};
#ifdef FQ_FREEWARE
static const int kEnginesBuilt = 11;
#else
static const int kEnginesBuilt = 5;   // a card from a larger board: looked at again
#endif
static Known s_known[64] __attribute__((section(".psram_bss")));
static int s_nknown = -1;
#define KNOWN_FILE "/quest/frank-quest.lst"

static void knownLoad() {
    s_nknown = 0;
    CabalFile *f = cabal_file_open(KNOWN_FILE);
    if (!f) return;
    static char buf[8192] __attribute__((section(".psram_bss")));
    const int n = (int)cabal_file_read(f, buf, sizeof(buf) - 1);
    cabal_file_close(f);
    buf[n > 0 ? n : 0] = 0;
    for (char *l = strtok(buf, "\r\n"); l && s_nknown < 64; l = strtok(nullptr, "\r\n")) {
        Known &k = s_known[s_nknown];
        int e = 0;
        if (sscanf(l, "%47[^|]|%d|%15[^|]|%47[^|]", k.dir, &e, k.gameid, k.title) == 4 && e >= 0 && e <= kEnginesBuilt) {
            k.engine = (uint8_t)e;
            s_nknown++;
        }
    }
}

static void knownSave() {
    CabalFile *f = cabal_file_open_write(KNOWN_FILE);
    if (!f) return;
    char l[160];
    for (int i = 0; i < s_nknown; i++) {
        const Known &k = s_known[i];
        const int n = snprintf(l, sizeof(l), "%s|%d|%s|%s\n", k.dir, k.engine, k.gameid, k.title);
        cabal_file_write(f, l, (uint32_t)n);
    }
    cabal_file_close(f);
}

static void knownForget(const char *dir) {
    for (int i = 0; i < s_nknown; i++)
        if (!strcmp(s_known[i].dir, dir)) {
            memmove(&s_known[i], &s_known[i + 1], (s_nknown - i - 1) * sizeof(Known));
            s_nknown--;
            knownSave();
            return;
        }
}

static uint8_t engineOf(const char *name) {
    static const struct { const char *part; QuestEngine e; } t[] = {
        {"SCUMM", QuestEngine::Scumm}, {"SCI", QuestEngine::Sci}, {"Kyra", QuestEngine::Kyra},
        {"Gob", QuestEngine::Gob}, {"AGI", QuestEngine::Agi},
        {"Steel Sky", QuestEngine::Sky}, {"Amazon Queen", QuestEngine::Queen}, {"Lure", QuestEngine::Lure},
        {"Drascula", QuestEngine::Drascula}, {"Dream", QuestEngine::DreamWeb},
        {"Petka", QuestEngine::Petka}};
    for (const auto &x : t)
        if (strstr(name, x.part)) return (uint8_t)x.e;
    return 0;
}

// "The Curse of Monkey Island (Demo/Windows/English)" -> "Curse of Monkey
// Island (Demo)"
static void shortTitle(const char *d, char *out, size_t n) {
    if (!strncmp(d, "The ", 4)) d += 4;
    const char *p = strstr(d, " (");   // the first: "(Demo/DOS/English (US))"
    if (p) p++;
    const bool demo = p && strstr(p, "Demo");
    int len = p ? (int)(p - d) : (int)strlen(d);
    while (len > 0 && d[len - 1] == ' ') len--;
    const char *c0 = strstr(d, ": ");   // "King's Quest VI: Heir Today...": the number says it
    if (c0 && c0 > d && c0 - d < len && strchr("0123456789IVX", c0[-1])) len = (int)(c0 - d);
    const int most = (int)n - 1 - (demo ? 7 : 0);
    if (len > most) len = most;
    snprintf(out, n, "%.*s%s", len, d, demo ? " (Demo)" : "");
    for (char *c = out; *c; c++)
        if (*c == '|') *c = ' ';
}

static void lookAt(Known &k) {
    char path[64];
    snprintf(path, sizeof(path), "/quest/%s", k.dir);
    ConfMan.set("path", path);
    Common::FSNode dir(path);
    Common::FSList files;
    if (!dir.isDirectory() || !dir.getChildren(files, Common::FSNode::kListAll) || files.empty()) return;
    const EnginePlugin::List &plugins = EngineMan.getPlugins();
    for (EnginePlugin::List::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
        const GameList found = (**it)->detectGames(files);
        if (found.empty()) continue;
        const GameDescriptor &g = found[0];
        printf("Detector: %s: %s: %s, %s\n", path, (*it)->getName(), g.getGameID().c_str(), g.getDescription().c_str());
        k.engine = engineOf((*it)->getName());
        snprintf(k.gameid, sizeof(k.gameid), "%s", g.getGameID().c_str());
        shortTitle(g.getDescription().c_str(), k.title, sizeof(k.title));
        return;
    }
}

// "3.00/14": this version, and how many files are in the folder
static void filesMark(const char *dir, char mark[16]) {
    char path[64];
    snprintf(path, sizeof(path), "/quest/%s", dir);
    int n = 0;
    if (CabalDir *d = cabal_dir_open(path)) {
        CabalDirEntry e;
        while (cabal_dir_read(d, &e)) n++;
        cabal_dir_close(d);
    }
    snprintf(mark, 16, "%s/%d", FQ_VERSION, n);
}

static bool s_looking;   // a session for the detectors is open

bool frank_quest_detect(const char *dir, QuestGame *g) {
    if (s_nknown < 0) knownLoad();
    if (strlen(dir) >= sizeof(s_known[0].dir)) return false;
    Known *k = nullptr;
    for (int i = 0; i < s_nknown; i++)
        if (!strcmp(s_known[i].dir, dir)) k = &s_known[i];
    if (k && !k->engine) {
        char mark[16];
        filesMark(dir, mark);
        if (strcmp(mark, k->gameid)) {
            knownForget(dir);
            k = nullptr;
        }
    }
    if (!k) {
        if (s_nknown >= 64) return false;
        k = &s_known[s_nknown++];
        memset(k, 0, sizeof(*k));
        strcpy(k->dir, dir);
        if (!s_looking) {
            // the menus' page is on screen, in the whole block: no screen for
            // this session, and none of its memory there
            frank_crumb(CRUMB_SESSION, 0);
            fq_heap_session(true);
            fq_heap_big(true);
            g_system = new OSystem_RP2350();
            g_system->initBackend();
            registerConfManDefaults();
            PluginManager::instance().loadAllPlugins();
            s_looking = true;
        }
        quest_ui_looking(dir);
        lookAt(*k);
        if (!k->engine) {
            filesMark(dir, k->gameid);
            strcpy(k->title, "-");
        }
        knownSave();
    }
    if (!k->engine) return false;
    snprintf(g->displayName, sizeof(g->displayName), "%s", k->title);
    snprintf(g->engineHint, sizeof(g->engineHint), "%s", k->gameid);
    g->engine = (QuestEngine)k->engine;
    g->detected = true;
    return true;
}

// As scummvm's base/main.cpp runs a game: the engine's plugin makes it
static bool launchDetected(const QuestGame &g) {
    ConfMan.set("path", g.dirPath);
    ConfMan.setActiveDomain(gameDomain(g.dirPath));
    ConfMan.set("path", g.dirPath);
    ConfMan.set("gameid", g.engineHint);
    ConfMan.setInt("music_volume", fq_cfg.music);
    ConfMan.setInt("sfx_volume", fq_cfg.sfx);
    ConfMan.setInt("speech_volume", fq_cfg.speech);
    ConfMan.setBool("subtitles", fq_cfg.subtitles != 0);
    ConfMan.setInt("talkspeed", fq_cfg.talkspeed);
    ConfMan.setBool("object_labels", true);
    ConfMan.registerDefault("original_gui", false);
    ConfMan.registerDefault("dump_scripts", false);
    ConfMan.registerDefault("demo_mode", false);
    ConfMan.registerDefault("boot_param", 0);
    ConfMan.registerDefault("save_slot", -1);
    ConfMan.registerDefault("dimuse_tempo", 10);
    ConfMan.registerDefault("tempo", 0);
    ConfMan.registerDefault("easter_egg", "");
    ConfMan.registerDefault("opl_driver", "auto");
    static const char *const kOff[] = {"prefer_digitalsfx", "originalsaveload", "enable_black_lined_video", "windows_cursors",
                                       "silver_cursors", "enable_high_resolution_graphics", "disable_dithering", "native_fb01",
                                       "use_cdaudio", "copy_protection"};
    for (const char *off : kOff)
        ConfMan.registerDefault(off, false);
    PluginManager::instance().loadAllPlugins();

    const EnginePlugin *plugin = nullptr;
    EngineMan.findTarget(gameDomain(g.dirPath), &plugin);   // by the domain's "gameid"
    ::Engine *engine = nullptr;
    Common::Error err = plugin ? (*plugin)->createInstance(g_system, &engine) : Common::Error(Common::kUnsupportedGameidError);
    if (err.getCode() != Common::kNoError || !engine) {
        printf("Launch: %s is not in %s any more (%s)\n", g.engineHint, g.dirPath, err.getDesc().c_str());
        knownForget(strrchr(g.dirPath, '/') + 1);
        return false;
    }
    engine->initializePath(Common::FSNode(g.dirPath));
    err = engine->run();
    printf("%s: finished with code %d (%s)\n", g.engineHint, err.getCode(), err.getDesc().c_str());
    delete engine;
    return err.getCode() == Common::kNoError;
}

static QuestGame s_games[64] __attribute__((section(".psram_bss")));
static quest_game_t s_list[64] __attribute__((section(".psram_bss")));
static int s_count;

// The game list, after the welcome screen; and again after every game.
extern "C" void frank_quest_run(void) {
    cabal_mkdir("/quest/saves");
    int sel = 0;
    bool first = true;
    for (;;) {
        s_count = frank_quest_scan_games(s_games, 64);
        if (s_looking) {
            sessionEnd();
            fq_heap_big(false);
            s_looking = false;
        }
        printf("FRANK Quest: %d game(s) under /quest\n", s_count);
        if (s_count == 0) {
            quest_ui_wait("No games found", "Copy each game to its own folder under /quest on the SD card,",
                          "named as the README says: /quest/mi1, /quest/kq5 ...", "Any key: look again", nullptr);
            continue;
        }
        for (int i = 0; i < s_count; i++) {
            const char *slash = strrchr(s_games[i].dirPath, '/');
            s_list[i].label = s_games[i].displayName;
            s_list[i].tag = frank_quest_engine_tag(s_games[i].engine);
            s_list[i].id = slash ? slash + 1 : s_games[i].dirPath;
            // a detected one by its gameid: its folder may be called anything
            quest_info(s_games[i].detected ? s_games[i].engineHint : s_list[i].id, &s_list[i].year, &s_list[i].studio,
                       &s_list[i].desc);
            if (first && fq_cfg.last_game[0] && !strcmp(s_games[i].dirPath, fq_cfg.last_game)) sel = i;
        }
        first = false;
        frank_crumb(CRUMB_LAUNCHER, 0);
        sel = quest_ui_list(s_list, s_count, sel);

        const QuestGame &g = s_games[sel];
        {   // also clears a new clock's trial mark: the launcher was up
            snprintf(fq_cfg.last_game, sizeof(fq_cfg.last_game), "%s", g.dirPath);
            fq_cfg_save();
        }
        printf("FRANK Quest: launching %s (engine=%d path=%s)\n", g.displayName, (int)g.engine, g.dirPath);
        sessionBegin();
        quest_ui_playing(s_list, s_count, sel);
        frank_heap_report();
        frank_crumb(CRUMB_GAME, (uint32_t)g.engine);
        const bool ok = dispatchGame(g);
        printf("FRANK Quest: game %s\n", ok ? "completed cleanly" : "dispatch failed");
        frank_heap_report();
        if (quest_ui_next() < 0) quest_ui_keep_picture();
        sessionEnd();
    }
}
