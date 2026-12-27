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

#ifndef PETKA_FLC_H
#define PETKA_FLC_H

#include "common/array.h"
#include "common/ptr.h"
#include "common/rect.h"

namespace Common {
class SeekableReadStream;
}

namespace Petka {

/* An animation, as tools/petka makes them of the game's .FLC and .MSK files:
 * 8 bits per pixel with a palette of its own, colour 0 transparent, only the
 * box that is ever drawn. In a file: 'PSP1', the frames, the full size, the
 * box, whether it had an .MSK, the bounds, the largest packet, the palette,
 * the frames' offsets, their delays, their rectangles, the packets.
 *
 * The sizes and coordinates outside of this class are the full frame's. */
class FlicDecoder {
public:
	FlicDecoder();
	~FlicDecoder();

	bool load(Common::SeekableReadStream *stream);

	// from 1; -1: the next one, round to the first after the last
	void setFrame(int frame);

	int getWidth() const { return _w; }
	int getHeight() const { return _h; }
	int getFrameCount() const { return _frameCount; }
	int getCurFrame() const { return _curFrame; }
	uint getDelay() const { return _delays ? (_curFrame >= 0 ? _delays[_curFrame] : 0) : 100; }

	const Common::Rect &getBounds() const { return _bounds; }
	const Common::Array<Common::Rect> &getMskRects() const;

	// the pixels: the box's, its place in the frame
	const Common::Rect &getBox() const { return _box; }
	const byte *getPixels() const { return _pixels; }
	byte getPixel(int x, int y) const;	// the full frame's; 0 outside the box
	// this palette's colours in the screen's (VideoSystem keeps it)
	const byte *getPalette() const { return _palette; }
	byte *lut() { return _lut; }
	uint32 &lutSerial() { return _lutSerial; }

	uint32 memory() const { return _memory; }

	// what the last frame changed (after the first): in bands of the box's rows
	enum { kBandRows = 32, kBands = 15 };
	bool changedBand(int band, Common::Rect &r) const;	// the full frame's; false: nothing there

private:
	void decodeNextFrame();
	void keepPackets();
	void changed(uint32 from, uint32 to);

	Common::SeekableReadStream *_stream;
	int _w, _h, _frameCount, _curFrame;
	Common::Rect _box, _bounds;
	byte *_pixels;
	uint32 _dataStart, _memory;
	byte *_kept;			// all the packets, of one that loops
	uint32 *_offsets;
	uint16 *_delays;
	uint16 *_rectStart;		// per frame, into _rects
	int16 *_rects;
	mutable Common::Array<Common::Rect> _msk;	// the current frame's
	mutable int _mskFrame;
	int16 _bandX0[kBands], _bandX1[kBands];
	uint32 _rowStart;		// changed(): where it is
	int _row;
	byte _palette[768];
	byte _lut[256];
	uint32 _lutSerial;
};

} // End of namespace Petka

#endif
