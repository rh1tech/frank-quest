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

#ifndef PETKA_SOUND_H
#define PETKA_SOUND_H

#include "audio/mixer.h"

#include "common/hash-str.h"
#include "common/hashmap.h"

namespace Petka {

class PetkaEngine;

/* FRANK Quest: a sound is a name until it is played. The short ones stay in
 * memory then, the others come from the card while they play. */
class Sound {
public:
	Sound(PetkaEngine &vm, const Common::String &name, Audio::Mixer::SoundType type);
	~Sound();

	Audio::Mixer::SoundType type() const { return _type; }

	void play(bool isLoop = false);
	void stop();
	void pause(bool p);
	bool isPlaying();
	void setBalance(int x, int width);

private:
	PetkaEngine &_vm;
	Common::String _name;
	Audio::Mixer::SoundType _type;
	Audio::SoundHandle _handle;
	byte *_data;
	uint32 _size;
	int8 _balance;
};

class SoundMgr {
public:
	explicit SoundMgr(PetkaEngine &vm) : _vm(vm) {}
	~SoundMgr() { removeAll(); }

	Sound *addSound(const Common::String &name, Audio::Mixer::SoundType type);
	Sound *findSound(const Common::String &name) const;

	void removeSound(const Common::String &name);
	void removeSoundsWithType(Audio::Mixer::SoundType type);
	void removeAll();

private:
	typedef Common::HashMap<Common::String, Sound *> SoundsMap;
	PetkaEngine &_vm;
	SoundsMap _sounds;
};

} // End of namespace Petka

#endif
