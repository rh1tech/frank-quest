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

#ifndef PETKA_SCREEN_H
#define PETKA_SCREEN_H

#include "common/array.h"
#include "common/rect.h"

namespace Graphics {
struct Surface;
}

namespace Petka {

class FlicDecoder;

// the entry of pal nearest to a colour, as tools/petka/petka_convert.cpp chooses
byte nearestColor(const byte *pal, byte r, byte g, byte b);

class PetkaEngine;
class QVisibleObject;

const int kScreenW = 640;
const int kScreenH = 480;

// the texts' colours stay in the PC game's RGB565
inline uint16 makeColor(byte r, byte g, byte b) {
	return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
}

/* FRANK Quest: the picture, 8 bits per pixel in the palette of the
 * background on it. The animations have palettes of their own; a table for
 * each turns its colours into the picture's. */
class VideoSystem {
public:
	explicit VideoSystem(PetkaEngine &vm);
	~VideoSystem();

	void updateTime();
	void update();

	void addDirtyRect(const Common::Rect &rect);
	void addDirtyRect(Common::Point pos, Common::Rect rect);
	void addDirtyRect(Common::Point pos, FlicDecoder &flc);
	void addDirtyChange(Common::Point pos, FlicDecoder &flc);	// what its last frame changed
	void addDirtyMskRects(Common::Point pos, FlicDecoder &flc);
	void addDirtyMskRects(FlicDecoder &flc);
	void makeAllDirty();
	const Common::Array<Common::Rect> &rects() const { return _dirtyRects; }

	void setShake(bool shake);

	// the screen shows something else (a video): all of it again, the palette too
	void screenLost();

	// the nearest colour of the palette on the screen
	byte findColor(byte r, byte g, byte b) const { return nearestColor(_palette, r, g, b); }
	byte findColor(uint16 c) const;

	// src (w x h at pitch) copied to pos; only in the dirty rectangles
	void blit(const byte *src, int pitch, const Common::Rect &srcRect, Common::Point pos);
	// the same, colour 0 left out, through lut
	void blitTrans(const byte *src, int pitch, const Common::Rect &srcRect, Common::Point pos, const byte *lut);
	// an animation's frame, its full frame at pos; clip: a part of the full frame
	void draw(FlicDecoder &flc, Common::Point pos, const Common::Rect *clip = nullptr);
	// the full frame stretched to dst
	void drawScaled(FlicDecoder &flc, const Common::Rect &dst);

	const byte *lutOf(FlicDecoder &flc);
	const byte *pixels() const { return _pixels; }
	// a small picture of the screen
	Graphics::Surface *makeThumbnail(int w, int h) const;

private:
	void usePalette(const Common::Array<QVisibleObject *> &objs);
	void merge();
#ifdef PETKA_CHECK
	void checkPicture(class Interface *interface);
#endif

	PetkaEngine &_vm;
	byte *_pixels;
	byte _palette[768];
	uint32 _serial;
	
	Common::Array<Common::Rect> _dirtyRects;
	uint32 _shakeTime;
	uint32 _time;
	bool _shake;
	bool _shift;
	bool _allowAddingRects;
	bool _paletteLost;
};

} // End of namespace Petka

#endif
