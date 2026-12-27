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

#include "audio/audiostream.h"
#include "audio/decoders/wave.h"

#include "common/memstream.h"
#include "common/ptr.h"
#include "common/system.h"
#include "common/textconsole.h"

#include "petka/file_mgr.h"
#include "petka/petka.h"
#include "petka/sound.h"

namespace Petka {

// IMA ADPCM: 64 KB are 6 seconds
const uint32 kShortSound = 64 * 1024;
const uint32 kShortSoundsMax = 768 * 1024;
static uint32 s_shortSounds;

Sound::Sound(PetkaEngine &vm, const Common::String &name, Audio::Mixer::SoundType type)
	: _vm(vm), _name(name), _type(type), _data(nullptr), _size(0), _balance(0) {}

Sound::~Sound() {
	stop();
	if (_data) {
		s_shortSounds -= _size;
		free(_data);
	}
}

void Sound::play(bool isLoop) {
	stop();

	if (!_data) {
		Common::ScopedPtr<Common::SeekableReadStream> s(_vm.openFile(_name, false));
		if (!s)
			return;
		const uint32 size = s->size();
		if (size <= kShortSound && s_shortSounds + size <= kShortSoundsMax && (_data = (byte *)malloc(size))) {
			_size = s->read(_data, size);
			s_shortSounds += _size;
		}
	}
	Common::SeekableReadStream *stream = _data
		? new Common::MemoryReadStream(_data, _size, DisposeAfterUse::NO)
		: _vm.openOwnFile(_name);
	if (!stream)
		return;
	Audio::RewindableAudioStream *wav = Audio::makeWAVStream(stream, DisposeAfterUse::YES);
	if (!wav) {
		warning("Sound: %s cannot be played", _name.c_str());
		return;
	}
	Audio::AudioStream *audio = isLoop ? Audio::makeLoopingAudioStream(wav, 0) : wav;
	g_system->getMixer()->playStream(_type, &_handle, audio, -1, Audio::Mixer::kMaxChannelVolume, _balance);
}

bool Sound::isPlaying() {
	return g_system->getMixer()->isSoundHandleActive(_handle);
}

void Sound::stop() {
	g_system->getMixer()->stopHandle(_handle);
}

void Sound::setBalance(int x, int width) {
	// original scales from -12.5 db to 12.5 db
	_balance = (int8)CLIP<int>(255 * (2 * x - width) / (2 * width), -127, 127);
	g_system->getMixer()->setChannelBalance(_handle, _balance);
}

void Sound::pause(bool p) {
	g_system->getMixer()->pauseHandle(_handle, p);
}

Sound *SoundMgr::addSound(const Common::String &name, Audio::Mixer::SoundType type) {
	Sound *sound = findSound(name);
	if (sound || name.empty())
		return sound;
	Common::ScopedPtr<Common::SeekableReadStream> s(_vm.openFile(name, false));
	if (s) {
		sound = new Sound(_vm, name, type);
		_sounds.setVal(name, sound);
	}
	return sound;
}

Sound *SoundMgr::findSound(const Common::String &name) const {
	SoundsMap::const_iterator it = _sounds.find(name);
	return it != _sounds.end() ? it->_value : nullptr;
}

void SoundMgr::removeSound(const Common::String &name) {
	SoundsMap::iterator it = _sounds.find(name);
	if (it != _sounds.end()) {
		delete it->_value;
		_sounds.erase(it);
	}
}

void SoundMgr::removeAll() {
	for (SoundsMap::iterator it = _sounds.begin(); it != _sounds.end(); ++it)
		delete it->_value;
	_sounds.clear();
}

void SoundMgr::removeSoundsWithType(Audio::Mixer::SoundType type) {
	for (SoundsMap::iterator it = _sounds.begin(); it != _sounds.end(); ++it) {
		if (it->_value->type() == type) {
			delete it->_value;
			_sounds.erase(it);		// (the iterator stays good)
		}
	}
}

} // End of namespace Petka
