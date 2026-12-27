/*
 * FRANK Quest - plays the petka engine by itself: goes to a room, finds what
 * can be clicked, and does with it all that a player can (see play.sh)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * It is a thread that runs only while the engine waits in pollEvent(), so
 * what it does is written down in the order it is done. It clicks with the
 * events of a mouse and a keyboard; the engine's state is only looked at,
 * but for these, marked "forced" in what it reports:
 *   - it goes to the room by the script's own message, not by walking there;
 *   - a reaction for another status of an object, or of one that is not on the
 *     screen: the scripts that set the status and show it are run first ("by");
 *     if there are none in the room, the status is set and the object shown;
 *   - what still cannot be clicked gets the click's message ("sent");
 *   - an item is put into the suitcase (it is taken out of it by clicks).
 */
#ifdef PETKA_M33
#include "m33/m33.h"
#else
#include <pthread.h>
#endif
#include <map>
#include <set>
#include <functional>
#include "hooks.h"

using namespace Petka;

class Player {
public:
	struct Out { virtual void shot(const std::string &) = 0; virtual uint32 now() = 0; virtual size_t heap() = 0; };

	Player(Out &out, int room) : _out(out), _room(room) {
#ifdef PETKA_M33
		m33_other_start([](void *p) { Player *me = (Player *)p; me->run(); me->_done = true; }, this);
#else
		pthread_mutex_init(&_m, 0); pthread_cond_init(&_c, 0);
		pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16 << 20);
		pthread_create(&_t, &a, [](void *p) -> void * { Player *me = (Player *)p; me->waitTurn(true); me->run(); me->_done = true; me->give(false); return 0; }, this);
#endif
	}
	bool done() const { return _done; }
	// from pollEvent()
	bool poll(Common::Event &e) {
		if (_done || (int32)(_wake - _out.now()) > 0) return false;
		_has = false;
		give(true);
		waitTurn(false);
		if (_has) e = _event;
		return _has;
	}

	/* ---- what the engine tells ---- */
	void reaction(int obj, int op, uint i) {
		_progress = _out.now(); _ran.insert(std::make_pair(obj, i)); _doing.insert(std::make_pair(obj, op)); }
	void phrase(int talker, const char *sound, bool found, const char *text) {
		_phrases++; _taskPhrases++; _phraseAt = _out.now(); _last = text; _progress = _out.now();
		if (!found && *text) issue("no-speech", std::string(sound) + ": " + text);
	}
	void missing(const char *kind, uint id, const char *name) {
		if (_missing.insert(name).second) issue("missing", std::string(kind) + " " + std::to_string(id) + " " + name);
	}
	void picture(int n, int l, int t, int r, int b) {
		_frames++;
		if (!n) { _bad = 0; return; }
		_badFrames++;
		if (++_bad == 50) {
			char s[96]; snprintf(s, sizeof s, "%d pixels are old in %d,%d-%d,%d", n, l, t, r, b);
			issue("picture", s);
		}
	}
	void warning(const char *m) { std::string s(m); while (!s.empty() && s[s.size() - 1] == '\n') s.resize(s.size() - 1); issue("warning", s); }

private:
	/* ---- the turns ---- */
	volatile bool _done = false;
#ifdef PETKA_M33
	void give(bool mine) { m33_other(mine); }
	void waitTurn(bool) {}
#else
	pthread_t _t; pthread_mutex_t _m; pthread_cond_t _c;
	bool _mine = false;
	void give(bool mine) { pthread_mutex_lock(&_m); _mine = mine; pthread_cond_broadcast(&_c); pthread_mutex_unlock(&_m); }
	void waitTurn(bool mine) { pthread_mutex_lock(&_m); while (_mine != mine) pthread_cond_wait(&_c, &_m); pthread_mutex_unlock(&_m); }
