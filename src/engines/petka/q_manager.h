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

#ifndef PETKA_QMANAGER_H
#define PETKA_QMANAGER_H

#include "common/hashmap.h"
#include "common/str.h"

#include "petka/flc.h"

namespace Common {
class SeekableReadStream;
}

namespace Petka {

class PetkaEngine;
class FlicDecoder;

// a background: 'PBG1', the size, the palette, the pixels
struct Background {
	int w, h;
	byte palette[768];
	byte *pixels;

	Background() : w(0), h(0), pixels(nullptr) {}
	~Background() { free(pixels); }
};

/* FRANK Quest: the PC game keeps everything a room has in memory, and the
 * animations of every room besides. Here they are read when they are first
 * asked for, and the ones not asked for lately go when there are too many.
 * What the game was handed since the last nextFrame() stays. */
class QManager {
public:
	explicit QManager(PetkaEngine &vm);
	~QManager();

	bool init();

	Common::String findResourceName(uint32 id) const;
	Common::String findSoundName(uint32 id) const;

	Background *getBackground(uint32 id);
	FlicDecoder *getFlic(uint32 id);
	FlicDecoder *needFlic(uint32 id);	// never null: an empty one, of one frame, when there is none
	// The scripts hide, move and set objects of every room: an animation that
	// is not in memory is not on the screen either, and is not read for that.
	FlicDecoder *loadedFlic(uint32 id);
	bool isFlic(uint32 id) const;
	void rewindFlic(uint32 id);
	// the palette of a scene without a picture; null: it has none either
	const byte *getScenePalette(uint32 objId);

	void removeResource(uint32 id);
	void clearUnneeded();
	void clear();

	void nextFrame() { ++_tick; }
	uint32 memory() const { return _memory; }

private:
	struct Resource {
		Background *bg;
		FlicDecoder *flic;
		uint32 used;
		uint32 size;
		int frame;		// of an animation that had to go: it comes back there

		Resource() : bg(nullptr), flic(nullptr), used(0), size(0), frame(-1) {}
	};
	typedef Common::HashMap<uint32, Resource> ResourceMap;

	void unload(Resource &res);
	void makeRoom(uint32 size);

	PetkaEngine &_vm;
	ResourceMap _resourceMap;
	FlicDecoder _noFlic;	// needFlic()
	Common::HashMap<uint32, Common::String> _nameMap;
	Common::HashMap<uint32, bool> _isAlwaysNeededMap;
	uint32 _tick;
	uint32 _memory;
	uint32 _sceneId;
	bool _sceneHasPalette;
	byte _scenePalette[768];
};

} // End of namespace Petka

#endif
