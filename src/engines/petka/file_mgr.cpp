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

#include "common/debug.h"
#include "common/bufferedstream.h"
#include "common/substream.h"

#include "petka/petka.h"
#include "petka/file_mgr.h"

namespace Petka {

bool FileMgr::openStore(const Common::String &name) {
	if (name.empty())
		return false;
	Store *s = new Store;
	if (!s->file.open(name) || s->file.readUint32BE() != MKTAG('F', 'Q', 'P', 'K')) {
		delete s;
		return false;
	}
	s->name = name;
	const uint32 count = s->file.readUint32LE();
	if ((uint32)s->file.size() / sizeof(Entry) < count) {
		delete s;
		return false;
	}
	s->entries.resize(count);
	s->file.read(s->entries.begin(), count * sizeof(Entry));	// little-endian, as both hosts are
	_stores.push_back(s);
	debugC(kPetkaDebugResources, "FileMgr: opened %s (%d files)", name.c_str(), count);
	return true;
}

void FileMgr::closeStore(const Common::String &name) {
	for (uint i = 0; i < _stores.size(); ++i) {
		if (_stores[i]->name == name) {
			delete _stores.remove_at(i);
			return;
		}
	}
}

void FileMgr::closeAll() {
	for (uint i = 0; i < _stores.size(); ++i)
		delete _stores[i];
	_stores.clear();
}

Common::SeekableReadStream *FileMgr::getFileStream(const Common::String &name, bool ownHandle) {
	uint32 hash = 2166136261u;
	for (uint i = 0; i < name.size(); ++i) {
		byte c = name[i];
		if (c >= 'a' && c <= 'z')
			c -= 32;
		if (c == '/')
			c = '\\';
		hash = (hash ^ c) * 16777619u;
	}
	for (uint s = 0; s < _stores.size(); ++s) {
		const Common::Array<Entry> &e = _stores[s]->entries;
		uint lo = 0, hi = e.size();
		while (lo < hi) {
			const uint mid = (lo + hi) / 2;
			if (e[mid].hash < hash)
				lo = mid + 1;
			else
				hi = mid;
		}
		if (lo == e.size() || e[lo].hash != hash)
			continue;
		if (!ownHandle)
			return new Common::SafeSeekableSubReadStream(&_stores[s]->file, e[lo].offset, e[lo].offset + e[lo].size);
		Common::File *f = new Common::File;
		if (!f->open(_stores[s]->name)) {
			warning("FileMgr: no file handle for %s", name.c_str());
			delete f;
			return nullptr;
		}
		return Common::wrapBufferedSeekableReadStream(
			new Common::SeekableSubReadStream(f, e[lo].offset, e[lo].offset + e[lo].size, DisposeAfterUse::YES), 16384, DisposeAfterUse::YES);
	}

	// the videos
	if (!strchr(name.c_str(), '\\')) {
		Common::File *f = new Common::File;
		if (f->open(name))
			return f;
		delete f;
	}
	debugC(kPetkaDebugResources, "FileMgr: %s not found", name.c_str());
	return nullptr;
}

} // End of namespace Petka
