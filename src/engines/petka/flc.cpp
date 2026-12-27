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

#include "common/endian.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "petka/flc.h"

namespace Petka {

FlicDecoder::FlicDecoder()
	: _stream(nullptr), _w(0), _h(0), _frameCount(0), _curFrame(-1), _pixels(nullptr), _dataStart(0), _memory(0), _kept(nullptr),
	_offsets(nullptr), _delays(nullptr), _rectStart(nullptr), _rects(nullptr), _mskFrame(-1), _lutSerial(0) {
	memset(_palette, 0, sizeof(_palette));
	memset(_lut, 0, sizeof(_lut));
	memset(_bandX0, 0, sizeof(_bandX0));
	memset(_bandX1, 0, sizeof(_bandX1));
}

// What loops is read from the card once: its packets stay, as long as there
// is room (a room of the game has a dozen of them, and the card takes most of
// a millisecond for each read)
static const uint32 kKeepOne = 192 * 1024, kKeepAll = 768 * 1024;
static uint32 s_keptAll;

FlicDecoder::~FlicDecoder() {
	if (_kept)
		s_keptAll -= _offsets[_frameCount];
	free(_kept);
	delete _stream;
	free(_pixels);
	free(_offsets);
}

bool FlicDecoder::load(Common::SeekableReadStream *stream) {
	_stream = stream;
	byte h[4 + 16 + 8 + 4];
	if (stream->read(h, sizeof(h)) != sizeof(h) || READ_BE_UINT32(h) != MKTAG('P', 'S', 'P', '1')) {
		warning("FlicDecoder: not a converted animation");
		return false;
	}
	_frameCount = READ_LE_UINT16(h + 4);
	_w = READ_LE_UINT16(h + 6);
	_h = READ_LE_UINT16(h + 8);
	const int x = READ_LE_UINT16(h + 10), y = READ_LE_UINT16(h + 12), w = READ_LE_UINT16(h + 14), ht = READ_LE_UINT16(h + 16);
	_box = Common::Rect(x, y, x + w, y + ht);
	const bool msk = READ_LE_UINT16(h + 18) != 0;
	if (msk) {
		const int16 l = (int16)READ_LE_UINT16(h + 20), t = (int16)READ_LE_UINT16(h + 22);
		const int16 r = (int16)READ_LE_UINT16(h + 24), b = (int16)READ_LE_UINT16(h + 26);
		if (l <= r && t <= b)
			_bounds = Common::Rect(l, t, r, b);
	}
	if (_frameCount <= 0 || w <= 0 || ht <= 0)
		return false;
	stream->read(_palette, 768);

	// one block for the tables
	const uint32 n = _frameCount;
	const uint32 tables = (n + 1) * 4 + n * 2 + (n + 1) * 2;
	_offsets = (uint32 *)malloc(tables);
	_pixels = (byte *)malloc((uint32)w * ht);
	if (!_offsets || !_pixels) {
		warning("FlicDecoder: no memory for %dx%d", w, ht);
		return false;
	}
	_delays = (uint16 *)(_offsets + n + 1);
	_rectStart = _delays + n;
	stream->read(_offsets, (n + 1) * 4);
	stream->read(_delays, n * 2);
	stream->read(_rectStart + 1, n * 2);
	_rectStart[0] = 0;
	for (uint i = 0; i < n; ++i)
		_rectStart[i + 1] += _rectStart[i];
	const uint32 rects = _rectStart[n] * 8;
	if (rects) {
		uint32 *all = (uint32 *)realloc(_offsets, tables + rects);
		if (!all)
			return false;
		_offsets = all;
		_delays = (uint16 *)(_offsets + n + 1);
		_rectStart = _delays + n;
		_rects = (int16 *)((byte *)all + tables);
		stream->read(_rects, rects);
	}
	_dataStart = stream->pos();
	_memory = (uint32)w * ht + tables + rects + sizeof(*this);
	decodeNextFrame();
	return true;
}

// the packets go through one buffer, the engine's whole life long
static byte *s_packet;
static uint32 s_packetSize;

void freeFlicBuffer() {
	free(s_packet);
	s_packet = nullptr;
	s_packetSize = 0;
}

void FlicDecoder::keepPackets() {
	const uint32 size = _offsets[_frameCount];
	if (_kept || !size || size > kKeepOne || s_keptAll + size > kKeepAll)
		return;
	_kept = (byte *)malloc(size);
	if (!_kept)
		return;
	_stream->seek(_dataStart);
	if (_stream->read(_kept, size) != size) {
		free(_kept);
		_kept = nullptr;
		return;
	}
	s_keptAll += size;
}

// the packets go through the box in order
inline void FlicDecoder::changed(uint32 from, uint32 to) {
	const uint32 w = _box.width();
	while (from >= _rowStart + w) {
		_rowStart += w;
		++_row;
	}
	while (from < to) {
		const uint32 end = MIN(to, _rowStart + w);
		const int band = MIN<int>(_row / kBandRows, kBands - 1);
		const int16 x0 = from - _rowStart, x1 = end - _rowStart;
		if (x0 < _bandX0[band])
			_bandX0[band] = x0;
		if (x1 > _bandX1[band])
			_bandX1[band] = x1;
		from = end;
		if (from < to) {
			_rowStart += w;
			++_row;
		}
	}
}

bool FlicDecoder::changedBand(int band, Common::Rect &r) const {
	const int top = band * kBandRows;
	if (_bandX0[band] >= _bandX1[band])
		return false;
	r = Common::Rect(_box.left + _bandX0[band], _box.top + top, _box.left + _bandX1[band],
		band == kBands - 1 ? _box.bottom : MIN<int>(_box.top + top + kBandRows, _box.bottom));
	return true;
}

void FlicDecoder::decodeNextFrame() {
	const uint32 total = (uint32)_box.width() * _box.height();
	if (_curFrame + 1 >= _frameCount) {
		_curFrame = -1;
		if (_frameCount > 1)
			keepPackets();
	}
	if (_curFrame < 0)
		memset(_pixels, 0, total);
	++_curFrame;
	for (int i = 0; i < kBands; ++i) {
		_bandX0[i] = 0x7FFF;
		_bandX1[i] = 0;
	}
	_rowStart = 0;
	_row = 0;

	const uint32 size = _offsets[_curFrame + 1] - _offsets[_curFrame];
	if (!size)
		return;
	if (!_kept && size > s_packetSize) {
		free(s_packet);
		s_packetSize = (size + 0xFFFF) & ~0xFFFF;
		s_packet = (byte *)malloc(s_packetSize);
		if (!s_packet) {
			s_packetSize = 0;
			warning("FlicDecoder: no memory for a packet of %d", size);
			return;
		}
	}
	const byte *p, *end;
	if (_kept) {
		p = _kept + _offsets[_curFrame];
		end = p + size;
	} else {
		_stream->seek(_dataStart + _offsets[_curFrame]);
		p = s_packet;
		end = p + _stream->read(s_packet, size);
	}
	byte *d = _pixels, *dend = d + total;
	while (p < end) {
		const uint c = *p++;
		uint n;
		if (c & 0x80) {
			n = (c & 0x7F) + 1;
			if (n > (uint)(end - p) || n > (uint)(dend - d))
				break;
			memcpy(d, p, n);
			changed(d - _pixels, d - _pixels + n);
			p += n;
		} else if (c & 0x40) {
			n = (c & 0x3F) + 3;
			if (p >= end || n > (uint)(dend - d))
				break;
			memset(d, *p++, n);
			changed(d - _pixels, d - _pixels + n);
		} else if (c == 0x3F) {
			if (end - p < 2)
				break;
			n = READ_LE_UINT16(p);
			p += 2;
			if (n > (uint)(dend - d))
				break;
		} else {
			n = c + 1;
			if (n > (uint)(dend - d))
				break;
		}
		d += n;
	}
}

void FlicDecoder::setFrame(int frame) {
	if (_frameCount <= 1 || _curFrame + 1 == frame)
		return;
	if (frame == -1) {
		decodeNextFrame();
		return;
	}
	frame = CLIP(frame, 1, _frameCount);
	if (frame <= _curFrame)
		_curFrame = -1;
	while (_curFrame + 1 != frame)
		decodeNextFrame();
}

const Common::Array<Common::Rect> &FlicDecoder::getMskRects() const {
	if (_mskFrame != _curFrame) {
		_mskFrame = _curFrame;
		_msk.clear();
		for (uint i = _rectStart[_curFrame]; i < _rectStart[_curFrame + 1]; ++i) {
			const int16 *r = _rects + 4 * i;
			_msk.push_back(r[0] <= r[2] && r[1] <= r[3] ? Common::Rect(r[0], r[1], r[2], r[3]) : Common::Rect());
		}
	}
	return _msk;
}

byte FlicDecoder::getPixel(int x, int y) const {
	if (!_box.contains(x, y))
		return 0;
	return _pixels[(y - _box.top) * _box.width() + x - _box.left];
}

} // End of namespace Petka
