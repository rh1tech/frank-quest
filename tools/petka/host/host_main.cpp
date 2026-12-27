/*
 * FRANK Quest - the petka engine on a desktop, for tests without the board
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *   petka_host GAME_DIR SAVE_DIR OUT_DIR SCRIPT
 *
 * The time is the engine's own (a delay passes at once), so a run is quick
 * and always the same. A script, a command a line, each when the one before
 * is done:
 *   wait MS, move X Y, click X Y, rclick X Y, key ASCII, shot NAME
 *   part N, room ID (go there), rooms PREFIX (every room, a shot of each)
 *   seqs PREFIX (all the cut-scenes, three pictures of each)
 *   monkey N SEED (N random moves, clicks, keys and rooms)
 *   play ROOM (from the game saved in slot 1: player.h, play.sh)
 *   save N, load N (as the F12 menu does), info, quit
 */
#define FORBIDDEN_SYMBOL_ALLOW_ALL
#include "backends/events/default/default-events.h"
#ifdef PETKA_M33		// the emulated board (m33/)
#include "backends/fs/rp2350/rp2350-fs-factory.h"
#include "m33/m33.h"
extern "C" {
#include "fq_platform.h"
}
#else
#include "backends/fs/posix/posix-fs-factory.h"
#endif
#include "backends/saves/default/default-saves.h"
#include "backends/timer/default/default-timer.h"
#include "audio/mixer_intern.h"
#include "base/plugins.h"
#include "common/config-manager.h"
#include "common/error.h"
#include "common/fs.h"
#include "common/system.h"
#include "engines/engine.h"
#include "engines/metaengine.h"
#include "graphics/palette.h"
#include "graphics/surface.h"

#define private public
#define protected public
#include "petka/petka.h"
#include "petka/q_manager.h"
#include "petka/q_system.h"
#include "petka/interfaces/main.h"
#include "petka/objects/object_star.h"
#include "petka/objects/object_case.h"
#include "petka/objects/object_cursor.h"
#include "petka/objects/heroes.h"
#include "petka/objects/text.h"
#include "petka/interfaces/sequence.h"
#include "petka/interfaces/dialog_interface.h"
#include "petka/big_dialogue.h"
#include "petka/flc.h"
#undef private
#undef protected

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

#include "player.h"

struct Cmd { std::string op; std::string a; int x, y; };
static std::vector<Cmd> s_script;
static std::string s_out;

