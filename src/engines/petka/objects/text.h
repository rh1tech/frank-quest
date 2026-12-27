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

#ifndef PETKA_TEXT_H
#define PETKA_TEXT_H

#include "common/array.h"
#include "common/rect.h"
#include "common/str.h"

#include "petka/objects/object.h"

namespace Petka {

struct PetkaFont;

/* The texts, in the game's own code page (1251). Their pixels are 1 for the
 * letters, 2 for the outline, 3 for the chosen line; the colours are looked
 * up in the palette when they are drawn. */
class QText : public QVisibleObject {
public:
	QText(const Common::String &text, uint16 textColor, uint16 outlineColor);
	~QText() override;

	void draw() override;
	void markShown() override;
	const Common::Rect &getRect() const { return _rect; }

protected:
	QText();

	void create(int w, int h);
	void drawLut(uint16 c1, uint16 c2, uint16 c3);
	void drawOutline();
	int drawText(int x, int y, int maxWidth, const Common::String &text, byte color, const PetkaFont &font);
	static void wrap(const Common::String &text, int maxWidth, const PetkaFont &font, Common::Array<Common::String> &lines, int &width);

protected:
	Common::Rect _rect;
	byte *_pixels;
	int _w, _h;
	uint16 _color, _outline;
	bool _changed;
};

class QTextPhrase : public QText {
public:
	QTextPhrase(const Common::String &phrase, uint16 textColor, uint16 outlineColor);

	void draw() override;
	void update(int time) override;
	void onClick(Common::Point p) override;
	bool isInPoint(Common::Point p) override { return true; }

private:
	uint _length;
	uint _time;
};

class QTextDescription : public QText {
public:
	QTextDescription(const Common::String &desc, uint32 frame);

	void draw() override;
	void onClick(Common::Point p) override;
	bool isInPoint(Common::Point p) override { return true; }
	void update(int t) override {}

private:
	uint32 _frame;
};

class QTextChoice : public QText {
public:
	QTextChoice(const Common::Array<Common::String> &choices, uint16 color, uint16 selectedColor);

	void draw() override;
	void onMouseMove(Common::Point p) override;
	void onClick(Common::Point p) override;
	bool isInPoint(Common::Point p) override { return true; }

private:
	void render();

	Common::Array<Common::Rect> _rects;
	Common::Array<Common::String> _choices;
	uint _activeChoice;
	uint16 _selectedColor;
};

} // End of namespace Petka

#endif
