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

#ifndef PETKA_PETKA_H
#define PETKA_PETKA_H

#include "common/ptr.h"
#include "common/random.h"
#include "common/savefile.h"
#include "common/stream.h"

#include "engines/engine.h"
#include "engines/savestate.h"

/*
 *  This is the namespace of the Petka engine: Red Comrades Save the Galaxy.
 *
 *  FRANK Quest: from ScummVM 2.5.1 (GPLv2+). It plays the data that
 *  tools/petka makes of the game's CDs, 8 bits per pixel; the demo and the
 *  second game are not supported.
 */

struct ADGameDescription;

namespace Graphics {
struct Surface;
}

namespace Video {
class VideoDecoder;
}

namespace Petka {

class BigDialogue;
class FileMgr;
class SoundMgr;
class QManager;
class QSystem;
class VideoSystem;

enum {
	kPetkaDebugGeneral = 1 << 0,
	kPetkaDebugResources = 1 << 1,
	kPetkaDebugMessagingSystem = 1 << 2,
	kPetkaDebugDialogs = 1 << 3
};

class PetkaEngine : public Engine {
public:
	PetkaEngine(OSystem *syst, const ADGameDescription *desc);
	~PetkaEngine();

	bool isDemo() const { return false; }
	bool isPetka2() const { return false; }

	void loadPart(byte part);
	void loadPartAtNextFrame(byte part);

	byte getPart() const { return _part; }
	int getSaveSlot() const { return _saveSlot; }

	void loadChapter(byte chapter);

	Common::Error run();
	bool hasFeature(EngineFeature f) const;

	Common::SeekableReadStream *openFile(const Common::String &name, bool addCurrentPath);
	// with a file handle of its own, for the mixer
	Common::SeekableReadStream *openOwnFile(const Common::String &name);

	void playVideo(Common::SeekableReadStream *stream);
	QSystem *getQSystem() const { return _qsystem.get(); }
	BigDialogue *getBigDialogue() const { return _dialogMan.get(); }
	SoundMgr *soundMgr() const { return _soundMgr.get(); }
	QManager *resMgr() const { return _resMgr.get(); }
	VideoSystem *videoSystem() const { return _vsys.get(); }

	Common::RandomSource &getRnd() { return _rnd; }
	const Common::String &getSpeechPath() const { return _speechPath; }

	Common::Error loadGameState(int slot);
	bool canLoadGameStateCurrently();
	Common::Error saveGameState(int slot, const Common::String &desc);
	bool canSaveGameStateCurrently();

	// the picture the next save gets
	void takeThumbnail();
	Common::Error writeSave(int slot, const Common::String &desc);
	bool querySave(int slot, SaveStateDescriptor &desc);

protected:
	void pauseEngineIntern(bool pause);

private:
	void loadStores();
	void openChapter(byte chapter);
	void freeThumbnail();

	const ADGameDescription *const _desc;
	Common::ScopedPtr<FileMgr> _fileMgr;
	Common::ScopedPtr<VideoSystem> _vsys;
	Common::ScopedPtr<SoundMgr> _soundMgr;
	Common::ScopedPtr<QManager> _resMgr;
	Common::ScopedPtr<BigDialogue> _dialogMan;
	Common::ScopedPtr<QSystem> _qsystem;
	Video::VideoDecoder *_videoDec;
	Graphics::Surface *_thumbnail;

	Common::RandomSource _rnd;

	Common::String _currentPath;
	Common::String _speechPath;
	Common::String _chapterStoreName;

	uint8 _part;
	uint8 _nextPart;
	uint8 _chapter;
	bool _shouldChangePart;
	int _saveSlot;
};

extern PetkaEngine *g_vm;

bool readSaveHeader(Common::InSaveFile &in, SaveStateDescriptor &desc, bool skipThumbnail = true, uint32 *msecs = nullptr);
Common::String generateSaveName(int slot, const char *gameId);

} // End of namespace Petka

#endif