class Host : public OSystem, public Common::EventSource, public PaletteManager, public Player::Out {
	uint32 _ms;
	unsigned long long _mixed;
	int _w, _h;
	byte _pal[768];
#ifdef PETKA_M33
	struct { byte *p; size_t n; void assign(size_t c, byte v) { p = fq_block; n = c; if (c > FQ_BLOCK_BYTES) abort(); memset(p, v, c); } size_t size() { return n; } byte &operator[](size_t i) { return p[i]; } } _px;	// as the board has it: not in the heap
#else
	std::vector<byte> _px;
#endif
	Graphics::Surface _surf;
	Audio::MixerImpl *_mixer;
	size_t _next, _room;
	uint32 _until;
	int _step;
	int _mx, _my;
	unsigned long long _loud;
	bool _quit = false;
	uint32 _rnd = 1;
	int _key = 0;
	size_t _peak = 0;
public:
	uint32 frames, copied;
	Player *player = 0;
	uint32 now() { return _ms; }
	size_t heap() { return _peak; }
	Host() : _ms(1000), _mixed(0), _w(0), _h(0), _mixer(0), _next(0), _room(0), _until(0), _step(0), _mx(320), _my(240), _loud(0), frames(0), copied(0) {
		memset(_pal, 0, sizeof(_pal));
	}
	void initBackend() {
#ifdef PETKA_M33
		_fsFactory = &RP2350FilesystemFactory::instance();
#else
		_fsFactory = new POSIXFilesystemFactory();
#endif
		_eventManager = new DefaultEventManager(this);
		_timerManager = new DefaultTimerManager();
		_mixer = new Audio::MixerImpl(this, 22050);
		_mixer->setReady(true);
		_savefileManager = new DefaultSaveFileManager(ConfMan.get("savepath"));
		OSystem::initBackend();
	}
	const GraphicsMode *getSupportedGraphicsModes() const { static const GraphicsMode m[] = {{"x", "x", 0}, {0, 0, 0}}; return m; }
	int getDefaultGraphicsMode() const { return 0; }
	bool setGraphicsMode(int) { return true; }
	int getGraphicsMode() const { return 0; }
	void initSize(uint w, uint h, const Graphics::PixelFormat *) { _w = w; _h = h; _px.assign(w * h, 0); }
	int16 getHeight() { return _h; }
	int16 getWidth() { return _w; }
	PaletteManager *getPaletteManager() { return this; }
	void setPalette(const byte *c, uint s, uint n) { memcpy(_pal + s * 3, c, n * 3); }
	void grabPalette(byte *c, uint s, uint n) { memcpy(c, _pal + s * 3, n * 3); }
	void copyRectToScreen(const void *buf, int pitch, int x, int y, int w, int h) {
		if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > _w || y + h > _h) { printf("HOST: bad rectangle %d %d %d %d\n", x, y, w, h); abort(); }
		copied += w * h;
		for (int i = 0; i < h; i++) memcpy(&_px[(y + i) * _w + x], (const byte *)buf + i * pitch, w);
	}
	Graphics::Surface *lockScreen() { return &_surf; }
	void unlockScreen() {}
	void fillScreen(uint32 c) { memset(&_px[0], c, _px.size()); }
	void updateScreen() {
		frames++;
#ifdef PETKA_M33
		pass(true);
#endif
	}
#ifdef PETKA_M33
	// What the board would have spent since the last frame: the card (a command SEEK_US, then
	// RATE KB a second) and the instructions (NS each: 504 MHz, about 2 cycles). The time goes on by it.
	enum { SEEK_US = 700, RATE = 3500, NS = 4 };
	unsigned long long _t0 = 0, _us = 0; m33_disk_t _d0 = {0, 0, 0, 0, 0};
	uint32 _frameCard = 0, _frameCpu = 0, _frameCmds = 0, _frameKb = 0;
	uint32 slow[6] = {0, 0, 0, 0, 0, 0}, worst = 0; unsigned long long cpuAll = 0, cardAll = 0;
	void pass(bool frame) {
		const m33_disk_t d = *m33_disk();
		const unsigned long long t = m33_ticks();
		const uint32 cmds = d.commands + d.wcommands - _d0.commands - _d0.wcommands, sec = d.sectors + d.wsectors - _d0.sectors - _d0.wsectors;
		const uint32 card = cmds * SEEK_US + (uint32)((unsigned long long)sec * 512 * 1000000 / (RATE * 1024)), cpu = (uint32)((t - _t0) * 50 * NS / 1000);
		_d0 = d; _t0 = t;
		_us += card + cpu; _ms += (uint32)(_us / 1000); _us %= 1000;
		_frameCard += card; _frameCpu += cpu; _frameCmds += cmds; _frameKb += sec / 2;
		if (!frame) return;
		const uint32 ms = (_frameCard + _frameCpu) / 1000;
		cpuAll += _frameCpu; cardAll += _frameCard;
		slow[ms < 20 ? 0 : ms < 50 ? 1 : ms < 100 ? 2 : ms < 250 ? 3 : ms < 1000 ? 4 : 5]++;
		if (ms > worst) worst = ms;
		if (ms >= 1000) {
			Petka::QSystem *q = Petka::g_vm ? Petka::g_vm->getQSystem() : 0;
			printf("SLOW|%u ms|card %u ms, %u reads, %u KB|cpu %u ms|part %d room %d|%s\n", ms, _frameCard / 1000, _frameCmds, _frameKb, _frameCpu / 1000,
				Petka::g_vm ? Petka::g_vm->getPart() : -1, q ? q->_mainInterface->_roomId : -1, Petka::g_vm && Petka::g_vm->_videoDec ? "video" : "");
		}
		_frameCard = _frameCpu = _frameCmds = _frameKb = 0;
	}
	void board(const char *what) {
		const uint32 n = MAX<uint32>(1, slow[0] + slow[1] + slow[2] + slow[3] + slow[4] + slow[5]);
		printf("BOARD|%s|stack %u, the player's %u|frames of <20 ms %u, <50 %u, <100 %u, <250 %u, <1000 %u, more %u, worst %u|a frame: cpu %u us, card %u us\n", what, m33_stack_used(), m33_other_used(),
			slow[0], slow[1], slow[2], slow[3], slow[4], slow[5], worst, (uint32)(cpuAll / n), (uint32)(cardAll / n));
		frank_heap_report();
		fflush(stdout);
	}
