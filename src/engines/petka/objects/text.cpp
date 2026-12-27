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

#include "petka/flc.h"
#include "petka/font.h"
#include "petka/petka.h"
#include "petka/q_manager.h"
#include "petka/q_system.h"
#include "petka/sound.h"
#include "petka/video.h"
#include "petka/interfaces/main.h"
#include "petka/interfaces/panel.h"
#include "petka/objects/text.h"

namespace Petka {

const int kTextWidth = 624;
const int kMargin = 2;		// for the outline

QText::QText() : _pixels(nullptr), _w(0), _h(0), _color(0), _outline(0), _changed(true) {
	_resourceId = -2;
	_z = 3000;
}

QText::QText(const Common::String &text, uint16 textColor, uint16 outlineColor)
	: _pixels(nullptr), _w(0), _h(0), _color(textColor), _outline(outlineColor), _changed(true) {
	_resourceId = -2;
	_z = 3000;

	Common::Array<Common::String> lines;
	int w = 0;
	wrap(text, kTextWidth, kFontText, lines, w);
	create(w + 2 * kMargin, lines.size() * kFontText.height + 2 * kMargin);
	drawText(kMargin, kMargin, kTextWidth, text, 1, kFontText);
	drawOutline();
}

QText::~QText() {
	free(_pixels);
}

void QText::create(int w, int h) {
	_w = MIN<int>(w, kScreenW);
	_h = MIN<int>(h, kScreenH);
	const int x = (kScreenW - _w) / 2;
	_rect = Common::Rect(x, 479 - _h, x + _w, 479);
	_pixels = (byte *)calloc(_w, _h);
	if (!_pixels)
		_w = _h = 0;
}

void QText::drawLut(uint16 c1, uint16 c2, uint16 c3) {
	if (!_pixels)
		return;
	VideoSystem *v = g_vm->videoSystem();
	bool seen = false;
	for (uint i = 0; i < v->rects().size() && !seen; ++i)
		seen = v->rects()[i].intersects(_rect);
	if (!seen)
		return;
	const byte lut[4] = {0, v->findColor(c1), v->findColor(c2), v->findColor(c3)};
	v->blitTrans(_pixels, _w, Common::Rect(_w, _h), Common::Point(_rect.left, _rect.top), lut);
}

void QText::draw() {
	drawLut(_color, _outline, 0);
}

void QText::drawOutline() {
	for (int y = 0; y < _h; ++y) {
		byte *p = _pixels + y * _w;
		for (int x = 0; x < _w; ++x) {
			if (p[x])
				continue;
			if ((x > 0 && p[x - 1] == 1) || (x < _w - 1 && p[x + 1] == 1) ||
				(y > 0 && p[x - _w] == 1) || (y < _h - 1 && p[x + _w] == 1))
				p[x] = 2;
		}
	}
}

// (not in update(): a text made while the others are updated may miss its turn)
void QText::markShown() {
	if (_changed) {
		_changed = false;
		g_vm->videoSystem()->addDirtyRect(_rect);
	}
}

void QText::wrap(const Common::String &text, int maxWidth, const PetkaFont &font, Common::Array<Common::String> &lines, int &width) {
	const char *p = text.c_str(), *end = p + text.size();
	while (p < end) {
		// as many words as fit
		const char *q = p, *cut = nullptr;
		int w = 0, cutW = 0;
		while (q < end && *q != '\n' && *q != '\r') {
			if (*q == ' ') {
				cut = q;
				cutW = w;
			}
			const int cw = font.width(*q);
			if (w + cw > maxWidth && q > p)
				break;
			w += cw;
			++q;
		}
		if (q < end && *q != '\n' && *q != '\r' && cut && cut > p) {
			q = cut;
			w = cutW;
		}
		lines.push_back(Common::String(p, q));
		width = MAX(width, w);
		if (q < end && *q == '\r')
			++q;
		if (q < end && (*q == '\n' || *q == ' '))
			++q;
		p = q;
	}
}

int QText::drawText(int x, int y, int maxWidth, const Common::String &text, byte color, const PetkaFont &font) {
	Common::Array<Common::String> lines;
	int w = 0;
	wrap(text, maxWidth, font, lines, w);
	if (_pixels)
		for (uint i = 0; i < lines.size(); ++i)
			font.draw(_pixels, _w, _h, x, y + i * font.height, lines[i], color);
	return lines.size() * font.height;
}

QTextPhrase::QTextPhrase(const Common::String &text, uint16 textColor, uint16 outlineColor)
	: QText(text, textColor, outlineColor), _length(text.size()), _time(0) {}

void QTextPhrase::draw() {
	if (g_vm->getQSystem()->_panelInterface->showSubtitles())
		QText::draw();
}

void QTextPhrase::update(int time) {
	DialogInterface &dialog = g_vm->getQSystem()->_mainInterface->_dialog;
	_time += time;
	Sound *sound = dialog.findSound();
	// (dialog.next() deletes this phrase)
	if (sound) {
		if (!sound->isPlaying())
			dialog.next(-1);
	} else if (_time > _length * 30 + 1000 || !g_vm->getQSystem()->_panelInterface->showSubtitles()) {
		_time = 0;
		dialog.next(-1);
	}
}

void QTextPhrase::onClick(Common::Point p) {
	g_vm->getQSystem()->_mainInterface->_dialog.next(-1);
}

const int kDescriptionId = 6008;

QTextDescription::QTextDescription(const Common::String &desc, uint32 frame) : _frame(frame) {
	_z = 999;
	create(438, 101);
	drawText(0, 0, _w, desc, 1, kFontSmall);
	_rect = Common::Rect(160, 275, 160 + _w, 275 + _h);
	g_vm->videoSystem()->makeAllDirty();
}

void QTextDescription::onClick(Common::Point p) {
	g_vm->getQSystem()->_mainInterface->removeTextDescription();
}

void QTextDescription::draw() {
	FlicDecoder *flc = g_vm->resMgr()->getFlic(kDescriptionId);
	if (flc) {
		flc->setFrame(_frame);
		g_vm->videoSystem()->draw(*flc, Common::Point(0, 0));
	}
	drawLut(0, 0, 0);
}

QTextChoice::QTextChoice(const Common::Array<Common::String> &choices, uint16 color, uint16 selectedColor)
	: _choices(choices), _activeChoice(0xFFFF), _selectedColor(selectedColor) {
	_color = color;
	_outline = makeColor(0xA, 0xA, 0xA);

	int w = 0, y = kMargin;
	_rects.resize(choices.size());
	for (uint i = 0; i < _choices.size(); ++i) {
		Common::Array<Common::String> lines;
		wrap(_choices[i], kTextWidth, kFontText, lines, w);
		_rects[i] = Common::Rect(0, y, 0, y + lines.size() * kFontText.height);
		y = _rects[i].bottom;
	}
	create(w + 2 * kMargin, y + kMargin);
	for (uint i = 0; i < _rects.size(); ++i)
		_rects[i].right = _w;
	render();
}

void QTextChoice::render() {
	if (!_pixels)
		return;
	memset(_pixels, 0, _w * _h);
	for (uint i = 0; i < _choices.size(); ++i)
		drawText(kMargin, _rects[i].top, kTextWidth, _choices[i], 1, kFontText);
	drawOutline();
	if (_activeChoice < _rects.size()) {
		const Common::Rect &r = _rects[_activeChoice];
		for (byte *p = _pixels + r.top * _w, *e = _pixels + MIN<int>(r.bottom, _h) * _w; p < e; ++p)
			if (*p == 1)
				*p = 3;
	}
	_changed = true;
}

void QTextChoice::draw() {
	drawLut(_color, _outline, _selectedColor);
}

void QTextChoice::onMouseMove(Common::Point p) {
	p.x = p.x - _rect.left - g_vm->getQSystem()->_xOffset;
	p.y = p.y - _rect.top;
	uint newChoice;
	for (newChoice = 0; newChoice < _rects.size(); ++newChoice)
		if (_rects[newChoice].contains(p))
			break;

	if (newChoice != _activeChoice) {
		_activeChoice = newChoice;
		render();
	}
}

void QTextChoice::onClick(Common::Point p) {
	if (_activeChoice < _choices.size())
		g_vm->getQSystem()->_mainInterface->_dialog.next(_activeChoice);
}

} // End of namespace Petka
