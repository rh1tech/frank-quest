/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 */

#include "common/stream.h"
#include "common/system.h"
#include "common/events.h"

#include "petka/big_dialogue.h"
#include "petka/ini.h"
#include "petka/flc.h"
#include "petka/sound.h"
#include "petka/petka.h"
#include "petka/video.h"
#include "petka/q_system.h"
#include "petka/q_manager.h"
#include "petka/objects/object_star.h"
#include "petka/objects/object_cursor.h"
#include "petka/interfaces/main.h"
#include "petka/objects/heroes.h"
#include "petka/objects/object_case.h"

#ifdef PETKA_CHECK
#include "tools/petka/host/hooks.h"
#endif

namespace Petka {

QReaction *createReaction(QMessage *messages, QMessage *end) {
	QReaction *reaction = new QReaction();
	while (messages != end) {
		reaction->messages.push_back(*messages++);
	}
	return reaction;
}

QVisibleObject::QVisibleObject()
	: _resourceId(-1), _z(240) {}

QMessageObject::QMessageObject() {
	_id = -1;
	_status = 0;
	_x = _y = 0;
	_walkX = _walkY = -1;
	_frame = 1;
	_sound = nullptr;
	_reactionId = -1;
	_shown = false;
	_time = 0;
	_dialogColor = -1;
	_animate = true;
	_isShown = true;
	_isActive = true;
	_updateZ = false;
	_holdMessages = false;
	_loopedSound = false;
	_startSound = false;
	_reaction = nullptr;
}

QMessageObject::~QMessageObject() {
	delete _reaction;
}

void QMessageObject::processMessage(const QMessage &msg) {
	bool reacted = false;
#ifdef PETKA_TRACE	// tools/petka/host
	if (msg.opcode != kInitBG && msg.opcode != kLeaveBG && msg.opcode != kTotalInit && msg.opcode != kHalf)
		printf("%u msg %d op %d (%d %d %d) from %d, status %d\n", g_system->getMillis(), _id, msg.opcode, msg.arg1, msg.arg2, msg.arg3, msg.sender ? msg.sender->_id : -1, _status);
#endif
	int opcode = (msg.opcode == kObjectUse && msg.sender) ? (msg.sender->_id << 16) | kObjectUse : msg.opcode;
	for (uint i = 0; i < _reactions.size(); ++i) {
		QReaction *r = &_reactions[i];
		if (r->opcode != msg.opcode ||
			(r->status != -1 && r->status != _status) ||
			(r->senderId != -1 && (!msg.sender || r->senderId != msg.sender->_id))) {
			continue;
		}
		bool fallback;
		if (g_vm->getBigDialogue()->findHandler(_id, opcode, &fallback) && !fallback) {
			g_vm->getBigDialogue()->setHandler(_id, opcode);
			g_vm->getQSystem()->_mainInterface->_dialog.setSender(this);
		}
#ifdef PETKA_CHECK
		hostReaction(_id, msg.opcode, i);
#endif
		processReaction(r, &msg);
		reacted = true;
	}

	if (reacted || !g_vm->getBigDialogue()->findHandler(_id, opcode, nullptr)) {
		switch (msg.opcode) {
		case kAddInv:
			g_vm->getQSystem()->getCase()->addItem(msg.objId);
			break;
		case kDelInv:
			g_vm->getQSystem()->getCase()->removeItem(msg.objId);
			break;
		case kSetInv:
			g_vm->getQSystem()->getCase()->transformItem(msg.sender->_id, msg.objId);
			break;
		case kAvi: {
			Common::String videoName = g_vm->resMgr()->findResourceName((uint16) msg.arg1);
			g_vm->playVideo(g_vm->openFile(videoName, false));
			break;
		}
		case kContinue:
			g_vm->getQSystem()->_mainInterface->_dialog.endUserMsg();
			break;
		case kCursor:
			g_vm->getQSystem()->getCursor()->setInvItem(this, msg.arg1);
			g_vm->videoSystem()->makeAllDirty();
			break;
		case kDialog:
			g_vm->getQSystem()->_mainInterface->_dialog.start(msg.arg1, this);
			break;
		case kSetPos:
			setPos(Common::Point(msg.arg1, msg.arg2), false);
			break;
		case kSet:
		case kPlay:
			play(msg.arg1, msg.arg2);
			break;
		case kAnimate:
			_animate = msg.arg1;
			break;
		case kEnd:
			if (_reaction && _reactionId == msg.arg1) {
				QReaction *reaction = _reaction;
				_reaction = nullptr;
				processReaction(reaction);
			}
			break;
		case kStatus:
			_status = (int8) msg.arg1;
			break;
		case kOn:
			_isActive = true;
			show(true);
			break;
		case kOff:
			_isActive = false;
			show(false);
			break;
		case kStop:
			g_vm->getQSystem()->getCursor()->show(msg.arg1);
			g_vm->getQSystem()->getStar()->_isActive = msg.arg1;
			break;
		case kShow:
			show(msg.arg1);
			break;
		case kShake:
			g_vm->videoSystem()->setShake(msg.arg1);
			break;
		case kSystem:
			switch (msg.arg1){
			case 0:
				g_vm->getQSystem()->getStar()->_isActive = false;
				break;
			case 1:
				g_vm->getQSystem()->getStar()->_isActive = true;
				break;
			case 242:
				Engine::quitGame();
				break;
			default:
				break;
			}
			break;
		case kHide:
			show(false);
			break;
		case kZBuffer:
			_updateZ = msg.arg1;
			_z = (msg.arg2 != -1) ? msg.arg2 : _z;
			break;
		case kActive:
			_isActive = msg.arg1;
			break;
		case kPassive:
			_isActive = false;
			break;
		case kJump: {
			Common::Point p;
			p.x = (msg.arg1 == 0xffff ? _walkX : msg.arg1);
			p.y = (msg.arg2 == -1 ? _walkY : msg.arg2);
			g_vm->getQSystem()->getPetka()->setPos(p, false);
			break;
		}
		case kJumpVich: {
			Common::Point p;
			p.x = (msg.arg1 == 0xffff ? _walkX : msg.arg1);
			p.y = (msg.arg2 == -1 ? _walkY : msg.arg2);
			g_vm->getQSystem()->getChapay()->setPos(p, false);
			break;
		}
		case kWalk:
			if (!reacted) {
				if (_walkX == -1) {
					g_vm->getQSystem()->getPetka()->walk(msg.arg1, msg.arg2);

				} else {
					g_vm->getQSystem()->getPetka()->walk(_walkX, _walkY);
				}
			}
			break;
		case kWalkTo: {
			int destX = msg.arg1;
			int destY = msg.arg2;
			if (destX == -1 || destY  == -1) {
				destX = _walkX;
				destY = _walkY;
			}
			if (destX != -1) {
				g_vm->getQSystem()->getPetka()->walk(destX, destY);
				QReaction *r = g_vm->getQSystem()->getPetka()->_heroReaction;
				if (r) {
					for (uint i = 0; i < r->messages.size(); ++i) {
						if (r->messages[i].opcode == kGoTo) {
							g_vm->getQSystem()->getChapay()->walk(destX, destY);
							break;
						}
					}
				}
			}
			break;
		}
		case kWalkVich: {
			int destX = msg.arg1;
			int destY = msg.arg2;
			if (destX == -1 || destY  == -1) {
				destX = _walkX;
				destY = _walkY;
			}
			if (destX != -1)
				g_vm->getQSystem()->getChapay()->walk(destX, destY);
			break;
		}
		case kDescription: {
			Common::ScopedPtr<Common::SeekableReadStream> invStream(g_vm->openFile("invntr.txt", true));
			if (invStream) {
				Common::String desc;
				IniFile invIni;

				invIni.loadFromStream(*invStream);
				invIni.getKey(_name, "ALL", desc);

				g_vm->getQSystem()->_mainInterface->setTextDescription(desc, msg.arg1);
			}
			break;
		}
		case kPart:
			g_vm->loadPartAtNextFrame(msg.arg1);
			break;
		case kChapter:
			g_vm->loadChapter(msg.arg1);
			break;
		case kToMap:
			g_vm->getQSystem()->toggleMapInterface();
			break;
		default:
			break;
		}
	} else {
		for (uint i = 0; i < _reactions.size(); ++i) {
			QReaction &r = _reactions[i];
			if (r.opcode != msg.opcode ||
				(r.status != -1 && r.status != _status) ||
				(r.senderId != -1 && (!msg.sender || r.senderId != msg.sender->_id))) {
				continue;
			}
#ifdef PETKA_CHECK
			hostReaction(_id, msg.opcode, i);
#endif
			g_vm->getQSystem()->_mainInterface->_dialog.setReaction(createReaction(r.messages.begin(), r.messages.end()));
		}
		g_vm->getBigDialogue()->setHandler(_id, opcode);
		g_vm->getQSystem()->_mainInterface->_dialog.start(msg.arg1, this);
	}

}

void QMessageObject::show(bool v) {
	_isShown = v;
}

void QMessageObject::setReaction(int16 id, QReaction *reaction) {
	delete _reaction;
	_reaction = reaction;
	_reactionId = id;
}

void QMessageObject::processReaction(QReaction *r, const QMessage *msg) {
	bool deleteReaction = (msg == nullptr);
	for (uint j = 0; j < r->messages.size(); ++j) {
		QMessage &rMsg = r->messages[j];
		if (rMsg.opcode == kCheck) {
			QMessageObject *obj = g_vm->getQSystem()->findObject(rMsg.objId);
			if (obj && obj->_status != rMsg.arg1)
				break;
		}
		if (msg && rMsg.opcode == kIf &&
			((rMsg.arg1 != 0xffff && rMsg.arg1 != msg->arg1) ||
			 (rMsg.arg2 != -1 && rMsg.arg2 != msg->arg2) ||
			 (rMsg.arg3 != -1 && rMsg.arg3 != msg->arg3))) {
			break;
		}
		if (msg && rMsg.opcode == kRandom && rMsg.arg2 != -1) {
			rMsg.arg1 = (int16) g_vm->getRnd().getRandomNumber((uint) (rMsg.arg2 - 1));
		}
		g_vm->getQSystem()->addMessage(rMsg.objId, rMsg.opcode, rMsg.arg1, rMsg.arg2, rMsg.arg3, rMsg.unk, this);
		bool processed = true;
		switch (rMsg.opcode) {
		case kDialog: {
			g_vm->getQSystem()->_mainInterface->_dialog.setReaction(createReaction(r->messages.begin() + j + 1, r->messages.end()));
			break;
		}
		case kPlay: {
			QMessageObject *obj = g_vm->getQSystem()->findObject(rMsg.objId);
			if (obj)
				obj->setReaction(rMsg.arg1, createReaction(r->messages.begin() + j + 1, r->messages.end()));
			break;
		}
		case kWalk:
		case kWalkTo:
			g_vm->getQSystem()->getPetka()->setReactionAfterWalk(j, r, this, deleteReaction);
			return;
		case kWalkVich:
			g_vm->getQSystem()->getChapay()->setReactionAfterWalk(j, r, this, deleteReaction);
			return;
		default:
			processed = false;
			break;
		}
		if (processed)
			break;
	}
	if (deleteReaction)
		delete r;
}

void QMessageObject::play(int id, int type) {
	if (g_vm->getQSystem()->_totalInit) {
		_resourceId = id;
		_loopedSound = (type == 5);
		return;
	}

	if (_loopedSound || g_vm->isDemo()) {
		removeSound();
	}

	FlicDecoder *flc = g_vm->resMgr()->loadedFlic(_resourceId);
	if (flc) {
		g_vm->videoSystem()->addDirtyRect(Common::Point(_x, _y), *flc);
	}

	_resourceId = id;

	loadSound();

	g_vm->resMgr()->rewindFlic(id);
	_shown = false;
	_time = 0;
	_loopedSound = (type == 5);
}

void QMessageObject::loadSound() {
	Common::String name = g_vm->resMgr()->findSoundName(_resourceId);
	_sound = g_vm->soundMgr()->addSound(name, Audio::Mixer::kSFXSoundType);
	_startSound = false;
}

void QMessageObject::removeSound() {
	Common::String name = g_vm->resMgr()->findSoundName(_resourceId);
	g_vm->soundMgr()->removeSound(name);
	_sound = nullptr;
}

static Common::String readString(Common::ReadStream &readStream) {
	uint32 stringSize = readStream.readUint32LE();
	byte *data = (byte *)malloc(stringSize + 1);
	readStream.read(data, stringSize);
	data[stringSize] = '\0';
	Common::String str((char *)data);
	free(data);
	return str;
}

void QMessageObject::readScriptData(Common::SeekableReadStream &stream) {
	_id = stream.readUint16LE();
	_name = readString(stream);
	_reactions.resize(stream.readUint32LE());

	for (uint i = 0; i < _reactions.size(); ++i) {
		QReaction *reaction = &_reactions[i];
		reaction->opcode = stream.readUint16LE();
		reaction->status = stream.readByte();
		reaction->senderId = stream.readUint16LE();
		reaction->messages.resize(stream.readUint32LE());
		for (uint j = 0; j < reaction->messages.size(); ++j) {
			QMessage *msg = &reaction->messages[j];
			msg->objId = stream.readUint16LE();
			msg->opcode = stream.readUint16LE();
			msg->arg1 = stream.readUint16LE();
			msg->arg2 = stream.readUint16LE();
			msg->arg3 = stream.readUint16LE();
		}
	}
}

void QMessageObject::readInisData(IniFile &names, IniFile &cast, IniFile *bgs) {
	names.getKey(_name, "all", _nameOnScreen);
	Common::String rgbString;
	if (cast.getKey(_name, "all", rgbString)) {
		int r = 0, g = 0, b = 0;
		sscanf(rgbString.c_str(), "%d %d %d", &r, &g, &b);
		_dialogColor = makeColor((byte)r, (byte)g, (byte)b);
	}
}

QObject::QObject() {
	_animate = true;
	_updateZ = true;
	_frame = 1;
	_sound = nullptr;
	_x = 0;
	_y = 0;
	_walkX = -1;
	_walkY = -1;
}

bool QObject::isInPoint(Common::Point p) {
	if (!_isActive)
		return false;

	FlicDecoder *flc = g_vm->resMgr()->getFlic(_resourceId);
	if (!flc || !flc->getBounds().contains(p.x - _x, p.y - _y))
		return false;

	return flc->getPixel(p.x - _x, p.y - _y) != 0;
}

void QObject::draw() {
	if (!_isShown || _resourceId == -1) {
		return;
	}
	FlicDecoder *flc = g_vm->resMgr()->getFlic(_resourceId);
	if (!flc) {
		return;
	}
	if (_animate && _startSound) {
		if (_sound) {
			_sound->play(_loopedSound);
			if (_loopedSound) {
				_sound = nullptr;
			}
		}
		_startSound = false;
	}

	const Common::Rect bounds(flc->getBounds());
	g_vm->videoSystem()->draw(*flc, Common::Point(_x - g_vm->getQSystem()->_xOffset, _y), &bounds);
}

void QObject::updateZ() {
	if (!_animate || !_isShown || !_updateZ)
		return;
	FlicDecoder *flc = g_vm->resMgr()->getFlic(_resourceId);
	if (flc) {
		_z = 1;
		const Common::Array<Common::Rect> &rects = flc->getMskRects();
		for (uint i = 0; i < rects.size(); ++i) {
			if (_y + rects[i].bottom > _z)
				_z = _y + rects[i].bottom;
		}

	}
}

void QObject::show(bool v) {
	markPlace();
	QMessageObject::show(v);
	_shown = false;
}

void QObject::markShown() {
	if (!_isShown || _shown)
		return;
	// set or shown since: it was not in memory then, to mark its place
	_shown = true;
	if (g_vm->resMgr()->getFlic(_resourceId))
		markPlace();
}

void QObject::markPlace() {
	FlicDecoder *flc = g_vm->resMgr()->loadedFlic(_resourceId);
	if (flc)
		g_vm->videoSystem()->addDirtyRect(Common::Point(_x, _y), *flc);
}

void QObject::update(int time) {
	if (!_animate || !_isShown)
		return;
	_time += time;
	FlicDecoder *flc = g_vm->resMgr()->getFlic(_resourceId);
	if (flc && flc->getFrameCount() != 1) {
		if (_sound) {
			Common::Rect bounds = flc->getBounds();
			_sound->setBalance(bounds.left + bounds.width() / 2 - g_vm->getQSystem()->_xOffset, 640);
		}

		while (_time >= (int32)flc->getDelay()) {
			if (_sound && flc->getCurFrame() == 0) {
				_startSound = true;
			}
			flc->setFrame(-1);
			g_vm->videoSystem()->addDirtyChange(Common::Point(_x, _y), *flc);
			if (flc->getCurFrame() == (int32)flc->getFrameCount() - 1) {
				g_vm->getQSystem()->addMessage(_id, kEnd, _resourceId, 0, 0, 0, 0);
			}
			if (flc->getCurFrame() + 1 == (int32)flc->getFrameCount() / 2) {
				g_vm->getQSystem()->addMessage(_id, kHalf, _resourceId, 0, 0, 0, 0);
			}
			_time -= flc->getDelay();
		}
	}
}

void QObject::setPos(Common::Point p, bool) {
	FlicDecoder *flc = g_vm->resMgr()->loadedFlic(_resourceId);
	if (flc) {
		g_vm->videoSystem()->addDirtyMskRects(Common::Point(_x, _y), *flc);
		g_vm->videoSystem()->addDirtyMskRects(p, *flc);
	}
	if (g_vm->resMgr()->isFlic(_resourceId)) {
		_x = p.x;
		_y = p.y;
	}
}

void QObject::onClick(Common::Point p) {
	QSystem *sys = g_vm->getQSystem();
	QObjectCursor *cursor = g_vm->getQSystem()->getCursor();

	sys->getPetka()->stopWalk();
	sys->getChapay()->stopWalk();

	switch (cursor->_actionType) {
	case kActionLook:
		g_vm->getQSystem()->addMessage(_id, kLook, 0, 0, 0, 0, this);
		break;
	case kActionWalk:
		g_vm->getQSystem()->addMessage(_id, kWalk, p.x, p.y, 0, 0, this);
		break;
	case kActionUse:
		g_vm->getQSystem()->addMessage(_id, kUse, 0, 0, 0, 0, this);
		break;
	case kActionTake:
		g_vm->getQSystem()->addMessage(_id, kTake, 0, 0, 0, 0, this);
		break;
	case kActionTalk:
		g_vm->getQSystem()->addMessage(_id, kTalk, 0, 0, 0, 0, this);
		break;
	case kActionObjUseChapayev:
		g_vm->getQSystem()->addMessage(_id, kObjectUse, p.x, p.y, 0, 0, g_vm->getQSystem()->getChapay());
		break;
	case kActionObjUse:
		g_vm->getQSystem()->addMessage(_id, kObjectUse, 0, 0, 0, 0, cursor->_invObj);
		break;
	default:
		break;
	}
}

void QObject::onMouseMove(Common::Point p) {
	g_vm->getQSystem()->_mainInterface->_objUnderCursor = this;
}

}
