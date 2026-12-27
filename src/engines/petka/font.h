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

#ifndef PETKA_FONT_H
#define PETKA_FONT_H

#include "common/str.h"

namespace Petka {

/* tools/petka/mkfont.py: code page 1251 from the space on, one bit per
 * pixel, a row of a letter in 32 bits (the highest is the leftmost) */
struct PetkaFont {
	int height;
	const byte *widths;
	const uint32 *rows;

	int width(char c) const { return widths[index(c)]; }
	void draw(byte *dst, int w, int h, int x, int y, const Common::String &s, byte color) const;

private:
	static int index(char c) { return (byte)c < 32 ? 0 : (byte)c - 32; }
};

extern const PetkaFont kFontText;
extern const PetkaFont kFontSmall;

} // End of namespace Petka

#endif