#endif
	void setShakePos(int) {}
	void showOverlay() {}
	void hideOverlay() {}
	Graphics::PixelFormat getOverlayFormat() const { return Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0); }
	void clearOverlay() {}
	void grabOverlay(void *, int) {}
	void copyRectToOverlay(const void *, int, int, int, int, int) {}
	int16 getOverlayHeight() { return _h; }
	int16 getOverlayWidth() { return _w; }
	bool showMouse(bool) { return false; }
	void warpMouse(int, int) {}
	void setMouseCursor(const void *, uint, uint, int, int, uint32, bool, const Graphics::PixelFormat *) {}
	uint32 getMillis() { return _ms; }
	void delayMillis(uint ms) {
		live();
#ifdef PETKA_M33
		pass(false);
#endif
		_ms += ms;
		((DefaultTimerManager *)_timerManager)->handler();
#ifdef __APPLE__
		malloc_statistics_t st;
		malloc_zone_statistics(0, &st);
		if (st.size_in_use > _peak) _peak = st.size_in_use;
#endif
		const unsigned long long want = (unsigned long long)_ms * 22050 / 1000;
		static int16 buf[2 * 4096];
		while (_mixed + 256 <= want) {
			memset(buf, 0, 1024);
			_mixer->mixCallback((byte *)buf, 1024);
			for (int i = 0; i < 512; i++) _loud += abs(buf[i]);
			_mixed += 256;
		}
#ifdef PETKA_M33
		_t0 = m33_ticks();		// the sound is the other core's
#endif
	}
	void getTimeAndDate(TimeDate &t) const { memset(&t, 0, sizeof(t)); t.tm_year = 126; t.tm_mon = 11; t.tm_mday = 25; t.tm_hour = 12; t.tm_min = 34; }
	MutexRef createMutex() { return (MutexRef)1; }
	void lockMutex(MutexRef) {}
	void unlockMutex(MutexRef) {}
	void deleteMutex(MutexRef) {}
	Audio::Mixer *getMixer() { return _mixer; }
	void quit() {}
	void displayMessageOnOSD(const char *) {}
	void logMessage(LogMessageType::Type, const char *m) { fputs(m, stdout); if (player && strstr(m, "ARNING")) player->warning(m); }

	// "live PIPE": the screen, 640x480 pal8, a frame each 80 ms of the game (board.py --watch)
	FILE *_live = 0; uint32 _liveAt = 0;
	void live() {
		if (!_live || _ms < _liveAt || _px.size() != 640 * 480) return;
		_liveAt = _ms + 80;
		byte p[1024];
		for (int i = 0; i < 256; i++) { p[4 * i] = _pal[3 * i + 2]; p[4 * i + 1] = _pal[3 * i + 1]; p[4 * i + 2] = _pal[3 * i]; p[4 * i + 3] = 255; }
		if (!fwrite(&_px[0], 640 * 480, 1, _live) || !fwrite(p, 1024, 1, _live)) { fclose(_live); _live = 0; }
	}
	void shot(const std::string &name) {
		FILE *f = fopen((s_out + "/" + name + ".ppm").c_str(), "wb");
		if (!f) { perror(name.c_str()); exit(1); }
		fprintf(f, "P6\n%d %d\n255\n", _w, _h);
		for (size_t i = 0; i < _px.size(); i++) fwrite(_pal + 3 * _px[i], 1, 3, f);
		fclose(f);
	}
	void info(const char *what) {
		size_t used = 0;
#ifdef __APPLE__
		malloc_statistics_t st;
		malloc_zone_statistics(0, &st);
		used = st.size_in_use;
#endif
		Petka::QSystem *q = Petka::g_vm ? Petka::g_vm->getQSystem() : 0;
		printf("%s: t %u ms, frames %u, copied %u KB, sound %llu, resources %u KB, heap %zu KB (peak %zu), part %d, room %d, sprites+bg %s\n", what, _ms, frames, copied >> 10,
			(unsigned long long)_loud, Petka::g_vm && Petka::g_vm->resMgr() ? Petka::g_vm->resMgr()->memory() >> 10 : 0, used >> 10, _peak >> 10,
			Petka::g_vm ? Petka::g_vm->getPart() : -1, q ? q->_mainInterface->_roomId : -1,
			q && q->_currInterface == q->_mainInterface.get() ? "main" : "other");
		_loud = 0; copied = 0; frames = 0;
	}
	bool pollEvent(Common::Event &e) {
		if (_ms < _until) return false;
		if (_quit) return false;
		if (_next >= s_script.size() || s_script[_next].op == "quit") { _quit = true; e.type = Common::EVENT_QUIT; return true; }
		const Cmd c = s_script[_next];
		Petka::QSystem *q = Petka::g_vm ? Petka::g_vm->getQSystem() : 0;
		if (c.op == "play") {		// player.h
			if (!player) player = new Player(*this, c.x);
#ifdef PETKA_M33
			pass(false);
			const bool has = player->poll(e);
			_t0 = m33_ticks();	// what the player did itself is not the board's
			if (has) return true;
#else
			if (player->poll(e)) return true;
#endif
			if (player->done()) { _next++; _until = _ms + 50; player = 0; }
			return false;
		}
#ifdef PETKA_M33
		if (c.op == "break") { _next++; if (c.x < 7) m33_break(c.x); else for (;;) { void *p = malloc(500000); printf("malloc %p\n", p); if (!p) break; } return false; }
		if (c.op == "board") { _next++; board(c.a.c_str()); return false; }
#endif
		if (c.op == "wait") { _next++; _until = _ms + c.x; return false; }
		if (c.op == "live") { _next++; _live = fopen(c.a.c_str(), "wb"); return false; }
		if (c.op == "shot") { _next++; shot(c.a); return false; }
		if (c.op == "info") { _next++; info(c.a.empty() ? "info" : c.a.c_str()); return false; }
		if (c.op == "move" || c.op == "click" || c.op == "rclick") {
			if (_step == 0) {
				e.type = Common::EVENT_MOUSEMOVE; _mx = c.x; _my = c.y; e.mouse = Common::Point(_mx, _my);
				if (c.op == "move") { _next++; _until = _ms + 60; } else { _step = 1; _until = _ms + 60; }
				return true;
			}
			if (_step == 1) { _step = 2; e.type = c.op == "click" ? Common::EVENT_LBUTTONDOWN : Common::EVENT_RBUTTONDOWN; }
			else { _step = 0; _next++; _until = _ms + 60; e.type = c.op == "click" ? Common::EVENT_LBUTTONUP : Common::EVENT_RBUTTONUP; }
			e.mouse = Common::Point(_mx, _my);
			return true;
		}
		if (c.op == "monkey") {		// N random things to do, the same every time for a seed
			if (_step == 0) { _rnd = c.y * 7919 + 1; }
			if (_step >= c.x) { _step = 0; _next++; return false; }
			_step++;
			_rnd = _rnd * 1103515245 + 12345;
			const uint r = (_rnd >> 8) & 0xFFFFFF;
			_until = _ms + 20 + r % 180;
			const uint what = r % 100;
			if (what < 45) { e.type = Common::EVENT_MOUSEMOVE; _mx = (r >> 7) % 640; _my = (r >> 14) % 480; }
			else if (what < 85) e.type = Common::EVENT_LBUTTONDOWN;
			else if (what < 89) e.type = Common::EVENT_RBUTTONDOWN;
			else {
				static const int keys[] = {'1', '2', '3', '4', '5', '6', 'i', 'm', 'o', 27, 'i', '2'};
				if (what < 91 && q && !q->_mainInterface->_dialog.isActive()) {
					const Common::Array<Petka::BGInfo> &b = q->_mainInterface->_bgs;
					if (b.size() && q->_currInterface == q->_mainInterface.get()) q->addMessage(b[(r >> 9) % b.size()].objId, Petka::kGoTo);
					return false;
				}
				e.type = _key ? Common::EVENT_KEYUP : Common::EVENT_KEYDOWN;
				if (!_key) _key = keys[(r >> 5) % 12];
				e.kbd.keycode = (Common::KeyCode)_key; e.kbd.ascii = _key; e.kbd.flags = 0;
				if (e.type == Common::EVENT_KEYUP) _key = 0;
			}
			e.mouse = Common::Point(_mx, _my);
			return true;
		}
		if (c.op == "key") {
			_until = _ms + 60;
			e.type = _step ? Common::EVENT_KEYUP : Common::EVENT_KEYDOWN;
			if (_step) { _step = 0; _next++; } else _step = 1;
			e.kbd.keycode = (Common::KeyCode)c.x; e.kbd.ascii = c.x; e.kbd.flags = 0;
			return true;
		}
		if (c.op == "part") { _next++; Petka::g_vm->loadPartAtNextFrame(c.x); _until = _ms + 50; return false; }
		if (c.op == "room" && q) { _next++; q->addMessage(c.x, Petka::kGoTo); _until = _ms + 100; return false; }
		if (c.op == "seqs" && q) {		// the cut-scenes (their names start with "Seq"), as the scripts start them
			const Common::Array<Petka::BGInfo> &b = q->_mainInterface->_bgs;
			if (_room >= b.size()) { _room = _step = 0; _next++; return false; }	// a scene went on to another part
			if (_step > 1) {
				char n[64];
				snprintf(n, sizeof n, "%s%d_%d", c.a.c_str(), b[_room].objId, _step - 1);
				shot(n); info(n);
			}
			if (_step >= 1 && _step < 4) { _until = _ms + 900; _step++; return false; }
			if (_step == 4) { _step = 0; _room++; }
			while (_room < b.size() && !q->findObject(b[_room].objId)->_name.hasPrefix("Seq")) _room++;
			if (_room >= b.size()) { _room = 0; _next++; return false; }
			q->addMessage(b[_room].objId, Petka::kSetSeq);
			_step = 1; _until = _ms + 10;
			return false;
		}
		if (c.op == "rooms" && q) {
			const Common::Array<Petka::BGInfo> &b = q->_mainInterface->_bgs;
			if (_step == 1) {
				char n[64];
				snprintf(n, sizeof n, "%s%d", c.a.c_str(), b[_room].objId);
				shot(n); info(n);
				_room++; _step = 0;
			}
			if (_room >= b.size()) { _room = 0; _next++; return false; }
			q->addMessage(b[_room].objId, Petka::kGoTo);
			_step = 1; _until = _ms + 700;
			return false;
		}
		if (c.op == "save") {
			_next++; _until = _ms + 100;
			g_engine->pauseEngine(true);
			const bool can = g_engine->canSaveGameStateCurrently();
			const Common::Error r = can ? g_engine->saveGameState(c.x, "host") : Common::Error(Common::kUnknownError);
			g_engine->pauseEngine(false);
			printf("save %d: can %d, %s\n", c.x, can, r.getDesc().c_str());
			return false;
		}
		if (c.op == "load") {
			if (!g_engine->canLoadGameStateCurrently()) return false;	// as the menu does: when the video is over
			_next++; _until = _ms + 200;
			const Common::Error r = g_engine->loadGameState(c.x);
			printf("load %d: %s\n", c.x, r.getDesc().c_str());
			return false;
		}
		printf("HOST: %s?\n", c.op.c_str());
		_next++;
		return false;
	}
	Common::EventSource *getDefaultEventSource() { return this; }
};

