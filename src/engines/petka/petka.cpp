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

#include "common/config-manager.h"
#include "common/error.h"
#include "common/events.h"
#include "common/file.h"
#include "common/system.h"

#include "engines/advancedDetector.h"
#include "engines/util.h"

#include "graphics/palette.h"
#include "graphics/surface.h"

#include "video/avi_decoder.h"

#include "petka/big_dialogue.h"
#include "petka/file_mgr.h"
#include "petka/ini.h"
#include "petka/petka.h"
#include "petka/q_manager.h"
#include "petka/q_system.h"
#include "petka/sound.h"
#include "petka/video.h"
#include "petka/interfaces/interface.h"
#include "petka/interfaces/main.h"

#if defined(PICO_ON_DEVICE) && !defined(PETKA_M33)
extern "C" {
#include "frank/platform.h"
}
#endif

namespace Petka {

void freeFlicBuffer();

PetkaEngine *g_vm;

PetkaEngine::PetkaEngine(OSystem *system, const ADGameDescription *desc)
	: Engine(system), _desc(desc), _videoDec(nullptr), _thumbnail(nullptr), _rnd("petka") {
	_part = 0xFF;
	_chapter = 0;
	_shouldChangePart = false;
	_nextPart = 0;
	_saveSlot = -1;
	g_vm = this;
}

PetkaEngine::~PetkaEngine() {
	// (what goes first uses what goes later)
	_qsystem.reset();
	_dialogMan.reset();
	_soundMgr.reset();
	_resMgr.reset();
	_vsys.reset();
	_fileMgr.reset();
	freeThumbnail();
	freeFlicBuffer();
}

#if defined(PICO_ON_DEVICE) && !defined(PETKA_M33)
// the bench: "~C petka room N~", "~C petka part N~" go there; "~C petka~": the
// passes of the main loop since the last time, the longest of them
static volatile int s_goRoom, s_goPart;
static uint32 s_passes, s_passLong, s_passSlow, s_passSum;

static void cmdPetka(const char *a) {
	if (!strncmp(a, "room ", 5))
		s_goRoom = atoi(a + 5);
	else if (!strncmp(a, "part ", 5))
		s_goPart = atoi(a + 5);
	else if (g_vm && g_vm->getQSystem())
		printf("PETKA part %d room %d: %u passes, %u ms each, the longest %u ms, over 100 ms: %u\n", g_vm->getPart(),
			g_vm->getQSystem()->_mainInterface->_roomId, (unsigned)s_passes, (unsigned)(s_passSum / MAX<uint32>(s_passes, 1)),
			(unsigned)s_passLong, (unsigned)s_passSlow);
	s_passes = s_passLong = s_passSlow = s_passSum = 0;
}

static void bench(PetkaEngine &vm, uint32 &t) {
	const uint32 now = g_system->getMillis(), ms = now - t;
	t = now;
	++s_passes;
	s_passSum += ms;
	s_passSlow += ms > 100;
	if (ms > s_passLong)
		s_passLong = ms;
	if (s_goPart) {
		vm.loadPartAtNextFrame(s_goPart);
		s_goPart = 0;
	} else if (s_goRoom) {
		if (vm.getQSystem()->findObject(s_goRoom))
			vm.getQSystem()->addMessage(s_goRoom, kGoTo);
		s_goRoom = 0;
	}
}
#endif

Common::Error PetkaEngine::run() {
	initGraphics(kScreenW, kScreenH, true);

	ConfMan.registerDefault("petka_speed", 0);
	ConfMan.registerDefault("subtitles", true);
	syncSoundSettings();

	const int slot = ConfMan.hasKey("save_slot") ? ConfMan.getInt("save_slot") : -1;
	if (slot < 0) {
		const char *const videos[] = {"buka.avi", "skif.avi", "adv.avi"};
		for (uint i = 0; i < ARRAYSIZE(videos) && !shouldQuit(); ++i) {
			Common::File *file = new Common::File;
			if (file->open(videos[i]))
				playVideo(file);
			else
				delete file;
		}
	}

	_fileMgr.reset(new FileMgr());
	_soundMgr.reset(new SoundMgr(*this));
	_vsys.reset(new VideoSystem(*this));
	_resMgr.reset(new QManager(*this));

	loadPart(0);
	if (_qsystem->_allObjects.empty())
		return Common::kNoGameDataFoundError;

	if (slot >= 0)
		loadGameState(slot);

#if defined(PICO_ON_DEVICE) && !defined(PETKA_M33)
	static bool added;
	if (!added)
		frank_console_add("petka", cmdPetka, "[room N|part N]: Red Comrades: go there; how long its frames take");
	added = true;
	uint32 passed = _system->getMillis();
#endif

	while (!shouldQuit()) {
#if defined(PICO_ON_DEVICE) && !defined(PETKA_M33)
		bench(*this, passed);
#endif
		_resMgr->nextFrame();

		Common::Event event;
		while (_eventMan->pollEvent(event)) {
			switch (event.type) {
			case Common::EVENT_QUIT:
			case Common::EVENT_RTL:
				return Common::kNoError;
			default:
				_qsystem->onEvent(event);
				break;
			}
		}
		_qsystem->update();

		if (_shouldChangePart) {
			const int save = _saveSlot;
			loadPart(_nextPart);		// (_saveSlot set: the first room is not loaded)
			_shouldChangePart = false;
			if (save != -1)
				loadGameState(save);
			_saveSlot = -1;
			_vsys->makeAllDirty();
		}

		_vsys->update();
		_system->delayMillis(10);
	}
	return Common::kNoError;
}

Common::SeekableReadStream *PetkaEngine::openFile(const Common::String &name, bool addCurrentPath) {
	if (name.empty())
		return nullptr;
	return _fileMgr->getFileStream(addCurrentPath ? _currentPath + name : name);
}

Common::SeekableReadStream *PetkaEngine::openOwnFile(const Common::String &name) {
	return name.empty() ? nullptr : _fileMgr->getFileStream(name, true);
}

void PetkaEngine::loadStores() {
	_fileMgr->closeAll();
	_chapterStoreName.clear();

	if (!_fileMgr->openStore("main.pk"))
		warning("PetkaEngine: no main.pk");

	Common::ScopedPtr<Common::SeekableReadStream> stream(_fileMgr->getFileStream("PARTS.INI"));
	if (!stream) {
		warning("PetkaEngine: no PARTS.INI");
		return;
	}
	IniFile parts;
	parts.loadFromStream(*stream);

	const Common::String section = Common::String::format("Part %d", _part);
	parts.getKey("CurrentPath", section, _currentPath);
	parts.getKey("PathSpeech", section, _speechPath);

	if (_part && !_fileMgr->openStore(Common::String::format("part%d.pk", _part)))
		warning("PetkaEngine: no part%d.pk", _part);
	openChapter(_chapter);
}

void PetkaEngine::openChapter(byte chapter) {
	// only the second part has them
	const Common::String name = Common::String::format("chap%d%d.pk", _part, chapter);
	if (Common::File::exists(name) && _fileMgr->openStore(name))
		_chapterStoreName = name;
}

void PetkaEngine::playVideo(Common::SeekableReadStream *stream) {
	if (!stream)
		return;
	Video::VideoDecoder *dec = new Video::AVIDecoder;
	if (!dec->loadStream(stream)) {
		delete dec;
		return;
	}

	_mixer->pauseAll(true);
	_videoDec = dec;
	dec->start();

	bool stop = false;
	while (!stop && !dec->endOfVideo() && !shouldQuit()) {
		Common::Event event;
		while (_eventMan->pollEvent(event)) {
			switch (event.type) {
			case Common::EVENT_RTL:
			case Common::EVENT_QUIT:
			case Common::EVENT_LBUTTONDOWN:
			case Common::EVENT_RBUTTONDOWN:
			case Common::EVENT_KEYDOWN:
				stop = true;
				break;
			default:
				break;
			}
		}

		if (!stop && dec->needsUpdate()) {
			const Graphics::Surface *frame = dec->decodeNextFrame();
			if (dec->hasDirtyPalette())
				_system->getPaletteManager()->setPalette(dec->getPalette(), 0, 256);
			if (frame && frame->getFormat().bytesPerPixel == 1)
				_system->copyRectToScreen(frame->getPixels(), frame->getPitch(), 0, 0,
					MIN<int>(frame->getWidth(), kScreenW), MIN<int>(frame->getHeight(), kScreenH));
			_system->updateScreen();
		}
		_system->delayMillis(5);
	}

	_videoDec = nullptr;
	delete dec;
	_mixer->pauseAll(false);
	if (_vsys)
		_vsys->screenLost();
}

void PetkaEngine::loadPart(byte part) {
	_part = part;

	// (the objects point to the sounds, the resources stay for them)
	_qsystem.reset();
	_soundMgr->removeAll();
	loadStores();

	_resMgr.reset(new QManager(*this));
	_resMgr->init();
	_dialogMan.reset(new BigDialogue(*this));
	_qsystem.reset(new QSystem(*this));
	_qsystem->init();
	_vsys->makeAllDirty();
}

void PetkaEngine::loadPartAtNextFrame(byte part) {
	_shouldChangePart = true;
	_nextPart = part;
	_chapter = 1;
	_saveSlot = -1;
}

void PetkaEngine::loadChapter(byte chapter) {
	if (!_chapterStoreName.empty())
		_fileMgr->closeStore(_chapterStoreName);
	_chapterStoreName.clear();
	_chapter = chapter;
	openChapter(chapter);
	if (_chapterStoreName.empty())
		return;

	Common::ScopedPtr<Common::SeekableReadStream> namesStream(openFile("Names.ini", true));
	Common::ScopedPtr<Common::SeekableReadStream> castStream(openFile("Cast.ini", true));

	IniFile namesIni;
	IniFile castIni;
	if (namesStream)
		namesIni.loadFromStream(*namesStream);
	if (castStream)
		castIni.loadFromStream(*castStream);

	for (uint i = 0; i < _qsystem->_allObjects.size(); ++i)
		_qsystem->_allObjects[i]->readInisData(namesIni, castIni, nullptr);
}

bool PetkaEngine::hasFeature(EngineFeature f) const {
	return
		f == kSupportsRTL ||
		f == kSupportsLoadingDuringRuntime ||
		f == kSupportsSavingDuringRuntime;
}

void PetkaEngine::pauseEngineIntern(bool pause) {
	if (!pause && _vsys)
		_vsys->updateTime();
	if (_videoDec)
		_videoDec->pauseVideo(pause);
	Engine::pauseEngineIntern(pause);
}

} // End of namespace Petka
