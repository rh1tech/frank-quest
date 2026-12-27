/*
 * FRANK Quest
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 *
 * Derived from Cabal (https://github.com/project-cabal/cabal).
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The games on the SD card: /quest/<dir>, each directory matched against
 * the detector table (its name, and a file that must be there).
 */

#include "frank_quest_games.h"
#include "frank_quest_fs.h"

#include <stdio.h>
#include <string.h>

namespace {

// ---- detector table -----------------------------------------------
//
// Each entry is matched against a scanned /quest/<dir> entry. The
// directory name must equal `dirName`, and `probeFile` must exist
// relative to the directory (or be NULL for "directory alone is
// enough"). First match wins, so order specific variants before
// generics (e.g. "mi1ega" before "mi1").
struct Detector {
	const char *dirName;
	const char *probeFile;       // NULL = no file probe
	const char *displayName;
	QuestEngine engine;
	uint8_t     engineSubtype;   // kyra gameId; unused for other engines
	const char *engineHint;      // scumm dirName / sci gameid
};

// Detector entries cover the same games that the old hardcoded
// cabal_main() list supported. Ordering: SCUMM first (most specific
// directory names), then SCI, then Kyra/Gob/AGI.
const Detector kDetectors[] = {
	// --- SCUMM v4 ---
	{"mi1",      "000.LFL",       "Monkey Island",     QuestEngine::Scumm, 0, "mi1"},
	{"mi1ega",   "000.LFL",       "Monkey Island (EGA)",     QuestEngine::Scumm, 0, "mi1ega"},
	{"loom",     "000.LFL",       "Loom",                       QuestEngine::Scumm, 0, "loom"},
	// --- SCUMM v5 ---
	{"mi1cd",    "monkey.000",    "Monkey Island (CD)",      QuestEngine::Scumm, 0, "mi1cd"},
	{"monkey",   "monkey.000",    "Monkey Island (CD)",      QuestEngine::Scumm, 0, "monkey"},
	{"mi2",      "monkey2.000",   "Monkey Island 2: LeChuck's Revenge",QuestEngine::Scumm, 0, "mi2"},
	{"monkey2",  "monkey2.000",   "Monkey Island 2: LeChuck's Revenge",QuestEngine::Scumm, 0, "monkey2"},
	{"atlantis", "atlantis.000",  "Indiana Jones: Fate of Atlantis", QuestEngine::Scumm, 0, "atlantis"},
	{"indy4",    "atlantis.000",  "Indiana Jones: Fate of Atlantis", QuestEngine::Scumm, 0, "indy4"},
	// --- SCUMM v6 ---
	{"dott",     "tentacle.000",  "Day of the Tentacle",              QuestEngine::Scumm, 0, "dott"},
	{"tentacle", "tentacle.000",  "Day of the Tentacle",              QuestEngine::Scumm, 0, "tentacle"},
	{"samnmax",  NULL,            "Sam & Max Hit the Road",           QuestEngine::Scumm, 0, "samnmax"},
	{"sam",      NULL,            "Sam & Max Hit the Road",           QuestEngine::Scumm, 0, "sam"},
	// --- SCUMM v7 ---
	{"ft",       "ft.la0",        "Full Throttle",                    QuestEngine::Scumm, 0, "ft"},
	{"fulltp",   "ft.la0",        "Full Throttle",                    QuestEngine::Scumm, 0, "fulltp"},

	// --- SCI (Sierra) ---
	{"kq1",      NULL, "King's Quest I",                 QuestEngine::Sci, 0, "kq1"},
	{"kq4",      NULL, "King's Quest IV",                QuestEngine::Sci, 0, "kq4"},
	{"kq5",      NULL, "King's Quest V",                 QuestEngine::Sci, 0, "kq5"},
	{"kq6",      NULL, "King's Quest VI",                QuestEngine::Sci, 0, "kq6"},
	{"lsl1",     NULL, "Leisure Suit Larry 1",           QuestEngine::Sci, 0, "lsl1"},
	{"lsl2",     NULL, "Leisure Suit Larry 2",           QuestEngine::Sci, 0, "lsl2"},
	{"lsl3",     NULL, "Leisure Suit Larry 3",           QuestEngine::Sci, 0, "lsl3"},
	{"lsl5",     NULL, "Leisure Suit Larry 5",           QuestEngine::Sci, 0, "lsl5"},
	{"lsl6",     NULL, "Leisure Suit Larry 6",           QuestEngine::Sci, 0, "lsl6"},
	{"sq1",      NULL, "Space Quest I",                  QuestEngine::Sci, 0, "sq1"},
	{"sq3",      NULL, "Space Quest III",                QuestEngine::Sci, 0, "sq3"},
	{"sq4",      NULL, "Space Quest IV",                 QuestEngine::Sci, 0, "sq4"},
	{"sq5",      NULL, "Space Quest V",                  QuestEngine::Sci, 0, "sq5"},
	{"pq1",      NULL, "Police Quest I",                 QuestEngine::Sci, 0, "pq1"},
	{"pq2",      NULL, "Police Quest II",                QuestEngine::Sci, 0, "pq2"},
	{"pq3",      NULL, "Police Quest III",               QuestEngine::Sci, 0, "pq3"},
	{"qfg1vga",  NULL, "Quest for Glory I",        QuestEngine::Sci, 0, "qfg1vga"},
	{"qfg1",     NULL, "Quest for Glory I",              QuestEngine::Sci, 0, "qfg1"},
	{"qfg2",     NULL, "Quest for Glory II",             QuestEngine::Sci, 0, "qfg2"},
	{"qfg3",     NULL, "Quest for Glory III",            QuestEngine::Sci, 0, "qfg3"},
	{"iceman",     NULL, "Codename: ICEMAN",             QuestEngine::Sci, 0, "iceman"},
	{"laurabow2",  NULL, "Laura Bow 2: Dagger of Amon Ra",QuestEngine::Sci, 0, "laurabow2"},
	{"laurabow",   NULL, "Laura Bow: Colonel's Bequest", QuestEngine::Sci, 0, "laurabow"},
	{"longbow",    NULL, "Conquests of the Longbow",     QuestEngine::Sci, 0, "longbow"},
	{"ecoquest2",  NULL, "EcoQuest 2",                   QuestEngine::Sci, 0, "ecoquest2"},
	{"ecoquest",   NULL, "EcoQuest",                     QuestEngine::Sci, 0, "ecoquest"},
	{"freddy",     NULL, "Freddy Pharkas",               QuestEngine::Sci, 0, "freddy"},
	{"jones",      NULL, "Jones in the Fast Lane",       QuestEngine::Sci, 0, "jones"},
	{"pepper",     NULL, "Pepper's Adventures in Time",  QuestEngine::Sci, 0, "pepper"},
	{"slater",     NULL, "Slater & Charlie Go Camping",  QuestEngine::Sci, 0, "slater"},
	{"castlebrain",NULL, "Castle of Dr. Brain",          QuestEngine::Sci, 0, "castlebrain"},
	{"islandbrain",NULL, "Island of Dr. Brain",          QuestEngine::Sci, 0, "islandbrain"},
	{"mothergoose",NULL, "Mixed-Up Mother Goose",        QuestEngine::Sci, 0, "mothergoose"},
	{"camelot",    NULL, "Conquests of Camelot",         QuestEngine::Sci, 0, "camelot"},

	// --- Kyra ---
	{"kyra2",       NULL, "Kyrandia 2: Hand of Fate",   QuestEngine::Kyra, 1, ""},
	{"kyr2",        NULL, "Kyrandia 2: Hand of Fate",   QuestEngine::Kyra, 1, ""},
	{"kyrandia2",   NULL, "Kyrandia 2: Hand of Fate",   QuestEngine::Kyra, 1, ""},
	{"handoffate",  NULL, "Kyrandia 2: Hand of Fate",   QuestEngine::Kyra, 1, ""},
	{"kyra1",       NULL, "Legend of Kyrandia",                 QuestEngine::Kyra, 0, ""},
	{"kyr1",        NULL, "Legend of Kyrandia",                 QuestEngine::Kyra, 0, ""},
	{"kyrandia",    NULL, "Legend of Kyrandia",                 QuestEngine::Kyra, 0, ""},

	// --- Gobliiins ---
	{"gob1",  NULL, "Gobliiins",     QuestEngine::Gob, 1, ""},
	{"gob2",  NULL, "Gobliins 2",    QuestEngine::Gob, 2, ""},
	{"gob3",  NULL, "Goblins 3",     QuestEngine::Gob, 3, ""},
	{"gob",   NULL, "Gobliiins", QuestEngine::Gob, 0, ""},

	// --- AGI (Sierra pre-SCI) ---
	{"agi",   NULL, "AGI fan-made / generic",  QuestEngine::Agi, 0, ""},
};

constexpr int kNumDetectors = sizeof(kDetectors) / sizeof(kDetectors[0]);

int strcasecmp_ascii(const char *a, const char *b) {
	while (*a && *b) {
		char ca = *a, cb = *b;
		if (ca >= 'A' && ca <= 'Z') ca = ca - 'A' + 'a';
		if (cb >= 'A' && cb <= 'Z') cb = cb - 'A' + 'a';
		if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
		++a; ++b;
	}
	return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

// Scan /quest/ for directories and match against the detector table.
int scanGames(QuestGame *out, int maxOut) {
	const char *root = "/quest";
	if (!cabal_path_exists(root)) {
		printf("Selector: /quest does not exist on SD card\n");
		return 0;
	}

	CabalDir *dir = cabal_dir_open(root);
	if (!dir) {
		printf("Selector: cannot open /quest\n");
		return 0;
	}

	int count = 0;
	CabalDirEntry entry;
	while (cabal_dir_read(dir, &entry) && count < maxOut) {
		if (!entry.isDirectory) continue;

		// Match against detector table.
		const Detector *d = NULL;
		for (int i = 0; i < kNumDetectors; ++i) {
			if (strcasecmp_ascii(entry.name, kDetectors[i].dirName) != 0)
				continue;
			if (kDetectors[i].probeFile) {
				char probe[128];
				snprintf(probe, sizeof(probe), "%s/%s/%s",
				         root, entry.name, kDetectors[i].probeFile);
				if (!cabal_path_exists(probe)) continue;
			}
			d = &kDetectors[i];
			break;
		}
		if (!d) {
			QuestGame u;
			memset(&u, 0, sizeof(u));
			snprintf(u.dirPath, sizeof(u.dirPath), "%s/%s", root, entry.name);
			if (entry.name[0] != '.' && strcasecmp_ascii(entry.name, "saves") != 0 && frank_quest_detect(entry.name, &u)) {
				out[count++] = u;
				printf("Selector: found %s -> %s\n", u.dirPath, u.displayName);
			} else {
				printf("Selector: %s: no game found\n", u.dirPath);
			}
			continue;
		}

		QuestGame *g = &out[count++];
		snprintf(g->dirPath, sizeof(g->dirPath), "%s/%s", root, entry.name);
		strncpy(g->displayName, d->displayName, sizeof(g->displayName) - 1);
		g->displayName[sizeof(g->displayName) - 1] = 0;
		g->engine = d->engine;
		g->engineSubtype = d->engineSubtype;
		g->detected = false;
		strncpy(g->engineHint, d->engineHint, sizeof(g->engineHint) - 1);
		g->engineHint[sizeof(g->engineHint) - 1] = 0;

		printf("Selector: found %s -> %s\n", g->dirPath, g->displayName);
	}
	cabal_dir_close(dir);

	// Sort alphabetically by displayName. N is small so insertion sort
	// is fine and avoids pulling in qsort.
	for (int i = 1; i < count; ++i) {
		QuestGame tmp = out[i];
		int j = i;
		while (j > 0 && strcasecmp_ascii(out[j - 1].displayName, tmp.displayName) > 0) {
			out[j] = out[j - 1];
			--j;
		}
		out[j] = tmp;
	}

	return count;
}


} // namespace

int frank_quest_scan_games(QuestGame *out, int maxOut) {
	return scanGames(out, maxOut);
}

const char *frank_quest_engine_tag(QuestEngine e) {
	switch (e) {
	case QuestEngine::Scumm: return "SCUMM";
	case QuestEngine::Sci: return "SCI";
	case QuestEngine::Kyra: return "KYRA";
	case QuestEngine::Gob: return "GOB";
	case QuestEngine::Agi: return "AGI";
	case QuestEngine::Sky: return "SKY";
	case QuestEngine::Queen: return "QUEEN";
	case QuestEngine::Lure: return "LURE";
	case QuestEngine::Drascula: return "DRAS";
	case QuestEngine::DreamWeb: return "DREAM";
	case QuestEngine::Petka: return "PETKA";
	}
	return "?";
}