static Player *player() { return g_system ? ((Host *)g_system)->player : 0; }
void hostReaction(int obj, int opcode, unsigned i) { if (player()) player()->reaction(obj, opcode, i); }
void hostPhrase(int talker, const char *sound, bool found, const char *text) { if (player()) player()->phrase(talker, sound, found, text); }
void hostMissing(const char *kind, unsigned id, const char *name) { if (player()) player()->missing(kind, id, name); else printf("MISSING %s %u %s\n", kind, id, name); }
void hostPicture(int n, int l, int t, int r, int b) {
	static int frames, bad;
	if (player()) { player()->picture(n, l, t, r, b); return; }
	++frames;
	if (n) printf("CHECK %u: %d pixels differ in %d,%d-%d,%d; bad %d of %d\n", g_system->getMillis(), n, l, t, r, b, ++bad, frames);
	else if (frames % 1000 == 0) printf("CHECK ok: bad %d of %d\n", bad, frames);
}

#ifdef PETKA_M33
static int play(int argc, char **argv);
extern "C" int main(int argc, char **argv) {	// CARD_IMAGE, then the rest
	if (argc < 6 || !m33_card(argv[1])) { printf("BOARD: no card\n"); return 2; }
	fq_heap_session(true);
	fq_heap_big(true);
	frank_heap_report();
	const int r = play(argc - 1, argv + 1);
	fq_heap_session(false);
	return r;
}
static int play(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
	if (argc < 5) { fprintf(stderr, "petka_host GAME_DIR SAVE_DIR OUT_DIR SCRIPT\n"); return 2; }
	setvbuf(stdout, 0, _IOLBF, 0);
	s_out = argv[3];
	FILE *f = fopen(argv[4], "r");
	if (!f) { perror(argv[4]); return 1; }
	char line[256], op[32], a[64], b[64];
	while (fgets(line, sizeof line, f)) {
		a[0] = b[0] = 0;
		if (sscanf(line, "%31s %63s %63s", op, a, b) < 1 || op[0] == '#') continue;
		Cmd c; c.op = op; c.a = a; c.x = atoi(a); c.y = atoi(b);
		s_script.push_back(c);
	}
	fclose(f);
	Host *h = new Host;
	g_system = h;
	ConfMan.registerDefault("savepath", argv[2]);
	h->initBackend();
	ConfMan.addGameDomain("petka1");
	ConfMan.setActiveDomain("petka1");
	ConfMan.set("path", argv[1]);
	ConfMan.set("gameid", "petka1");
	ConfMan.setInt("music_volume", 192);
	ConfMan.setInt("sfx_volume", 192);
	ConfMan.setInt("speech_volume", 192);
	ConfMan.setBool("subtitles", true);
	PluginManager::instance().loadAllPlugins();
	{	// as the launcher looks for it
		Common::FSList files;
		Common::FSNode(argv[1]).getChildren(files, Common::FSNode::kListAll);
		const GameList found = EngineMan.detectGames(files);
		for (uint i = 0; i < found.size(); i++) printf("detected: %s, %s\n", found[i].getGameID().c_str(), found[i].getDescription().c_str());
	}
	const EnginePlugin *plugin = 0;
	EngineMan.findTarget("petka1", &plugin);
	Engine *e = 0;
	Common::Error err = plugin ? (*plugin)->createInstance(g_system, &e) : Common::Error(Common::kUnsupportedGameidError);
	if (err.getCode() != Common::kNoError || !e) { printf("not started: %s\n", err.getDesc().c_str()); return 1; }
	e->initializePath(Common::FSNode(argv[1]));
	err = e->run();
	h->info("end");
#ifdef PETKA_M33
	h->board("end");
#endif
	delete e;
	printf("finished: %s\n", err.getDesc().c_str());
	return err.getCode() == Common::kNoError ? 0 : 1;
}
