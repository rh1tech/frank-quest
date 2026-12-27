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
#include "common/savefile.h"
#include "common/system.h"

#include "engines/savestate.h"

#include "graphics/surface.h"
#include "graphics/thumbnail.h"

#include "petka/petka.h"
#include "petka/q_system.h"
#include "petka/video.h"
#include "petka/interfaces/main.h"
#include "petka/interfaces/panel.h"
#include "petka/interfaces/save_load.h"
#include "petka/interfaces/startup.h"
#include "petka/objects/object_star.h"

namespace Petka {

Common::Error PetkaEngine::loadGameState(int slot) {
	if (_videoDec)		// inside a message: what sent it would be gone
		return Common::kUnknownError;
	Common::ScopedPtr<Common::SeekableReadStream> in(_saveFileMan->openForLoading(generateSaveName(slot, _targetName.c_str())));
	if (!in)
		return Common::kNoGameDataFoundError;

	SaveStateDescriptor desc;
	uint32 playTime = 0;
	if (!readSaveHeader(*in, desc, true, &playTime))
		return Common::kUnknownError;

	setTotalPlayTime(playTime);

	_nextPart = in->readUint32LE();
	_chapter = in->readUint32LE();
	if (_nextPart == _part) {
		loadChapter(_chapter);
		_qsystem->load(in.get());
	} else {
		_shouldChangePart = true;
		_saveSlot = slot;
	}

	return Common::kNoError;
}

void PetkaEngine::freeThumbnail() {
	if (_thumbnail) {
		delete _thumbnail;
		_thumbnail = nullptr;
	}
}

void PetkaEngine::takeThumbnail() {
	freeThumbnail();
	_thumbnail = _vsys->makeThumbnail(160, 120);
}

Common::Error PetkaEngine::saveGameState(int slot, const Common::String &desc) {
	if (!canSaveGameStateCurrently())
		return Common::kUnknownError;
	// from the panel or the list of saves: they took it before they opened
	if (_qsystem->_currInterface == _qsystem->_mainInterface.get())
		takeThumbnail();
	return writeSave(slot, desc);
}

Common::Error PetkaEngine::writeSave(int slot, const Common::String &fullDesc) {
	if (!_thumbnail)
		takeThumbnail();

	Common::ScopedPtr<Common::OutSaveFile> out(_saveFileMan->openForSaving(generateSaveName(slot, _targetName.c_str())));
	if (!out)
		return Common::kWritingFailed;

	const Common::String desc(fullDesc.c_str(), MIN<uint>(fullDesc.size(), 255));
	out->writeUint32BE(MKTAG('p', 'e', 't', 'k'));
	out->writeByte(desc.size());
	out->writeString(desc);

	TimeDate curTime;
	_system->getTimeAndDate(curTime);

	out->writeUint32LE(((curTime.tm_mday & 0xFF) << 24) | (((curTime.tm_mon + 1) & 0xFF) << 16) | ((curTime.tm_year + 1900) & 0xFFFF));
	out->writeUint16LE(((curTime.tm_hour & 0xFF) << 8) | ((curTime.tm_min) & 0xFF));

	out->writeUint32LE(getTotalPlayTime() / 1000);
	Graphics::saveThumbnail(*out, *_thumbnail);

	out->writeUint32LE(_part);
	out->writeUint32LE(_chapter);
	_qsystem->save(out.get());

	out->finalize();
	return out->err() ? Common::kWritingFailed : Common::kNoError;
}

bool PetkaEngine::canSaveGameStateCurrently() {
	if (!_qsystem || _shouldChangePart || _videoDec || !_qsystem->_room)
		return false;

	Interface *curr = _qsystem->_currInterface;
	if (curr == _qsystem->_mainInterface.get())
		return _qsystem->getStar()->_isActive && !_qsystem->_mainInterface->_dialog.isActive();

	return _qsystem->_prevInterface == _qsystem->_mainInterface.get() &&
		(curr == _qsystem->_saveLoadInterface.get() || curr == _qsystem->_panelInterface.get());
}

bool PetkaEngine::canLoadGameStateCurrently() {
	return _qsystem && !_videoDec && !_shouldChangePart;
}

bool PetkaEngine::querySave(int slot, SaveStateDescriptor &desc) {
	Common::ScopedPtr<Common::InSaveFile> in(_saveFileMan->openForLoading(generateSaveName(slot, _targetName.c_str())));
	return in && readSaveHeader(*in, desc, false);
}

bool readSaveHeader(Common::InSaveFile &in, SaveStateDescriptor &desc, bool skipThumbnail, uint32 *msecs) {
	if (in.readUint32BE() != MKTAG('p', 'e', 't', 'k'))
		return false;

	Common::String description;
	for (uint n = in.readByte(); n; --n)
		description += (char)in.readByte();
	const uint32 date = in.readUint32LE();
	const uint16 time = in.readUint16LE();
	const uint32 playTime = in.readUint32LE();

	if (skipThumbnail) {
		if (!Graphics::skipThumbnail(in))
			return false;
	} else {
		Graphics::Surface *thumbnail = Graphics::loadThumbnail(in);
		if (!thumbnail)
			return false;
		desc.setThumbnail(thumbnail);
	}

	desc.setSaveDate(date & 0xFFFF, (date >> 16) & 0xFF, (date >> 24) & 0xFF);
	desc.setSaveTime((time >> 8) & 0xFF, time & 0xFF);
	desc.setPlayTime(playTime * 1000);
	if (msecs)
		*msecs = playTime * 1000;
	desc.setDescription(description);
	return !in.err() && !in.eos();
}

Common::String generateSaveName(int slot, const char *gameId) {
	return Common::String::format("%s.s%02d", gameId, slot);
}

} // End of namespace Petka
