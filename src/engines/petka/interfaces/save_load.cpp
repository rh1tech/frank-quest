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

#include "graphics/surface.h"

#include "petka/font.h"
#include "petka/petka.h"
#include "petka/q_system.h"
#include "petka/q_manager.h"
#include "petka/video.h"
#include "petka/objects/object_cursor.h"
#include "petka/interfaces/save_load.h"

namespace Petka {

const uint kFirstSaveLoadPageId = 4990;

InterfaceSaveLoad::InterfaceSaveLoad() {
	_page = 0;
	_loadMode = false;

	_saveRects[0] = Common::Rect(43, 84, 151, 166);
	_saveRects[1] = Common::Rect(43, 209, 151, 291);
	_saveRects[2] = Common::Rect(43, 335, 151, 417);
	_saveRects[3] = Common::Rect(358, 75, 466, 157);
	_saveRects[4] = Common::Rect(360, 200, 468, 282);
	_saveRects[5] = Common::Rect(359, 325, 467, 407);
	_nextPageRect = Common::Rect(596, 403, 624, 431);
	_prevPageRect = Common::Rect(10, 414, 38, 442);
}

void InterfaceSaveLoad::start(int id) {
	QSystem *sys = g_vm->getQSystem();
	QManager *resMgr = g_vm->resMgr();
	QObjectBG *bg = (QObjectBG *)sys->findObject("SAVELOAD");

	_loadMode = (id == kLoadMode);

	_objs.push_back(bg);
	bg->_resourceId = kFirstSaveLoadPageId + _page + (_loadMode ? 0 : 5);

	resMgr->removeResource(bg->_resourceId);
	Background *bmp = resMgr->getBackground(bg->_resourceId);

	// the saves' pictures go into the background, in its colours
	int16 *cache = bmp ? (int16 *)malloc(4096 * sizeof(int16)) : nullptr;
	if (cache) {
		memset(cache, 0xFF, 4096 * sizeof(int16));
		const byte green = nearestColor(bmp->palette, 0, 0x7F, 0);
		for (int i = 0, j = _page * 6; i < 6; ++i, ++j) {
			SaveStateDescriptor save;
			if (!g_vm->querySave(j, save))
				continue;
			const Graphics::Surface *t = save.getThumbnail();
			const Common::Rect &r = _saveRects[i];
			if (t && t->getFormat().bytesPerPixel == 2) {
				for (int y = 0; y < r.height(); ++y) {
					const uint16 *src = (const uint16 *)t->getBasePtr(0, y * t->getHeight() / r.height());
					byte *dst = bmp->pixels + (r.top + y) * bmp->w + r.left;
					for (int x = 0; x < r.width(); ++x) {
						byte cr, cg, cb;
						t->getFormat().colorToRGB(src[x * t->getWidth() / r.width()], cr, cg, cb);
						int16 &c = cache[(cr >> 4) << 8 | (cg >> 4) << 4 | cb >> 4];
						if (c < 0)
							c = nearestColor(bmp->palette, cr, cg, cb);
						dst[x] = c;
					}
				}
			}
			kFontText.draw(bmp->pixels, bmp->w, bmp->h, r.left, r.bottom + 3, save.getSaveDate() + " " + save.getSaveTime(), green);
		}
		free(cache);
	}

	SubInterface::start(id);
}

void InterfaceSaveLoad::onLeftButtonDown(Common::Point p) {
	int index = findSaveLoadRectIndex(p);
	if (index == -1) {
		if (_prevPageRect.contains(p) && _page > 0) {
			_page--;
			stop();
			start(_loadMode ? kLoadMode : kSaveMode);
		} else if (_nextPageRect.contains(p) && _page < 2) {
			_page++;
			stop();
			start(_loadMode ? kLoadMode : kSaveMode);
		}
	} else {
		stop();
		_loadMode ? g_vm->loadGameState(_page * 6 + index) : g_vm->writeSave(_page * 6 + index, "");
	}
}

void InterfaceSaveLoad::onRightButtonDown(Common::Point p) {
	stop();
}

void InterfaceSaveLoad::onMouseMove(Common::Point p) {
	QObjectCursor *cursor = g_vm->getQSystem()->getCursor();
	cursor->_animate = findSaveLoadRectIndex(p) != -1 || _nextPageRect.contains(p) || _prevPageRect.contains(p);
	cursor->setPos(p, false);
}

int InterfaceSaveLoad::findSaveLoadRectIndex(Common::Point p) {
	for (uint i = 0; i < ARRAYSIZE(_saveRects); ++i) {
		if (_saveRects[i].contains(p)) {
			return i;
		}
	}
	return -1;
}

void InterfaceSaveLoad::saveScreen() {
	g_vm->takeThumbnail();
}

} // End of namespace Petka

