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

#include "petka/font.h"
#include "petka/font_data.h"

namespace Petka {

const PetkaFont kFontText = {FONT_TEXT_HEIGHT, s_textWidths, s_textRows};
const PetkaFont kFontSmall = {FONT_SMALL_HEIGHT, s_smallWidths, s_smallRows};

void PetkaFont::draw(byte *dst, int w, int h, int x, int y, const Common::String &s, byte color) const {
	for (uint i = 0; i < s.size(); ++i) {
		const uint32 *r = rows + index(s[i]) * height;
		for (int j = 0; j < height && y + j < h; ++j) {
			uint32 bits = r[j];
			for (int px = x; bits && px < w; ++px, bits <<= 1)
				if (bits & 0x80000000)
					dst[(y + j) * w + px] = color;
		}
		x += width(s[i]);
	}
}

} // End of namespace Petka
