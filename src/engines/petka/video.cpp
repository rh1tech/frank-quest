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

#include "common/system.h"

#include "graphics/palette.h"
#include "graphics/surface.h"

#include "petka/flc.h"
#include "petka/petka.h"
#include "petka/q_system.h"
#include "petka/interfaces/interface.h"
#include "petka/objects/object.h"
#include "petka/video.h"

#ifdef PETKA_CHECK
#include "tools/petka/host/hooks.h"
#endif

namespace Petka {

const uint kShakeTime = 30;
const uint kManyRects = 40;
const int kShakeOffset = 3;

VideoSystem::VideoSystem(PetkaEngine &vm)
	: _vm(vm), _serial(1) {
	_pixels = (byte *)calloc(kScreenW, kScreenH);
	if (!_pixels)
		error("VideoSystem: no memory for the screen");
	memset(_palette, 0, sizeof(_palette));
	_shakeTime = 0;
	_time = g_system->getMillis();
	_shake = false;
	_shift = false;
	_allowAddingRects = true;
	_paletteLost = true;
}

VideoSystem::~VideoSystem() {
	free(_pixels);
}

byte nearestColor(const byte *pal, byte r, byte g, byte b) {
	int best = 0, bestDist = 0x7FFFFFFF;
	const byte *p = pal;
	for (int i = 0; i < 256; ++i, p += 3) {
		const int dr = r - p[0], dg = g - p[1], db = b - p[2];
		const int d = dr * dr * 9 + dg * dg * 15 + db * db * 6;		// the converter's weights
		if (d < bestDist) {
			bestDist = d;
			best = i;
			if (!d)
				break;
		}
	}
	return best;
}

byte VideoSystem::findColor(uint16 c) const {
	const byte r = c >> 11, g = (c >> 5) & 63, b = c & 31;
	return findColor(r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2);
}

const byte *VideoSystem::lutOf(FlicDecoder &flc) {
	if (flc.lutSerial() != _serial) {
		flc.lutSerial() = _serial;
		const byte *p = flc.getPalette();
		byte *t = flc.lut();
		t[0] = 0;
		for (int i = 1; i < 256; ++i) {
			const byte *q = p + i * 3;
			t[i] = q[0] == q[-3] && q[1] == q[-2] && q[2] == q[-1] && i > 1 ? t[i - 1] : findColor(q[0], q[1], q[2]);
		}
	}
	return flc.lut();
}

/* The palette of the background in this interface. Without a picture there
 * (some of the scenes) what is on the screen stays under the animations, in
 * the new colours. */
void VideoSystem::usePalette(const Common::Array<QVisibleObject *> &objs) {
	const byte *pal = nullptr;
	bool picture = false;
	for (uint i = 0; i < objs.size() && !pal; ++i)
		pal = objs[i]->getPalette(picture);
	if (pal && memcmp(pal, _palette, sizeof(_palette))) {
		byte old[768];
		memcpy(old, _palette, sizeof(old));
		memcpy(_palette, pal, sizeof(_palette));
		++_serial;
		if (!picture) {
			byte t[256];
			t[0] = 0;
			for (int i = 1; i < 256; ++i)
				t[i] = findColor(old[i * 3], old[i * 3 + 1], old[i * 3 + 2]);
			for (uint i = 0; i < (uint)kScreenW * kScreenH; ++i)
				_pixels[i] = t[_pixels[i]];
		}
		_paletteLost = true;
	}
	if (_paletteLost) {
		_paletteLost = false;
		g_system->getPaletteManager()->setPalette(_palette, 0, 256);
		makeAllDirty();
	}
}

void VideoSystem::update() {
	Interface *interface = _vm.getQSystem()->_currInterface;
	uint32 time = g_system->getMillis();
	assert(interface);

	interface->update(time - _time);
	// (an update may change the interface: its picture comes with the next one)
	usePalette(interface->_objs);
	merge();

	_allowAddingRects = false;
	interface->draw();
	_allowAddingRects = true;

	_time = time;

	bool shaken = false;
	if (_shake && time - _shakeTime > kShakeTime) {
		_shift = !_shift;
		_shakeTime = time;
		shaken = true;
	}
	const int shift = _shake && _shift ? kShakeOffset : 0;
	if (shaken || shift) {
		g_system->copyRectToScreen(_pixels, kScreenW, shift, 0, kScreenW - shift, kScreenH);
	} else {
		for (uint i = 0; i < _dirtyRects.size(); ++i) {
			const Common::Rect &r = _dirtyRects[i];
			g_system->copyRectToScreen(_pixels + r.top * kScreenW + r.left, kScreenW, r.left, r.top, r.width(), r.height());
		}
	}
	_dirtyRects.clear();
#if defined(PETKA_CHECK) && !defined(PETKA_M33)
	checkPicture(interface);
#endif

	g_system->updateScreen();
}

#ifdef PETKA_CHECK
// tools/petka/host: what was redrawn in parts has to be what is drawn at once
void VideoSystem::checkPicture(Interface *interface) {
	static byte was[kScreenW * kScreenH];
	memcpy(was, _pixels, sizeof(was));
	makeAllDirty();
	_allowAddingRects = false;
	interface->draw();
	_allowAddingRects = true;
	_dirtyRects.clear();
	int n = 0, l = kScreenW, t = kScreenH, r = 0, b = 0;
	for (int i = 0; i < kScreenW * kScreenH; ++i) {
		if (was[i] != _pixels[i]) {
			const int x = i % kScreenW, y = i / kScreenW;
			++n;
			l = MIN(l, x); r = MAX(r, x); t = MIN(t, y); b = MAX(b, y);
		}
	}
	hostPicture(n, l, t, r, b);
	memcpy(_pixels, was, sizeof(was));
}
#endif

static inline int area(const Common::Rect &r) {
	return r.width() * r.height();
}

void VideoSystem::merge() {
	// together where that is less to draw than each alone (what is in two of
	// them is drawn twice, the same); all that meet, if they are too many
	bool again = true;
	while (again) {
		again = false;
		for (uint i = 0; i < _dirtyRects.size(); ++i) {
			for (uint j = i + 1; j < _dirtyRects.size();) {
				Common::Rect both(_dirtyRects[i]);
				both.extend(_dirtyRects[j]);
				if (area(both) <= area(_dirtyRects[i]) + area(_dirtyRects[j]) ||
					(_dirtyRects.size() > kManyRects && _dirtyRects[i].intersects(_dirtyRects[j]))) {
					_dirtyRects[i] = both;
					_dirtyRects.remove_at(j);
					again = true;
				} else {
					++j;
				}
			}
		}
	}
}

void VideoSystem::addDirtyRect(const Common::Rect &rect) {
	if (!_allowAddingRects || rect.left >= kScreenW || rect.top >= kScreenH || rect.right <= 0 || rect.bottom <= 0)
		return;
	Common::Rect r(rect);
	r.clip(kScreenW, kScreenH);
	if (r.isEmpty())
		return;
	for (uint i = 0; i < _dirtyRects.size(); ++i)
		if (_dirtyRects[i].contains(r))
			return;
	_dirtyRects.push_back(r);
	if (_dirtyRects.size() > kManyRects)
		merge();
}

void VideoSystem::makeAllDirty() {
	_dirtyRects.clear();
	_dirtyRects.push_back(Common::Rect(kScreenW, kScreenH));
}

void VideoSystem::addDirtyRect(Common::Point pos, Common::Rect rect) {
	rect.translate(pos.x, pos.y);
	addDirtyRect(rect);
}

void VideoSystem::addDirtyRect(Common::Point pos, FlicDecoder &flc) {
	pos.x = pos.x - _vm.getQSystem()->_xOffset;
	addDirtyRect(pos, flc.getBounds());
}

void VideoSystem::addDirtyChange(Common::Point pos, FlicDecoder &flc) {
	if (flc.getCurFrame() <= 0) {		// from nothing
		addDirtyRect(pos, flc);
		return;
	}
	pos.x = pos.x - _vm.getQSystem()->_xOffset;
	Common::Rect r;
	for (int i = 0; i < FlicDecoder::kBands; ++i) {
		if (!flc.changedBand(i, r))
			continue;
		r = r.findIntersectingRect(flc.getBounds());
		if (!r.isEmpty())
			addDirtyRect(pos, r);
	}
}

void VideoSystem::addDirtyMskRects(Common::Point pos, FlicDecoder &flc) {
	const Common::Array<Common::Rect> &rects = flc.getMskRects();
	for (uint i = 0; i < rects.size(); ++i)
		addDirtyRect(pos, rects[i]);
}

void VideoSystem::addDirtyMskRects(FlicDecoder &flc) {
	addDirtyMskRects(Common::Point(0, 0), flc);
}

void VideoSystem::blit(const byte *src, int pitch, const Common::Rect &srcRect, Common::Point pos) {
	for (uint i = 0; i < _dirtyRects.size(); ++i) {
		const Common::Rect &r = _dirtyRects[i];
		const int x0 = MAX<int>(r.left, pos.x), x1 = MIN<int>(r.right, pos.x + srcRect.width());
		const int y0 = MAX<int>(r.top, pos.y), y1 = MIN<int>(r.bottom, pos.y + srcRect.height());
		if (x0 >= x1)
			continue;
		for (int y = y0; y < y1; ++y)
			memcpy(_pixels + y * kScreenW + x0, src + (y - pos.y + srcRect.top) * pitch + x0 - pos.x + srcRect.left, x1 - x0);
	}
}

void VideoSystem::blitTrans(const byte *src, int pitch, const Common::Rect &srcRect, Common::Point pos, const byte *lut) {
	for (uint i = 0; i < _dirtyRects.size(); ++i) {
		const Common::Rect &r = _dirtyRects[i];
		const int x0 = MAX<int>(r.left, pos.x), x1 = MIN<int>(r.right, pos.x + srcRect.width());
		const int y0 = MAX<int>(r.top, pos.y), y1 = MIN<int>(r.bottom, pos.y + srcRect.height());
		for (int y = y0; y < y1; ++y) {
			byte *d = _pixels + y * kScreenW + x0;
			const byte *s = src + (y - pos.y + srcRect.top) * pitch + x0 - pos.x + srcRect.left;
			for (int n = x1 - x0; n > 0; --n, ++s, ++d)
				if (*s)
					*d = lut[*s];
		}
	}
}

void VideoSystem::draw(FlicDecoder &flc, Common::Point pos, const Common::Rect *clip) {
	const Common::Rect &box = flc.getBox();
	Common::Rect r(box);
	if (clip) {
		r = box.findIntersectingRect(*clip);
		if (r.isEmpty())
			return;
	}
	pos.x += r.left;
	pos.y += r.top;
	r.translate(-box.left, -box.top);
	blitTrans(flc.getPixels(), box.width(), r, pos, lutOf(flc));
}

void VideoSystem::drawScaled(FlicDecoder &flc, const Common::Rect &dst) {
	const int w = flc.getWidth(), h = flc.getHeight();
	if (dst.width() == w && dst.height() == h) {
		draw(flc, Common::Point(dst.left, dst.top));
		return;
	}
	if (dst.isEmpty())
		return;
	const Common::Rect &box = flc.getBox();
	const byte *lut = lutOf(flc);
	const int stepX = (w << 16) / dst.width(), stepY = (h << 16) / dst.height();
	for (uint i = 0; i < _dirtyRects.size(); ++i) {
		const Common::Rect r = _dirtyRects[i].findIntersectingRect(dst);
		if (r.isEmpty())
			continue;
		for (int y = r.top; y < r.bottom; ++y) {
			const int sy = (((y - dst.top) * stepY) >> 16) - box.top;
			if (sy < 0 || sy >= box.height())
				continue;
			const byte *s = flc.getPixels() + sy * box.width();
			byte *d = _pixels + y * kScreenW + r.left;
			int fx = (r.left - dst.left) * stepX - (box.left << 16);
			for (int x = r.left; x < r.right; ++x, ++d, fx += stepX) {
				if (fx < 0)
					continue;
				const int sx = fx >> 16;
				if (sx >= box.width())
					break;
				if (s[sx])
					*d = lut[s[sx]];
			}
		}
	}
}

Graphics::Surface *VideoSystem::makeThumbnail(int w, int h) const {
	Graphics::Surface *t = new Graphics::Surface;
	t->create(w, h, Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0));
	const int sx = kScreenW / w, sy = kScreenH / h;
	for (int y = 0; y < h; ++y) {
		uint16 *d = (uint16 *)t->getBasePtr(0, y);
		for (int x = 0; x < w; ++x) {
			uint c[3] = {0, 0, 0};
			for (int j = 0; j < sy; ++j)
				for (int i = 0; i < sx; ++i)
					for (int k = 0; k < 3; ++k)
						c[k] += _palette[_pixels[(y * sy + j) * kScreenW + x * sx + i] * 3 + k];
			d[x] = makeColor(c[0] / (sx * sy), c[1] / (sx * sy), c[2] / (sx * sy));
		}
	}
	return t;
}

void VideoSystem::updateTime() {
	_time = g_system->getMillis();
}

void VideoSystem::setShake(bool shake) {
	_shake = shake;
	makeAllDirty();
}

void VideoSystem::screenLost() {
	_paletteLost = true;
	updateTime();
}

} // End of namespace Petka
