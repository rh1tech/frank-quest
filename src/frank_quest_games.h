/*
 * FRANK Quest
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 *
 * Derived from Cabal (https://github.com/project-cabal/cabal).
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The games on the SD card (/quest/<dir>) and the engine each belongs to.
 */

#ifndef FRANK_QUEST_GAMES_H
#define FRANK_QUEST_GAMES_H

#include <stdint.h>

// Engine dispatch tags, matched against the main dispatcher switch.
enum class QuestEngine : uint8_t {
	Scumm = 1,
	Sci   = 2,
	Kyra  = 3,
	Gob   = 4,
	Agi   = 5,
	// found by ScummVM's detectors only
	Sky   = 6,
	Queen = 7,
	Lure  = 8,
	Drascula = 9,
	DreamWeb = 10,
	Petka = 11,
};

// One entry in the detector table / selector list. `dirPath` is an
// absolute path on the SD card (e.g. "/quest/mi1"). `gameId` is the
// engine-specific ID string the dispatcher passes to the per-engine
// launcher — same strings the old hardcoded probe list in cabal_main()
// used. `displayName` is what the user sees in the selector.
struct QuestGame {
	char        dirPath[64];
	char        displayName[48];
	QuestEngine engine;
	uint8_t     engineSubtype;   // kyra sub-id, sci gameid slot, etc.
	char        engineHint[16];  // scumm dirName, sci gameid — small copy
	bool        detected;        // by ScummVM's own tables: engineHint is its gameid
};

// A folder the names' table does not know, looked at with ScummVM's detectors
// (frank_quest_main.cpp): its engine, gameid (15 characters) and title.
bool frank_quest_detect(const char *dir, QuestGame *g);

// Scan /quest/ and populate `out` (up to `maxOut` entries). Results are
// sorted alphabetically by displayName. Returns the number of games found.
int frank_quest_scan_games(QuestGame *out, int maxOut);

// The engine's short name for the launcher: "SCUMM", "SCI"...
const char *frank_quest_engine_tag(QuestEngine e);

#endif // FRANK_QUEST_GAMES_H
