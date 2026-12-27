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

#ifndef PETKA_FILE_MGR_H
#define PETKA_FILE_MGR_H

#include "common/array.h"
#include "common/file.h"
#include "common/ptr.h"
#include "common/str.h"

namespace Petka {

/* FRANK Quest: tools/petka's packs in place of the PC game's .STR stores.
 * A pack's table is sorted by the names' hashes, the names are not in it. */
class FileMgr {
public:
	~FileMgr() { closeAll(); }
	bool openStore(const Common::String &name);
	void closeStore(const Common::String &name);
	void closeAll();

	// ownHandle: a stream that may be read on the mixer's core while this one reads others
	Common::SeekableReadStream *getFileStream(const Common::String &name, bool ownHandle = false);

private:
	struct Entry {
		uint32 hash, offset, size;
	};
	struct Store {
		Common::File file;
		Common::String name;
		Common::Array<Entry> entries;
	};
	Common::Array<Store *> _stores;
};

} // End of namespace Petka

#endif
