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

#include "petka/ini.h"

namespace Petka {

static bool blank(char c) {
	return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0';
}

static Common::String trimmed(const char *a, const char *b) {
	while (a < b && blank(*a))
		++a;
	while (b > a && blank(b[-1]))
		--b;
	return Common::String(a, b);
}

Common::String IniFile::fold(const Common::String &section, const Common::String &key) {
	Common::String s = section + '\1' + key;
	for (uint i = 0; i < s.size(); ++i)
		if (s[i] >= 'A' && s[i] <= 'Z')
			s.setChar(s[i] + 32, i);
	return s;
}

void IniFile::loadFromStream(Common::SeekableReadStream &stream) {
	const int size = stream.size() - stream.pos();
	if (size <= 0)
		return;
	char *text = new char[size];
	const char *p = text, *end = text + stream.read(text, size);
	Common::String section;
	while (p < end) {
		const char *e = p;
		while (e < end && *e != '\n')
			++e;
		const char *next = e < end ? e + 1 : e;
		while (p < e && blank(*p))
			++p;
		if (p < e && *p == '[') {
			const char *q = ++p;
			while (q < e && *q != ']')
				++q;
			section = trimmed(p, q);
		} else if (p < e && *p != ';' && *p != '#') {
			const char *q = p;
			while (q < e && *q != '=')
				++q;
			if (q < e) {
				const Common::String k = fold(section, trimmed(p, q));
				if (!_keys.contains(k))
					_keys.setVal(k, trimmed(q + 1, e));
			}
		}
		p = next;
	}
	delete[] text;
}

bool IniFile::getKey(const Common::String &key, const Common::String &section, Common::String &value) const {
	Map::const_iterator it = _keys.find(fold(section, key));
	if (it == _keys.end())
		return false;
	value = it->_value;
	return true;
}

} // End of namespace Petka
