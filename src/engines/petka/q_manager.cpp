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

#include "common/ptr.h"
#include "common/stream.h"
#include "common/textconsole.h"
#include "common/tokenizer.h"

#include "petka/flc.h"
#include "petka/petka.h"
#include "petka/q_manager.h"

#ifdef PETKA_CHECK
#include "tools/petka/host/hooks.h"
#endif

namespace Petka {

// animations and backgrounds together (the heap has 6.7 MB for the game)
const uint32 kMemoryBudget = 3584 * 1024;

static bool hasExtension(const Common::String &name, const char *ext) {
	return name.size() > 4 && !scumm_stricmp(name.c_str() + name.size() - 4, ext);
}

QManager::QManager(PetkaEngine &vm)
	: _vm(vm), _tick(1), _memory(0), _sceneId(0xFFFFFFFF), _sceneHasPalette(false) {}

QManager::~QManager() {
	clear();
}

bool QManager::init() {
	clear();

	Common::ScopedPtr<Common::SeekableReadStream> stream(_vm.openFile("resource.qrc", true));
	if (!stream)
		return false;

	while (!stream->eos()) {
		Common::StringTokenizer tokenizer(stream->readLine());
		if (tokenizer.empty())
			continue;

		const uint32 id = (uint32)atoi(tokenizer.nextToken().c_str());
		_isAlwaysNeededMap.setVal(id, tokenizer.nextToken() == "==");
		_nameMap.setVal(id, tokenizer.nextToken());
	}
	return true;
}

Common::String QManager::findResourceName(uint32 id) const {
	return _nameMap.contains(id) ? _nameMap.getVal(id) : Common::String();
}

Common::String QManager::findSoundName(uint32 id) const {
	Common::String name = findResourceName(id);
	name.toUppercase();
	if (name.size() < 4 || name.hasSuffix(".WAV"))
		return name;
	return Common::String(name.c_str(), name.size() - 3) + "WAV";
}

void QManager::unload(Resource &res) {
	_memory -= res.size;
	res.size = 0;
	delete res.bg;
	res.bg = nullptr;
	delete res.flic;
	res.flic = nullptr;
}

void QManager::removeResource(uint32 id) {
	ResourceMap::iterator it = _resourceMap.find(id);
	if (it != _resourceMap.end()) {
		unload(it->_value);
		it->_value.frame = -1;
	}
}

void QManager::clearUnneeded() {
	for (ResourceMap::iterator it = _resourceMap.begin(); it != _resourceMap.end(); ++it) {
		if (!_isAlwaysNeededMap.getVal(it->_key, false)) {
			unload(it->_value);
			it->_value.frame = -1;
		}
	}
}

void QManager::clear() {
	for (ResourceMap::iterator it = _resourceMap.begin(); it != _resourceMap.end(); ++it)
		unload(it->_value);
	_resourceMap.clear();
	_nameMap.clear();
	_isAlwaysNeededMap.clear();
	_sceneId = 0xFFFFFFFF;
}

void QManager::makeRoom(uint32 size) {
	while (_memory + size > kMemoryBudget) {
		Resource *oldest = nullptr;
		for (ResourceMap::iterator it = _resourceMap.begin(); it != _resourceMap.end(); ++it) {
			Resource &r = it->_value;
			if (r.size && r.used < _tick && (!oldest || r.used < oldest->used))
				oldest = &r;
		}
		if (!oldest)
			return;		// all of it is on the screen
		if (oldest->flic)
			oldest->frame = oldest->flic->getCurFrame();
		unload(*oldest);
	}
}

Background *QManager::getBackground(uint32 id) {
	Resource &res = _resourceMap.getVal(id);
	res.used = _tick;
	if (res.bg || res.flic)
		return res.bg;

	const Common::String name = findResourceName(id);
	if (!hasExtension(name, ".bmp"))
		return nullptr;
	Common::ScopedPtr<Common::SeekableReadStream> stream(_vm.openFile(name, false));
	if (!stream || stream->readUint32BE() != MKTAG('P', 'B', 'G', '1')) {
#ifdef PETKA_CHECK
		hostMissing("background", id, name.c_str());
#endif
		return nullptr;
	}
	Background *bg = new Background;
	bg->w = stream->readUint16LE();
	bg->h = stream->readUint16LE();
	stream->read(bg->palette, sizeof(bg->palette));
	const uint32 size = (uint32)bg->w * bg->h;
	makeRoom(size);
	bg->pixels = (byte *)malloc(size);
	if (!bg->pixels) {
		warning("QManager: no memory for %s", name.c_str());
		delete bg;
		return nullptr;
	}
	stream->read(bg->pixels, size);
	res.bg = bg;
	res.size = size;
	_memory += size;
	return bg;
}

FlicDecoder *QManager::getFlic(uint32 id) {
	Resource &res = _resourceMap.getVal(id);
	res.used = _tick;
	if (res.bg || res.flic)
		return res.flic;

	const Common::String name = findResourceName(id);
	if (!hasExtension(name, ".flc"))
		return nullptr;
	Common::SeekableReadStream *stream = _vm.openFile(name, false);
	if (!stream) {
#ifdef PETKA_CHECK
		hostMissing("animation", id, name.c_str());
#endif
		return nullptr;
	}

	// the box's size is in the header
	stream->seek(14);
	uint32 size = stream->readUint16LE();
	size *= stream->readUint16LE();
	stream->seek(0);
	makeRoom(size);

	FlicDecoder *flc = new FlicDecoder;
	if (!flc->load(stream)) {
		warning("QManager: %s cannot be shown", name.c_str());
		delete flc;
		return nullptr;
	}
	if (res.frame > 0)
		flc->setFrame(res.frame + 1);
	res.flic = flc;
	res.size = flc->memory();
	_memory += res.size;
	return flc;
}

FlicDecoder *QManager::needFlic(uint32 id) {
	// (address 0 can be read on this chip: a null one would go on with what is there)
	FlicDecoder *flc = getFlic(id);
#ifdef PETKA_CHECK
	if (!flc)
		hostMissing("needed animation", id, findResourceName(id).c_str());
#endif
	return flc ? flc : &_noFlic;
}

FlicDecoder *QManager::loadedFlic(uint32 id) {
	ResourceMap::iterator it = _resourceMap.find(id);
	return it != _resourceMap.end() ? it->_value.flic : nullptr;
}

bool QManager::isFlic(uint32 id) const {
	return hasExtension(findResourceName(id), ".flc");
}

void QManager::rewindFlic(uint32 id) {
	ResourceMap::iterator it = _resourceMap.find(id);
	if (it == _resourceMap.end())
		return;
	if (it->_value.flic)
		it->_value.flic->setFrame(1);
	else
		it->_value.frame = -1;
}

const byte *QManager::getScenePalette(uint32 objId) {
	if (_sceneId != objId) {
		_sceneId = objId;
		Common::ScopedPtr<Common::SeekableReadStream> stream(
			_vm.openFile(Common::String::format("PAL\\%d\\%d.PAL", _vm.getPart(), objId), false));
		_sceneHasPalette = stream && stream->read(_scenePalette, 768) == 768;
	}
	return _sceneHasPalette ? _scenePalette : nullptr;
}

} // End of namespace Petka