#endif
	void sleep(uint ms) { _wake = _out.now() + ms; give(false); waitTurn(true); }
	void send(const Common::Event &e, uint ms) { _event = e; _has = true; sleep(ms); }

	void move(int x, int y) {
		Common::Event e; e.type = Common::EVENT_MOUSEMOVE; e.mouse = Common::Point(x, y); _mx = x; _my = y; send(e, 30);
	}
	void click(bool right = false) {
		Common::Event e; e.type = right ? Common::EVENT_RBUTTONDOWN : Common::EVENT_LBUTTONDOWN; e.mouse = Common::Point(_mx, _my); send(e, 30);
		e.type = right ? Common::EVENT_RBUTTONUP : Common::EVENT_LBUTTONUP; send(e, 20);
	}
	void key(int k) {
		Common::Event e; e.type = Common::EVENT_KEYDOWN; e.kbd.keycode = (Common::KeyCode)k; e.kbd.ascii = k; e.kbd.flags = 0; send(e, 30);
		e.type = Common::EVENT_KEYUP; send(e, 20);
	}

	/* ---- the game as it is ---- */
	QSystem *q() { return g_vm->getQSystem(); }
	InterfaceMain *mi() { return q()->_mainInterface.get(); }
	bool video() { return g_vm->_videoDec != 0; }
	static std::string name(QMessageObject *o) { return o ? std::string(o->_name.c_str()) : "?"; }

	// 0: the player has the control; else what the game is doing
	const char *busy() {
		if (video()) return "video";
		if (g_vm->_shouldChangePart) return "part";
		QSystem *s = q();
		if (s->_currInterface == s->_sequenceInterface.get()) return "sequence";
		if (s->_currInterface != s->_mainInterface.get()) return "other";
		DialogInterface &d = mi()->_dialog;
		if (d._state == kMenu) return "menu";
		if (d._state == kPlaying) return "phrase";
		if (mi()->_hasTextDesc) return "description";
		if (s->getPetka()->_isWalking || s->getChapay()->_isWalking) return "walk";
		if (!s->getStar()->_isActive || !s->getCursor()->_isShown) return "scene";
		// (kHalf: an animation's middle; one of two frames sends it for ever, and with
		// frames as long as the board's there is always one on its way)
		for (Common::List<QMessage>::iterator it = s->_messages.begin(); it != s->_messages.end(); ++it)
			if (it->opcode != kHalf) return "messages";
		return 0;
	}

	// until the player has the control again, doing what a player does meanwhile
	bool settle(uint patience = 200000) {	// the lecture in the club takes 157 s
		_progress = _out.now();
		const uint32 begin = _out.now();
		uint quiet = 0, menus = 0;
		std::string was;
		int wasRoom = mi()->_roomId;
		while (true) {
			sleep(40);
			const char *b = busy();
			if (!video() && !g_vm->_shouldChangePart && mi()->_roomId != wasRoom) { wasRoom = mi()->_roomId; _progress = _out.now(); }
			if (!b) { if (++quiet >= 6) return true; continue; }
			quiet = 0;
			if (was != b) { was = b; _progress = _out.now(); }
			if (_out.now() - _progress > patience || _out.now() - begin > 600000) {
				_stuck = b;
				state(); if (!strcmp(b, "walk")) { sleep(3000); state(); }
				return false;
			}
			if (!strcmp(b, "video")) {
				if (_out.now() - _progress > 1500) { shotOnce("video"); click(); }
			} else if (!strcmp(b, "phrase") || (!strcmp(b, "sequence") && q()->_sequenceInterface->findObject(-2))) {
				if (_out.now() - _phraseAt == 0) continue;
				if (_taskPhrases == 1 && _out.now() - _phraseAt > 200) shotOnce("talk");
				// the first phrase of every tenth task is listened to, up to its end
				const bool listen = _taskPhrases == 1 && _task % 10 == 0;
				if (!listen && _out.now() - _phraseAt > 250) click();
			} else if (!strcmp(b, "menu")) {
				shotOnce("menu");
				QTextChoice *t = 0;
				for (uint i = 0; i < mi()->_objs.size(); i++) if (mi()->_objs[i]->_resourceId == -2) t = (QTextChoice *)mi()->_objs[i];
				if (!t || !t->_choices.size()) { sleep(100); continue; }
				// a line not said yet, else the next one round
				uint pick = t->_choices.size();
				for (uint i = 0; i < t->_choices.size() && pick == t->_choices.size(); i++)
					if (!_said.count(t->_choices[i].c_str())) pick = i;
				if (pick == t->_choices.size()) pick = (t->_choices.size() - 1 + menus) % t->_choices.size();
				_said.insert(t->_choices[pick].c_str());
				menus++; _menus++;
				const Common::Rect r = t->_rects[pick];
				move(t->_rect.left + r.width() / 2, t->_rect.top + (r.top + r.bottom) / 2);
				click();
				_progress = _out.now();
				if (menus > 150) { _stuck = "menu for ever"; return false; }
			} else if (!strcmp(b, "description")) {
				if (_out.now() - _progress > 300) { shotOnce("description"); click(); }
			} else if (!strcmp(b, "other")) {
				if (_out.now() - _progress > 500) { shotOnce("map"); key(27); }
			} else if (!strcmp(b, "sequence")) {
				if (_out.now() - _progress > 700) shotOnce("scene");
			}
		}
	}

	void state() {
		QSystem *s = q();
		DialogInterface &d = mi()->_dialog;
		printf("STATE|part %d room %d|star %d cursor %d|dialogue: id %d state %d user %d talker %d sender %d sound %s op %d|petka: shown %d hold %d walk %d at %d,%d to %d,%d k %.2f|vich: shown %d hold %d walk %d\n", g_vm->getPart(), mi()->_roomId,
			s->getStar()->_isActive, s->getCursor()->_isShown, d._id, d._state, d._isUserMsg, d._talker ? d._talker->_id : -1, d._sender ? d._sender->_id : -1, d._soundName.c_str(),
			g_vm->getBigDialogue()->_currOp ? g_vm->getBigDialogue()->_currOp->type : -1,
			s->getPetka()->_isShown, s->getPetka()->_holdMessages, s->getPetka()->_isWalking, (int)s->getPetka()->_walk->currPos().x, (int)s->getPetka()->_walk->currPos().y, s->getPetka()->_destX, s->getPetka()->_destY, s->getPetka()->_k, s->getChapay()->_isShown, s->getChapay()->_holdMessages, s->getChapay()->_isWalking);
		for (Common::List<QMessage>::iterator it = s->_messages.begin(); it != s->_messages.end(); ++it) printf("WAITS|%d op %d (%d %d %d)\n", it->objId, it->opcode, it->arg1, it->arg2, it->arg3);
		for (uint i = 0; i < s->_currInterface->_objs.size(); i++) {
			QMessageObject *o = (QMessageObject *)s->_currInterface->_objs[i];
			if (o->_resourceId == -2 || !o->_isShown) continue;
			FlicDecoder *f = g_vm->resMgr()->getFlic(o->_resourceId);
			printf("SHOWN|%d %s|res %d|frame %d of %d|animate %d hold %d status %d\n", o->_id, name(o).c_str(), o->_resourceId, f ? f->getCurFrame() : -1, f ? (int)f->getFrameCount() : -1, o->_animate, o->_holdMessages, o->_status);
		}
		const Common::Array<DialogGroup> &g = g_vm->getBigDialogue()->_objDialogs;
		for (uint i = 0; i < g.size(); i++)
			for (uint j = 0; j < g[i].handlers.size(); j++) printf("WORDS|%d|op %d from %d\n", g[i].objId, g[i].handlers[j].opcode & 0xffff, g[i].handlers[j].opcode >> 16);
	}

	/* ---- what there is to click ---- */
	struct Spot { int x, y, n; };
	std::map<int, Spot> scan() {
		std::map<int, std::vector<Common::Point> > at;
		Common::Array<QVisibleObject *> &o = mi()->_objs;
		for (int y = 3; y < 480; y += 6)
			for (int x = 3; x < q()->_sceneWidth; x += 6)
				for (int i = o.size() - 1; i >= 0; i--) {
					if (o[i]->_resourceId == -2) continue;
					if (!o[i]->isInPoint(Common::Point(x, y))) continue;
					at[((QMessageObject *)o[i])->_id].push_back(Common::Point(x, y));
					break;
				}
		std::map<int, Spot> r;
		for (std::map<int, std::vector<Common::Point> >::iterator it = at.begin(); it != at.end(); ++it) {
			const std::vector<Common::Point> &v = it->second;
			long cx = 0, cy = 0; for (size_t i = 0; i < v.size(); i++) { cx += v[i].x; cy += v[i].y; }
			cx /= (long)v.size(); cy /= (long)v.size();
			size_t best = 0; long bd = 1L << 40;
			for (size_t i = 0; i < v.size(); i++) { const long d = (v[i].x - cx) * (v[i].x - cx) + (v[i].y - cy) * (v[i].y - cy); if (d < bd) { bd = d; best = i; } }
			Spot s = {v[best].x, v[best].y, (int)v.size()}; r[it->first] = s;
		}
		return r;
	}
	void scrollTo(int x) {
		const int off = CLIP<int>(x - 320, 0, MAX(0, q()->_sceneWidth - 640));
		if (x - q()->_xOffset >= 20 && x - q()->_xOffset < 620) return;
		q()->_reqOffset = off;
		for (int i = 0; i < 100 && q()->_xOffset != off; i++) sleep(20);
	}

	/* ---- the report ---- */
	void issue(const char *kind, const std::string &what) {
		const std::string k = std::string(kind) + what + _what;
		if (!_issues.insert(k).second) return;
		char n[64]; snprintf(n, sizeof n, "issue_%d_%d_%d", _part, _room, (int)_issues.size());
		if (!video() && strcmp(kind, "no-speech")) _out.shot(n); else n[0] = 0;
		printf("ISSUE|%s|%d|%d|%s|%s|%s\n", kind, _part, _room, _what.c_str(), what.c_str(), n);
	}
	void shotOnce(const char *kind) {
		if (_shotTask == _task || _shots[kind] >= 3) return;
		_shotTask = _task; _shots[kind]++;
		char n[64]; snprintf(n, sizeof n, "play_%d_%d_%s%d", _part, _room, kind, _shots[kind]);
		_out.shot(n);
		printf("SHOT|%s|%s\n", n, _what.c_str());
	}

	/* ---- doing ---- */
	bool load(int slot) {
		for (int i = 0; i < 200 && (video() || g_vm->_shouldChangePart); i++) { if (video()) click(); sleep(50); }
		const Common::Error e = g_vm->loadGameState(slot);
		if (e.getCode() != Common::kNoError) { issue("load", e.getDesc().c_str()); return false; }
		_loads++;
		sleep(60);
		return settle();
	}
	enum { kActs = 6 };
	static const char *actName(int a) { static const char *n[] = {"look", "walk", "take", "use", "talk", "vich"}; return n[a]; }
	static int opOf(int a) { static const int o[] = {kLook, kWalk, kTake, kUse, kTalk, kObjectUse}; return o[a]; }

	// true: still in the room, with the control
	bool act(QMessageObject *o, const Spot &s, int a, const std::string &how) {
		_task++; _taskPhrases = 0; _tasks++;
		_what = std::string(how) + actName(a) + " " + std::to_string(o->_id) + " " + name(o);
		scrollTo(s.x);
		key('1' + a);
		move(s.x - q()->_xOffset, s.y);
		return finish(o->_id);
	}
	bool finish(int target) {
		const int under = mi()->_objUnderCursor ? ((QMessageObject *)mi()->_objUnderCursor)->_id : -1;
		if (under != target && under != -1) _elsewhere++;
		_doing.clear();
		click();
		const bool ok = settle();
		if (!ok) issue("stuck", _stuck + ", last said: " + _last);
		const bool here = !video() && g_vm->getPart() == _part && mi()->_roomId == _room;
		if (ok && !here) { printf("EXIT|%d|%d|%s|part %d room %d\n", _part, _room, _what.c_str(), g_vm->getPart(), mi()->_roomId); shotOnce("exit"); }
		_heap = MAX(_heap, _out.heap()); _res = MAX(_res, (size_t)g_vm->resMgr()->memory());
		return ok && here;
	}

	bool withItem(int item, QMessageObject *o, const Spot &s, const std::string &how) {
		QMessageObject *it = q()->findObject(item);
		if (!it) return true;
		_task++; _taskPhrases = 0; _tasks++;
		_what = how + "item " + std::to_string(item) + " " + name(it) + " on " + std::to_string(o->_id) + " " + name(o);
		scrollTo(s.x);
		QObjectCase *c = q()->getCase();
		c->_items.clear(); c->_items.push_back(item); c->_itemIndex = 0;
		it->_isShown = it->_isActive = true;
		key('i'); sleep(100);
		bool have = false;
		static const int keys[] = {'3', '4'};
		for (int k = 0; k < 2 && !have; k++) {
			FlicDecoder *f = g_vm->resMgr()->getFlic(it->_resourceId);
			int px = -1, py = -1;
			for (int y = 0; y < 480 && px < 0 && f; y += 4)
				for (int x = 0; x < 640; x += 4)
					if (it->isInPoint(Common::Point(x + q()->_xOffset, y)) && it->isInPoint(Common::Point(x + 4 + q()->_xOffset, y + 4))) { px = x + 2; py = y + 2; break; }
			if (px < 0) break;
			key(keys[k]); move(px, py);
			if (k == 0) shotOnce("case");
			click(); settle(20000);
			have = q()->getCursor()->_actionType == kActionObjUse;
		}
		if (!have) {		// as its script would, if it has a cursor
			_itemsForced++;
			int cur = -1;
			for (uint i = 0; i < it->_reactions.size(); i++)
				for (uint j = 0; j < it->_reactions[i].messages.size(); j++)
					if (it->_reactions[i].messages[j].opcode == kCursor && it->_reactions[i].messages[j].arg1 != 0xffff) cur = it->_reactions[i].messages[j].arg1;
			if (cur < 0) { printf("NOITEM|%d|%d|%s\n", _part, _room, _what.c_str()); if (c->_isShown) key('i'); return settle(); }
			q()->addMessage(item, kCursor, cur); sleep(60);
		}
		if (c->_isShown) key('i');
		sleep(60);
		move(s.x - q()->_xOffset, s.y);
		return finish(o->_id);
	}

	static bool clickOp(int op) { return op == kLook || op == kWalk || op == kTake || op == kUse || op == kTalk || op == kObjectUse; }

	bool away() { return video() || g_vm->getPart() != _part || mi()->_roomId != _room || busy(); }

	// can it be clicked from the start (it needs no picture for that), or does a script see to it?
	bool everShown(QMessageObject *o) {
		if (o->_isActive || o->_isShown || o->_id < 2 || _seen.count(o->_id)) return true;
		for (uint i = 0; i < q()->_allObjects.size(); i++) {
			const Common::Array<QReaction> &rs = q()->_allObjects[i]->_reactions;
			for (uint r = 0; r < rs.size(); r++)
				for (uint j = 0; j < rs[r].messages.size(); j++) {
					const QMessage &m = rs[r].messages[j];
					if (m.objId == o->_id && (m.opcode == kOn || (m.opcode == kActive && m.arg1))) return true;
				}
		}
		return false;
	}

	// runs the scripts of the room that give an object its status and show it
	std::string reach(const std::vector<int> &ids, int id, int status, int depth, std::set<std::pair<int, int> > &on) {
		std::string by;
		for (int what = 0; what < 2; what++) {		// 0: the status, 1: to be seen
			bool ok = false;
			for (size_t k = 0; k < ids.size() && !ok; k++) {
				QMessageObject *s = q()->findObject(ids[k]);
				for (uint r = 0; s && r < s->_reactions.size() && !ok; r++) {
					QMessageObject *o = q()->findObject(id);
					if (what ? o->_isActive : status == -1 || o->_status == status) { ok = true; break; }
					bool does = false;
					int a1 = 0, a2 = 0, a3 = 0;
					const QReaction &c = s->_reactions[r];
					for (uint j = 0; j < c.messages.size(); j++) {
						const QMessage &m = c.messages[j];
						if (m.objId == id && (what ? m.opcode == kOn || (m.opcode == kActive && m.arg1) : m.opcode == kStatus && (int8)m.arg1 == status)) does = true;
						if (m.opcode == kIf) { if (m.arg1 != 0xffff) a1 = m.arg1; if (m.arg2 != -1) a2 = m.arg2; if (m.arg3 != -1) a3 = m.arg3; }
					}
					if (!does || c.opcode == kTotalInit || !on.insert(std::make_pair(ids[k], (int)r)).second) continue;
					const int st = c.status, op = c.opcode, from = c.senderId;
					if (clickOp(op) && !s->_isActive) {		// nobody could click on it yet
						if (depth > 0) by += reach(ids, ids[k], st, depth - 1, on);
						if (away()) return by;
						s = q()->findObject(ids[k]);
						if (!s->_isActive) continue;
					}
					if (st != -1 && s->_status != st) {
						if (depth > 0) by += reach(ids, ids[k], st, depth - 1, on);
						if (away()) return by;
						s = q()->findObject(ids[k]);
						if (s->_status != st) continue;
					}
					by += "by " + std::to_string(ids[k]) + ":" + std::to_string(op) + " ";
					for (uint j = 0; j < s->_reactions[r].messages.size(); j++) {
						const QMessage &m = s->_reactions[r].messages[j];
						QMessageObject *t = m.opcode == kCheck ? q()->findObject(m.objId) : 0;
						if (t) t->_status = m.arg1;
					}
					if (op == kEnd && !s->_isShown) { s->show(true); by += "(shown) "; }	// else it cannot have ended
					q()->addMessage(ids[k], op, a1, a2, a3, 0, from > 0 ? q()->findObject(from) : 0);
					sleep(60);
					if (!settle()) {	// it may need the dialogue that it is a part of
						printf("SETUP|%d|%d|%s|%s ends in: %s\n", _part, _room, _what.c_str(), by.c_str(), _stuck.c_str());
						return by;
					}
					if (away()) return by;
				}
			}
		}
		return by;
	}

	// the message that a click would have sent
	void sendIt(QMessageObject *o, int op, int sender, const std::string &how) {
		_task++; _taskPhrases = 0; _tasks++; _sent++;
		_what = how + "sent " + std::to_string(op) + " to " + std::to_string(o->_id) + " " + name(o);
		q()->addMessage(o->_id, op, 0, 0, 0, 0, sender > 0 ? q()->findObject(sender) : o);
		sleep(60);
		if (!settle()) issue("stuck", _stuck + ", last said: " + _last);
	}

	void run() {
		_part = g_vm->getPart();
		_what = "base";
		if (!load(1)) { issue("stuck", "the saved game: " + _stuck); return; }
		_part = g_vm->getPart();
		_what = "enter";
		q()->addMessage(_room, kGoTo);
		sleep(400);
		bool ok = settle();
		if (!ok) issue("stuck", _stuck + ", last said: " + _last);
		if (video() || g_vm->getPart() != _part || mi()->_roomId != _room) {
			printf("AWAY|%d|%d|its script went to part %d room %d\n", _part, _room, g_vm->getPart(), video() ? -1 : mi()->_roomId);
			return;
		}
		if (!ok) { q()->getStar()->_isActive = true; q()->getCursor()->show(true); mi()->_dialog.fixCursor(); sleep(100); }
		sleep(500);
		char n[48]; snprintf(n, sizeof n, "room_%d_%d", _part, _room); _out.shot(n);
		printf("ROOM|%d|%d|%s\n", _part, _room, name(q()->findObject(_room)).c_str());
		if (!g_vm->canSaveGameStateCurrently() || g_vm->saveGameState(2, "room").getCode() != Common::kNoError) { issue("save", "cannot be saved"); return; }


		/* 1: as one plays, one thing after another */
		std::set<std::pair<int, int> > did;
		for (int i = 0; i < 250; i++) {
			std::map<int, Spot> spots = scan();
			bool any = false;
			for (std::map<int, Spot>::iterator it = spots.begin(); it != spots.end() && !any; ++it) {
				QMessageObject *o = q()->findObject(it->first);
				if (!o || o->_id >= 4096) continue;
				for (int a = 0; a < kActs && !any; a++) {
					if (a == 5 && !q()->getChapay()->_isShown) continue;
					if (!did.insert(std::make_pair(it->first, a)).second) continue;
					any = true;
					_seen.insert(it->first);
					if (!act(o, it->second, a, "")) { if (!load(2)) { issue("stuck", "after loading: " + _stuck); return; } }
				}
			}
			if (!any) break;
		}

		/* 2: the reactions that this did not come to */
		load(2);
		std::vector<int> ids;
		const BGInfo *info = mi()->findBGInfo(_room);
		for (uint i = 0; info && i < info->attachedObjIds.size(); i++) ids.push_back(info->attachedObjIds[i]);
		ids.push_back(q()->getPetka()->_id); ids.push_back(q()->getChapay()->_id);
		const int vich = q()->getChapay()->_id;
		for (size_t k = 0; k < ids.size(); k++) {
			QMessageObject *o = q()->findObject(ids[k]);
			if (!o) continue;
			const uint count = o->_reactions.size();
			for (uint r = 0; r < count; r++) {
				if (g_vm->getPart() != _part) load(2);
				o = q()->findObject(ids[k]);
				const int op = o->_reactions[r].opcode, status = o->_reactions[r].status, sender = o->_reactions[r].senderId;
				if (!clickOp(op) || _ran.count(std::make_pair(ids[k], r))) continue;
				load(2);
				o = q()->findObject(ids[k]);
				std::string how = "forced ";
				if (!everShown(o)) { if (_dead.insert(ids[k]).second) printf("DEAD|%d|%d|%d %s|no script shows it\n", _part, _room, ids[k], name(o).c_str()); continue; }
				if ((status != -1 && o->_status != status) || !o->_isActive) {
					std::set<std::pair<int, int> > on;
					_what = how + "for " + std::to_string(o->_id) + " " + name(o);
					const std::string by = reach(ids, o->_id, status, 3, on);
					if (away()) { load(2); o = q()->findObject(ids[k]); }
					else how += by;
				}
				if (status != -1 && o->_status != status) { o->_status = status; how += "status " + std::to_string(status) + " "; }
				std::map<int, Spot> spots = scan();
				if (!spots.count(o->_id)) {
					how += "shown ";
					o->_isActive = true; o->show(true); o->_z = 990; sleep(60);
					spots = scan();
				}
				if (!spots.count(o->_id)) { sendIt(o, op, sender, how); continue; }
				if (op != kObjectUse) { for (int a = 0; a < 5; a++) if (opOf(a) == op) act(o, spots[o->_id], a, how); }
				else if (sender == vich) { if (!q()->getChapay()->_isShown) { q()->getChapay()->show(true); sleep(60); } act(o, spots[o->_id], 5, how); }
				else if (sender > 0) withItem(sender, o, spots[o->_id], how);
				else withItem(anyItem(), o, spots[o->_id], how);
				if (_ran.count(std::make_pair(ids[k], r))) continue;
				// another object was in front of it, or it is no longer as it was
				load(2);
				o = q()->findObject(ids[k]);
				if (status != -1) o->_status = status;
				if (!o->_isShown) { o->_isActive = true; o->show(true); }
				sendIt(o, op, sender, "forced ");
			}
			if (g_vm->getPart() != _part) load(2);
			/* 3: the items it has words for, and one it has none for */
			std::vector<int> items;
			for (uint i = 0; i < q()->_allObjects.size(); i++) {
				bool fallback = false;
				const int id = q()->_allObjects[i]->_id;
				if (id != vich && id < 4096 && g_vm->getBigDialogue()->findHandler(ids[k], ((uint)id << 16) | kObjectUse, &fallback) && !fallback) items.push_back(id);
			}
			if (_seen.count(ids[k])) items.push_back(anyItem());
			for (size_t i = 0; i < items.size(); i++) {
				load(2);
				std::map<int, Spot> spots = scan();
				o = q()->findObject(ids[k]);
				std::string how;
				if (!spots.count(ids[k])) { how = "forced shown "; o->_isActive = true; o->show(true); o->_z = 990; sleep(60); spots = scan(); }
				if (spots.count(ids[k])) withItem(items[i], o, spots[ids[k]], how);
			}
		}
		int all = 0, ran = 0;
		load(2);
		for (size_t k = 0; k < ids.size(); k++) {
			QMessageObject *o = q()->findObject(ids[k]);
			for (uint r = 0; o && r < o->_reactions.size(); r++) {
				if (!clickOp(o->_reactions[r].opcode) || _dead.count(ids[k])) continue;
				all++;
				if (_ran.count(std::make_pair(ids[k], r))) ran++;
				else printf("NOTRUN|%d|%d|%d %s|op %d status %d from %d\n", _part, _room, ids[k], name(o).c_str(), o->_reactions[r].opcode, o->_reactions[r].status, o->_reactions[r].senderId);
			}
		}
		printf("DONE|%d|%d|%s|objects %d|clicks %d|reactions %d of %d|phrases %d|menus %d|loads %d|frames %d|old %d|res %zu|heap %zu|other %d|items forced %d, sent %d, dead %d\n", _part, _room, name(q()->findObject(_room)).c_str(),
			(int)_seen.size(), _tasks, ran, all, _phrases, _menus, _loads, _frames, _badFrames, _res >> 10, _heap >> 10, _elsewhere, _itemsForced, _sent, (int)_dead.size());
	}
	// something that can be carried: the first with a cursor
	int anyItem() {
		for (uint i = 2; i < q()->_allObjects.size(); i++) {
			QMessageObject *o = q()->_allObjects[i];
			for (uint r = 0; r < o->_reactions.size(); r++)
				for (uint j = 0; j < o->_reactions[r].messages.size(); j++)
					if (o->_reactions[r].messages[j].opcode == kCursor && o->_reactions[r].messages[j].objId == o->_id && o->_reactions[r].messages[j].arg1 != 0xffff) return o->_id;
		}
		return -1;
	}

	std::set<int> _dead;	// objects that no script shows
	int _sent = 0;
	Out &_out;
	int _room, _part = 0;
	uint32 _wake = 0; bool _has = false; Common::Event _event;
	int _mx = 320, _my = 240;
	uint32 _progress = 0, _phraseAt = 0;
	int _task = 0, _tasks = 0, _shotTask = -1, _taskPhrases = 0, _phrases = 0, _menus = 0, _loads = 0, _elsewhere = 0, _itemsForced = 0;
	int _frames = 0, _bad = 0, _badFrames = 0;
	size_t _heap = 0, _res = 0;
	std::string _what, _stuck, _last;
	std::set<std::string> _said, _issues, _missing;
	std::set<std::pair<int, uint> > _ran; std::set<std::pair<int, int> > _doing; std::set<int> _seen;
	std::map<std::string, int> _shots;
};
