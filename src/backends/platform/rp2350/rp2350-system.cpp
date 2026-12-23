/*
 * FRANK Quest
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 *
 * Derived from Cabal (https://github.com/project-cabal/cabal).
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The RP2350 OSystem, on frank-sdk (src/platform):
 *   - the game's screen is a surface in the game's heap; updateScreen()
 *     composes it (letterboxed in 320x240, shaken, the cursor and the frame
 *     counter on top) into the hidden SRAM frame buffer and asks for a flip
 *     at the next vblank, with the palette if it changed; a frame with
 *     nothing new is not composed at all;
 *   - the mixer runs on core 1 (fq_sound.c), so the mutexes work across
 *     the cores (fq_lock.c);
 *   - events come from fq_input (keyboards, mice, pads, the console) with
 *     HID usages turned into ScummVM key codes; F12 opens the menu over
 *     the paused game (src/ui/quest_ui.cpp) and F11 the game list (Esc goes
 *     back to the game); Ctrl+Alt+Del leaves for the list.
 */

#include "backends/platform/rp2350/rp2350-system.h"

#include "audio/mixer_intern.h"
#include "backends/audiocd/rp2350/rp2350-audiocd.h"
#include "backends/events/default/default-events.h"
#include "backends/fs/rp2350/rp2350-fs-factory.h"
#include "backends/saves/default/default-saves.h"
#include "backends/timer/default/default-timer.h"
#include "common/config-manager.h"
#include "engines/engine.h"


extern "C" bool fq_perf_log;
bool fq_perf_log;   // "~C perf log~"
extern "C" {
#include "font6x8.h"
#include "fq_platform.h"
#include "quest_ui.h"
#include "frank/platform.h"
#include "pico/mutex.h"
#include "pico/stdlib.h"
}

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static OSystem_RP2350 *s_osys;
// core 0's time in delayMillis (idle) and the frame rate, for the overlay
// and the console's "perf"
static uint32 s_idleUs, s_idlePct;
static uint32 s_lastFps;

static const OSystem::GraphicsMode s_supportedGraphicsModes[] = {
	{"1x", "Normal", 1},
	{0, 0, 0}
};

struct FreeDeleter {
	void operator()(byte *p) { free(p); }
};

// bytes after the screen's pixels, filled with a pattern
#define SCREEN_GUARD 4096
#ifndef FQ_SCREEN_IN_SRAM
#define FQ_SCREEN_IN_SRAM 1
#endif

#define MAX_CURSOR 80
static uint8 s_cursorData[MAX_CURSOR * MAX_CURSOR];

/* core 1: the mixer's callback (fq_sound.c) */
static void mixer_cb(void *ctx, int16_t *stereo, int frames) {
	static_cast<Audio::MixerImpl *>(ctx)->mixCallback((byte *)stereo, (uint)frames * 4);
}

/* "~C perf~": the frame rate, core 0's idle time, core 1's in the mixer */
extern "C" void fq_osys_perf(void) {
	printf("perf: %u fps, core 0 idle %u%%, mixer %u%% of core 1\n", (unsigned)s_lastFps, (unsigned)s_idlePct,
	       (unsigned)fq_sound_busy_pct());
}

extern "C" void fq_osys_redraw(void) {
	if (s_osys) s_osys->redraw();
}

OSystem_RP2350::OSystem_RP2350()
	: _screenWidth(320), _screenHeight(200), _shakeOffset(0), _overlayVisible(false),
	  _cursorPaletteEnabled(false), _dirty(true), _mouseX(160), _mouseY(100), _mouseVisible(false),
	  _mixer(nullptr), _quitRequested(false), _toLauncher(false), _fpsT0(0), _fpsFrames(0), _fps(0), _fpsShown(false), _big(false), _frameShown(false), _bigY0(480), _bigY1(0) {
	memset(_buf, 0, sizeof(_buf));
	memset(_spanX0, 0, sizeof(_spanX0));
	memset(_spanX1, 0, sizeof(_spanX1));
	_buf[0].full = _buf[1].full = true;
	memset(&_cursor, 0, sizeof(_cursor));
	memset(_palette, 0, sizeof(_palette));
	memset(_cursorPalette, 0, sizeof(_cursorPalette));
	s_osys = this;
}

OSystem_RP2350::~OSystem_RP2350() {
	// The mixer first: core 1 may be inside its callback.
	fq_sound_set_mixer(nullptr, nullptr);
	delete _mixer;
	_mixer = nullptr;
	_screen.reset();
	setBig(false);

	// Subsystems that lock through our virtual mutex methods go while our
	// vtable is still active (~OSystem would reach the pure virtuals).
	delete _timerManager;
	_timerManager = nullptr;
	delete _eventManager;
	_eventManager = nullptr;
	delete _savefileManager;
	_savefileManager = nullptr;
	delete _audiocdManager;
	_audiocdManager = nullptr;
	// _fsFactory is the RP2350FilesystemFactory singleton, not ours to delete.
	_fsFactory = nullptr;
	if (s_osys == this) s_osys = nullptr;
}

void OSystem_RP2350::initBackend() {
	_fsFactory = &RP2350FilesystemFactory::instance();
	_eventManager = new DefaultEventManager(this);
	_timerManager = new DefaultTimerManager();
	_mixer = new Audio::MixerImpl(this, fq_sound_rate());
	_mixer->setReady(true);
	fq_sound_set_mixer(mixer_cb, _mixer);
	_audiocdManager = new RP2350AudioCDManager();
	_savefileManager = new DefaultSaveFileManager("/quest/saves");
	OSystem::initBackend();
}

bool OSystem_RP2350::hasFeature(Feature f) {
	return f == kFeatureCursorPalette;
}

void OSystem_RP2350::setFeatureState(Feature f, bool enable) {
	if (f == kFeatureCursorPalette) _cursorPaletteEnabled = enable;
}

bool OSystem_RP2350::getFeatureState(Feature f) {
	return f == kFeatureCursorPalette && _cursorPaletteEnabled;
}

const OSystem::GraphicsMode *OSystem_RP2350::getSupportedGraphicsModes() const { return s_supportedGraphicsModes; }
int OSystem_RP2350::getDefaultGraphicsMode() const { return 1; }
bool OSystem_RP2350::setGraphicsMode(int mode) { return true; }
int OSystem_RP2350::getGraphicsMode() const { return 1; }

// 640x480 games: the frame on screen takes the whole of fq_block (the two
// 320x240 buffers, and the block's heap with the game's screen), the game's
// screen is in PSRAM
void OSystem_RP2350::setBig(bool on) {
	if (on == _big) return;
	if (on) fq_heap_big(true);
	if (!fq_video_big(on)) printf("OSystem: no 640x480 on this output\n");
	memset(fq_block, 0, 2 * FQ_W * FQ_H);
	if (on) memset(fq_block, 0, FQ_UI_W * FQ_UI_H);
	else fq_heap_big(false);
	_big = on;
}

void OSystem_RP2350::initSize(uint width, uint height, const Graphics::PixelFormat *format) {
	printf("OSystem: initSize(%u, %u)\n", width, height);
	_screenWidth = width;
	_screenHeight = height;
	// the screen in SRAM where it fits: the engines' copies into it and the
	// compose out of it run many times faster than in PSRAM
	_screen.reset();
	setBig(width > FQ_W || height > FQ_H);
	byte *px = FQ_SCREEN_IN_SRAM && !_big ? (byte *)fq_sram_malloc(width * height + SCREEN_GUARD) : nullptr;
	if (!px) px = (byte *)malloc(width * height + SCREEN_GUARD);
	if (px) {
		memset(px, 0, width * height);
		memset(px + width * height, 0xA5, SCREEN_GUARD);
	}
	_screen.reset(width, height, width, px, Graphics::PixelFormat::createFormatCLUT8(), FreeDeleter());
	printf("OSystem: screen %ux%u in %s\n", width, height, (uintptr_t)px >= 0x20000000u ? "SRAM" : "PSRAM");
	fq_input_set_bounds(width, height);
	// the pointer in the middle, as a DOS mouse driver has it: at 0,0 Sierra's
	// games open their icon bar and wait in it (Space Quest IV's start)
	_mouseX = width / 2;
	_mouseY = height / 2;
	fq_input_center();
	if (!_big) fq_video_game_rows((FQ_H - (int)height) / 2, (int)height);
	markFull();
}

int16 OSystem_RP2350::getHeight() { return _screenHeight; }
int16 OSystem_RP2350::getWidth() { return _screenWidth; }
PaletteManager *OSystem_RP2350::getPaletteManager() { return this; }

void OSystem_RP2350::setPalette(const byte *colors, uint start, uint num) {
	if (start + num > 256) num = 256 - start;
	memcpy(_palette + start * 3, colors, num * 3);
	_dirty = true;
}

void OSystem_RP2350::grabPalette(byte *colors, uint start, uint num) {
	if (start + num > 256) num = 256 - start;
	memcpy(colors, _palette + start * 3, num * 3);
}

void OSystem_RP2350::setCursorPalette(const byte *colors, uint start, uint num) {
	if (start + num > 256) num = 256 - start;
	memcpy(_cursorPalette + start * 3, colors, num * 3);
	_cursorPaletteEnabled = true;
	_dirty = true;
}

void OSystem_RP2350::copyRectToScreen(const void *buf, int pitch, int x, int y, int w, int h) {
	if (!_screen.getPixels()) return;
	if (x < 0) { w += x; buf = (const byte *)buf - x; x = 0; }
	if (y < 0) { h += y; buf = (const byte *)buf - y * pitch; y = 0; }
	if (x + w > _screenWidth) w = _screenWidth - x;
	if (y + h > _screenHeight) h = _screenHeight - y;
	if (w <= 0 || h <= 0) return;
	if (_frameShown) {
		_frameShown = false;
		if (w < _screenWidth || h < _screenHeight) memcpy(_screen.getPixels(), fq_block, FQ_UI_W * FQ_UI_H);
	}
	const byte *src = (const byte *)buf;
	byte *dst = (byte *)_screen.getBasePtr(x, y);
	for (int row = 0; row < h; row++) {
		memcpy(dst, src, w);
		src += pitch;
		dst += _screen.getPitch();
	}
	if (_big) markSpan(x, y, x + w, y + h);
	else markRows(y, y + h);
}

Graphics::Surface *OSystem_RP2350::lockScreen() {
	if (_frameShown && _screen.getPixels()) memcpy(_screen.getPixels(), fq_block, FQ_UI_W * FQ_UI_H);
	_frameShown = false;
	markRows(0, _screenHeight);
	return &_screen;
}

void OSystem_RP2350::unlockScreen() {}

void OSystem_RP2350::fillScreen(uint32 col) {
	if (_screen.getPixels()) memset(_screen.getPixels(), col, _screen.getPitch() * _screen.getHeight());
	markRows(0, _screenHeight);
}

/* the frame counter: digits in the game's nearest white on its nearest black */
static uint8 nearest(const byte *pal, int r, int g, int b) {
	int best = 0, bd = 1 << 30;
	for (int i = 0; i < 256; i++) {
		const int dr = pal[i * 3] - r, dg = pal[i * 3 + 1] - g, db = pal[i * 3 + 2] - b;
		const int d = dr * dr + dg * dg + db * db;
		if (d < bd) {
			bd = d;
			best = i;
		}
	}
	return (uint8)best;
}

static void fps_text(uint8 *fb, int stride, const char *s, uint8 fg, uint8 bg) {
	const int n = (int)strlen(s), x0 = stride - n * 6 - 2;
	for (int y = 0; y < 10; y++) memset(fb + y * stride + x0 - 1, bg, n * 6 + 3);
	for (int i = 0; i < n; i++) {
		const unsigned c = (unsigned char)s[i];
		const uint8_t *g = font6x8[(c >= 32 && c < 127 ? c : '?') - 32];
		for (int r = 0; r < 8; r++)
			for (int k = 0; k < 6; k++)
				if (g[r] & (0x80 >> k)) fb[(r + 1) * stride + x0 + i * 6 + k] = fg;
	}
}

void OSystem_RP2350::markSpan(int x0, int y0, int x1, int y1) {
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > _screenWidth) x1 = _screenWidth;
	if (y1 > _screenHeight) y1 = _screenHeight;
	if (y1 > 480) y1 = 480;
	if (x0 >= x1 || y0 >= y1) return;
	for (int y = y0; y < y1; y++) {
		if (_spanX0[y] >= _spanX1[y]) {
			_spanX0[y] = x0;
			_spanX1[y] = x1;
		} else {
			if (x0 < _spanX0[y]) _spanX0[y] = x0;
			if (x1 > _spanX1[y]) _spanX1[y] = x1;
		}
	}
	if (y0 < _bigY0) _bigY0 = y0;
	if (y1 > _bigY1) _bigY1 = y1;
	_dirty = true;
}

void OSystem_RP2350::markRows(int y0, int y1) {
	if (_big) {
		markSpan(0, y0, _screenWidth, y1);
		return;
	}
	for (int i = 0; i < 2; i++) {
		BufState &b = _buf[i];
		if (b.y0 >= b.y1) {
			b.y0 = y0;
			b.y1 = y1;
		} else {
			if (y0 < b.y0) b.y0 = y0;
			if (y1 > b.y1) b.y1 = y1;
		}
	}
	_dirty = true;
}

void OSystem_RP2350::markFull() {
	_buf[0].full = _buf[1].full = true;
	_dirty = true;
}

/* Into the hidden buffer: the game's rows that changed since that buffer
 * was last composed (and the rows its old cursor covered), the cursor, the
 * frame counter; then the flip, with the palette. A buffer that needs
 * everything gets the borders too. */
void OSystem_RP2350::showFps(uint8 *fb, int stride) {
	static uint8 fg, bg;
	static uint32 palHash = 0xFFFFFFFF;
	uint32 hsh = 0;
	for (int i = 0; i < 768; i += 7) hsh = hsh * 31 + _palette[i];
	if (hsh != palHash) {
		palHash = hsh;
		fg = nearest(_palette, 255, 255, 255);
		bg = nearest(_palette, 0, 0, 0);
	}
	char s[24];
	snprintf(s, sizeof(s), "%u FPS i%u s%u", (unsigned)_fps, (unsigned)s_idlePct, (unsigned)fq_sound_busy_pct());
	fps_text(fb, stride, s, fg, bg);
}

/* A 640x480 game: the changed spans (and what the old cursor covered) into
 * the frame on screen, ahead of the beam or behind it, then the cursor */
void OSystem_RP2350::composeBig() {
	const int W = FQ_UI_W, H = FQ_UI_H;
	const int w = _screenWidth > W ? W : _screenWidth, h = _screenHeight > H ? H : _screenHeight;
	const int x0 = (W - w) / 2, y0 = (H - h) / 2;
	if (_buf[0].full) {
		_buf[0].full = _buf[1].full = false;
		for (int y = 0; y < H; y++)
			if (y < y0 || y >= y0 + h) memset(fq_block + y * W, 0, W);
		markSpan(0, 0, w, h);
	}
	if (!_bigCursor.isEmpty()) markSpan(_bigCursor.left, _bigCursor.top, _bigCursor.right, _bigCursor.bottom);
	_bigCursor = Common::Rect();
	if (_fpsShown && !fq_cfg.show_fps) markSpan(0, 0, w, 10);
	if (_mouseVisible && _cursor.w > 0 && _cursor.h > 0) {
		const int cx = _mouseX - _cursor.hotX, cy = _mouseY - _cursor.hotY;
		_bigCursor = Common::Rect(cx, cy, cx + _cursor.w, cy + _cursor.h);
		_bigCursor.clip(Common::Rect(0, 0, w, h));
		if (_bigCursor.isEmpty()) _bigCursor = Common::Rect();
	}
	int r0 = _bigY0, r1 = _bigY1;
	if (!_bigCursor.isEmpty()) {
		if (_bigCursor.top < r0) r0 = _bigCursor.top;
		if (_bigCursor.bottom > r1) r1 = _bigCursor.bottom;
	}
	fq_video_set_palette(_palette);
	fq_video_big_palette();
	if (r0 < r1) {
		const uint32_t tw = time_us_32();
		fq_video_big_wait(y0 + r0, y0 + r1);
		s_idleUs += time_us_32() - tw;
	}
	const uint8 key = (uint8)_cursor.keycolor;
	for (int y = r0; y < r1; y++) {
		uint8 *d = fq_block + (y0 + y) * W + x0;
		if (_spanX0[y] < _spanX1[y]) {
			memcpy(d + _spanX0[y], _screen.getBasePtr(_spanX0[y], y), _spanX1[y] - _spanX0[y]);
			_spanX0[y] = _spanX1[y] = 0;
		}
		if (y >= _bigCursor.top && y < _bigCursor.bottom) {   // with its row: no flicker
			const uint8 *c = s_cursorData + (y - (_mouseY - _cursor.hotY)) * _cursor.w - (_mouseX - _cursor.hotX);
			for (int x = _bigCursor.left; x < _bigCursor.right; x++)
				if (c[x] != key) d[x] = c[x];
		}
	}
	_bigY0 = H;
	_bigY1 = 0;
	_fpsShown = fq_cfg.show_fps != 0;
	if (_fpsShown) showFps(fq_block, W);
}

/* A video's frame, without a copy in _screen. The first thing drawn after it
 * takes the output's picture back into _screen. */
bool OSystem_RP2350::showFrame(const byte *px, int pitch, int w, int h) {
	if (!_big || w != FQ_UI_W || h != FQ_UI_H || _screenWidth != w || _screenHeight != h || _mouseVisible) return false;
	fq_video_set_palette(_palette);
	fq_video_big_palette();
	const uint32_t tw = time_us_32();
	fq_video_big_wait(0, h);
	s_idleUs += time_us_32() - tw;
	if (pitch == FQ_UI_W) memcpy(fq_block, px, FQ_UI_W * FQ_UI_H);
	else for (int y = 0; y < h; y++) memcpy(fq_block + y * FQ_UI_W, px + y * pitch, w);
	_fpsShown = fq_cfg.show_fps != 0;
	if (_fpsShown) showFps(fq_block, FQ_UI_W);
	_frameShown = true;
	_bigCursor = Common::Rect();
	_fpsFrames++;
	return true;
}

void OSystem_RP2350::compose() {
	if (_big) {
		composeBig();
		return;
	}
	const uint32 tw = time_us_32();
	uint8 *fb = fq_video_back();   // waits for a flip still pending: idle time too
	s_idleUs += time_us_32() - tw;
	BufState &bs = _buf[fb < fq_video_front() ? 0 : 1];   // fq_video.c's buffers, by address
	const int w = _screenWidth > FQ_W ? FQ_W : _screenWidth;
	const int h = _screenHeight > FQ_H ? FQ_H : _screenHeight;
	const int x0 = (FQ_W - w) / 2;
	const int y0 = (FQ_H - h) / 2 + _shakeOffset;   // the game's row 0 in the buffer
	const int pitch = _screen.getPitch();
	// the game's rows to copy
	int r0, r1;
	if (bs.full) {
		r0 = 0;
		r1 = h;
		for (int y = 0; y < FQ_H; y++)
			if (y < y0 || y >= y0 + h) memset(fb + y * FQ_W, 0, FQ_W);
	} else {
		r0 = bs.y0;
		r1 = bs.y1;
		if (bs.curY0 < bs.curY1) {   // the old cursor's rows
			const int c0 = bs.curY0 - y0, c1 = bs.curY1 - y0;
			if (r0 >= r1) {
				r0 = c0;
				r1 = c1;
			} else {
				if (c0 < r0) r0 = c0;
				if (c1 > r1) r1 = c1;
			}
		}
		if (fq_cfg.show_fps || _fpsShown) {   // the counter's rows
			if (r0 >= r1 || -y0 < r0) r0 = -y0;
			if (r1 < 10 - y0) r1 = 10 - y0;
		}
		if (y0 > 0 && (fq_cfg.show_fps || _fpsShown)) memset(fb, 0, (y0 < 10 ? y0 : 10) * FQ_W);
	}
	if (r0 < 0) r0 = 0;
	if (r0 < -y0) r0 = -y0;
	if (r1 > h) r1 = h;
	if (r1 > FQ_H - y0) r1 = FQ_H - y0;
	const byte *src = (const byte *)_screen.getPixels();
	if (src && r1 > r0) {
		const byte *s = src + r0 * pitch;
		uint8 *dst = fb + (y0 + r0) * FQ_W;
		if (w == FQ_W && pitch == FQ_W) {
			memcpy(dst, s, (r1 - r0) * FQ_W);
		} else {
			for (int r = r0; r < r1; r++, s += pitch, dst += FQ_W) {
				if (bs.full && x0) memset(dst, 0, x0);
				memcpy(dst + x0, s, w);
				if (bs.full && x0 + w < FQ_W) memset(dst + x0 + w, 0, FQ_W - x0 - w);
			}
		}
	}
	bs.y0 = bs.y1 = 0;
	bs.full = false;
	// the cursor
	bs.curY0 = bs.curY1 = 0;
	if (_mouseVisible && _cursor.w > 0 && _cursor.h > 0) {
		const int cx = x0 + _mouseX - _cursor.hotX, cy = y0 + _mouseY - _cursor.hotY;
		const uint8 key = (uint8)_cursor.keycolor;
		// within the picture only: the borders are not composed again, a
		// cursor left there stayed (Full Throttle's at the top edge)
		const int py0 = y0 < 0 ? 0 : y0, py1 = y0 + h > FQ_H ? FQ_H : y0 + h;
		for (int r = 0; r < _cursor.h; r++) {
			const int yy = cy + r;
			if (yy < py0 || yy >= py1) continue;
			const uint8 *c = s_cursorData + r * _cursor.w;
			uint8 *d = fb + yy * FQ_W;
			for (int k = 0; k < _cursor.w; k++) {
				const int xx = cx + k;
				if (c[k] != key && xx >= x0 && xx < x0 + w) d[xx] = c[k];
			}
		}
		bs.curY0 = cy < py0 ? py0 : cy;
		bs.curY1 = cy + _cursor.h > py1 ? py1 : cy + _cursor.h;
	}
	_fpsShown = fq_cfg.show_fps != 0;
	if (fq_cfg.show_fps) {
		showFps(fb, FQ_W);
	}
	fq_video_set_palette(_palette);
	fq_video_flip();
}

void OSystem_RP2350::updateScreen() {
	runTimers();
	{	// an engine writing past its screen: found at once, and kept from the rest of SRAM
		const byte *g = (const byte *)_screen.getPixels();
		if (g) {
			g += _screenWidth * _screenHeight;
			for (int i = 0; i < SCREEN_GUARD; i++)
				if (g[i] != 0xA5) {
					printf("*** OSystem: the screen was written past its end (+%d)\n", i);
					memset((byte *)g, 0xA5, SCREEN_GUARD);
					break;
				}
		}
	}
	const uint32 now = getMillis();
	if (now - _fpsT0 >= 1000) {
		const bool changed = _fps != _fpsFrames;
		_fps = _fpsFrames;
		s_lastFps = _fps;
		_fpsFrames = 0;
		s_idlePct = (uint32)(s_idleUs / ((now - _fpsT0) * 10));
		s_idleUs = 0;
		_fpsT0 = now;
		if (fq_perf_log) printf("PERF %u fps idle %u mix %u\n", (unsigned)_fps, (unsigned)s_idlePct, (unsigned)fq_sound_busy_pct());
		if (fq_cfg.show_fps && changed) _dirty = true;
	}
	if (!_dirty) return;
	_dirty = false;
	_fpsFrames++;
	compose();
}

bool fq_osys_show_frame(const byte *px, int pitch, int w, int h) {
	return static_cast<OSystem_RP2350 *>(g_system)->showFrame(px, pitch, w, h);
}

void OSystem_RP2350::redraw() {
	if (_frameShown && _screen.getPixels()) {	// the menus gave the output's picture back
		_frameShown = false;
		memcpy(_screen.getPixels(), fq_block, FQ_UI_W * FQ_UI_H);
	}
	markFull();
	compose();
	_dirty = false;
}

void OSystem_RP2350::setShakePos(int shakeOffset) {
	if (_shakeOffset != shakeOffset) markFull();
	_shakeOffset = shakeOffset;
}

// The overlay (ScummVM's GUI) is not built (DISABLE_GUI): the screen stands in.
void OSystem_RP2350::showOverlay() { _overlayVisible = true; }
void OSystem_RP2350::hideOverlay() { _overlayVisible = false; }
Graphics::PixelFormat OSystem_RP2350::getOverlayFormat() const { return Graphics::PixelFormat::createFormatCLUT8(); }
void OSystem_RP2350::clearOverlay() {}
void OSystem_RP2350::grabOverlay(void *buf, int pitch) {
	if (!_screen.getPixels()) return;
	for (int y = 0; y < _screenHeight; y++)
		memcpy((byte *)buf + y * pitch, (const byte *)_screen.getBasePtr(0, y), _screenWidth);
}
void OSystem_RP2350::copyRectToOverlay(const void *buf, int pitch, int x, int y, int w, int h) {}
int16 OSystem_RP2350::getOverlayHeight() { return _screenHeight; }
int16 OSystem_RP2350::getOverlayWidth() { return _screenWidth; }

bool OSystem_RP2350::showMouse(bool visible) {
	const bool prev = _mouseVisible;
	if (prev != visible) _dirty = true;
	_mouseVisible = visible;
	return prev;
}

void OSystem_RP2350::warpMouse(int x, int y) {
	_mouseX = x;
	_mouseY = y;
	fq_input_warp(x, y);
	_dirty = true;
}

void OSystem_RP2350::setMouseCursor(const void *buf, uint w, uint h, int hotspotX, int hotspotY,
                                    uint32 keycolor, bool dontScale, const Graphics::PixelFormat *format) {
	const uint dw = w > MAX_CURSOR ? MAX_CURSOR : w, dh = h > MAX_CURSOR ? MAX_CURSOR : h;
	_cursor.w = dw;
	_cursor.h = dh;
	_cursor.hotX = hotspotX;
	_cursor.hotY = hotspotY;
	_cursor.keycolor = keycolor;
	if (buf) {
		for (uint y = 0; y < dh; y++) memcpy(s_cursorData + y * dw, (const byte *)buf + y * w, dw);
	} else {
		_cursor.w = _cursor.h = 0;
	}
	_dirty = true;
}

uint32 OSystem_RP2350::getMillis() {
	return (uint32)(time_us_64() / 1000);
}

void OSystem_RP2350::runTimers() {
	if (_timerManager) static_cast<DefaultTimerManager *>(_timerManager)->handler();
}

void OSystem_RP2350::delayMillis(uint msecs) {
	const uint64_t t0 = time_us_64();
	const uint64_t until = t0 + (uint64_t)msecs * 1000;
	for (;;) {
		fq_input_poll();   // the console, the watchdog, USB
		runTimers();
		const int64_t left = (int64_t)(until - time_us_64());
		if (left <= 0) break;
		sleep_us(left > 1000 ? 1000 : (uint64_t)left);
	}
	s_idleUs += (uint32)(time_us_64() - t0);
}

void OSystem_RP2350::getTimeAndDate(TimeDate &t) const {
	// No clock on the board: a wall clock from the boot.
	const uint32 secs = (uint32)(time_us_64() / 1000000);
	t.tm_sec = secs % 60;
	t.tm_min = (secs / 60) % 60;
	t.tm_hour = (secs / 3600) % 24;
	t.tm_mday = 1;
	t.tm_mon = 0;
	t.tm_year = 126;
	t.tm_wday = 0;
}

/* ---- events ---- */

static Common::KeyCode hid_keycode(uint8 hid, uint16 ascii) {
	if (hid >= 0x04 && hid <= 0x1D) return (Common::KeyCode)('a' + hid - 0x04);
	if (hid >= 0x1E && hid <= 0x26) return (Common::KeyCode)('1' + hid - 0x1E);
	if (hid >= 0x3A && hid <= 0x45) return (Common::KeyCode)(Common::KEYCODE_F1 + hid - 0x3A);
	if (hid >= 0x59 && hid <= 0x61) return (Common::KeyCode)(Common::KEYCODE_KP1 + hid - 0x59);
	switch (hid) {
	case 0x27: return Common::KEYCODE_0;
	case 0x28: return Common::KEYCODE_RETURN;
	case 0x29: return Common::KEYCODE_ESCAPE;
	case 0x2A: return Common::KEYCODE_BACKSPACE;
	case 0x2B: return Common::KEYCODE_TAB;
	case 0x2C: return Common::KEYCODE_SPACE;
	case 0x2D: return Common::KEYCODE_MINUS;
	case 0x2E: return Common::KEYCODE_EQUALS;
	case 0x2F: return Common::KEYCODE_LEFTBRACKET;
	case 0x30: return Common::KEYCODE_RIGHTBRACKET;
	case 0x31: return Common::KEYCODE_BACKSLASH;
	case 0x33: return Common::KEYCODE_SEMICOLON;
	case 0x34: return Common::KEYCODE_QUOTE;
	case 0x35: return Common::KEYCODE_BACKQUOTE;
	case 0x36: return Common::KEYCODE_COMMA;
	case 0x37: return Common::KEYCODE_PERIOD;
	case 0x38: return Common::KEYCODE_SLASH;
	case 0x39: return Common::KEYCODE_CAPSLOCK;
	case 0x46: return Common::KEYCODE_PRINT;
	case 0x47: return Common::KEYCODE_SCROLLOCK;
	case 0x48: return Common::KEYCODE_PAUSE;
	case 0x49: return Common::KEYCODE_INSERT;
	case 0x4A: return Common::KEYCODE_HOME;
	case 0x4B: return Common::KEYCODE_PAGEUP;
	case 0x4C: return Common::KEYCODE_DELETE;
	case 0x4D: return Common::KEYCODE_END;
	case 0x4E: return Common::KEYCODE_PAGEDOWN;
	case 0x4F: return Common::KEYCODE_RIGHT;
	case 0x50: return Common::KEYCODE_LEFT;
	case 0x51: return Common::KEYCODE_DOWN;
	case 0x52: return Common::KEYCODE_UP;
	case 0x53: return Common::KEYCODE_NUMLOCK;
	case 0x54: return Common::KEYCODE_KP_DIVIDE;
	case 0x55: return Common::KEYCODE_KP_MULTIPLY;
	case 0x56: return Common::KEYCODE_KP_MINUS;
	case 0x57: return Common::KEYCODE_KP_PLUS;
	case 0x58: return Common::KEYCODE_KP_ENTER;
	case 0x62: return Common::KEYCODE_KP0;
	case 0x63: return Common::KEYCODE_KP_PERIOD;
	case 0x65: return Common::KEYCODE_MENU;
	case 0xE0: return Common::KEYCODE_LCTRL;
	case 0xE1: return Common::KEYCODE_LSHIFT;
	case 0xE2: return Common::KEYCODE_LALT;
	case 0xE3: return Common::KEYCODE_LSUPER;
	case 0xE4: return Common::KEYCODE_RCTRL;
	case 0xE5: return Common::KEYCODE_RSHIFT;
	case 0xE6: return Common::KEYCODE_RALT;
	case 0xE7: return Common::KEYCODE_RSUPER;
	default: return ascii ? (Common::KeyCode)ascii : Common::KEYCODE_INVALID;
	}
}

bool OSystem_RP2350::pollEvent(Common::Event &event) {
	if (!_toLauncher && quest_ui_play_asked()) {
		_toLauncher = true;
		event.type = Common::EVENT_QUIT;
		return true;
	}
	runTimers();
	static uint8 swallowUp;   // F11/F12's own key-up
	fq_event_t ev;
	while (fq_input_next(&ev)) {
		event.mouse.x = _mouseX = ev.x;
		event.mouse.y = _mouseY = ev.y;
		switch (ev.type) {
		case FQ_EV_KEYDOWN:
		case FQ_EV_KEYUP: {
			const bool down = ev.type == FQ_EV_KEYDOWN;
			if (!down && ev.hid == swallowUp) {
				swallowUp = 0;
				continue;
			}
			const bool cad = down && (ev.mods & FQ_MOD_CTRL) && (ev.mods & FQ_MOD_ALT) &&
			                 (ev.hid == 0x4C || ev.hid == 0x63);
			if (cad) {
				swallowUp = ev.hid;
				printf("OSystem: back to the game list\n");
				_toLauncher = true;
				event.type = Common::EVENT_QUIT;
				return true;
			}
			if (down && (ev.hid == 0x44 || ev.hid == 0x45)) {
				// F12: the menu over the paused game; F11: straight to the
				// list. Another game chosen there quits this one for it.
				swallowUp = ev.hid;
				if (quest_ui_over_game(ev.hid == 0x44)) {
					printf("OSystem: to another game\n");
					_toLauncher = true;
					event.type = Common::EVENT_QUIT;
					return true;
				}
				continue;
			}
			event.type = down ? Common::EVENT_KEYDOWN : Common::EVENT_KEYUP;
			event.kbd.keycode = hid_keycode(ev.hid, ev.ascii);
			event.kbd.ascii = ev.ascii;
			event.kbd.flags = 0;
			if (ev.mods & FQ_MOD_SHIFT) event.kbd.flags |= Common::KBD_SHIFT;
			if (ev.mods & FQ_MOD_CTRL) event.kbd.flags |= Common::KBD_CTRL;
			if (ev.mods & FQ_MOD_ALT) event.kbd.flags |= Common::KBD_ALT;
			if (event.kbd.keycode == Common::KEYCODE_INVALID) continue;
			return true;
		}
		case FQ_EV_MOUSEMOVE:
			event.type = Common::EVENT_MOUSEMOVE;
			if (_mouseVisible) _dirty = true;
			return true;
		case FQ_EV_LDOWN: event.type = Common::EVENT_LBUTTONDOWN; return true;
		case FQ_EV_LUP: event.type = Common::EVENT_LBUTTONUP; return true;
		case FQ_EV_RDOWN: event.type = Common::EVENT_RBUTTONDOWN; return true;
		case FQ_EV_RUP: event.type = Common::EVENT_RBUTTONUP; return true;
		case FQ_EV_MDOWN: event.type = Common::EVENT_MBUTTONDOWN; return true;
		case FQ_EV_MUP: event.type = Common::EVENT_MBUTTONUP; return true;
		case FQ_EV_WHEELUP: event.type = Common::EVENT_WHEELUP; return true;
		case FQ_EV_WHEELDOWN: event.type = Common::EVENT_WHEELDOWN; return true;
		default: continue;
		}
	}
	if (_quitRequested) {
		_quitRequested = false;
		event.type = Common::EVENT_QUIT;
		return true;
	}
	return false;
}

/* ---- mutexes: the mixer runs on core 1 ----
 * fq_lock.c's locks, in SRAM: pico's mutexes mask interrupts while they
 * touch the mutex, and in PSRAM that touch could stall long enough for core
 * 1's video interrupt to come late and the HDMI chain to break. */

OSystem::MutexRef OSystem_RP2350::createMutex() {
	fq_rlock_t *m = (fq_rlock_t *)frank_sram_malloc(sizeof(fq_rlock_t));   // not the block's: a 640x480 game takes it
	if (!m) m = (fq_rlock_t *)malloc(sizeof(fq_rlock_t));
	if (m) fq_rlock_init(m);
	return reinterpret_cast<MutexRef>(m);
}

void OSystem_RP2350::lockMutex(MutexRef mutex) {
	if (mutex) fq_rlock_enter(reinterpret_cast<fq_rlock_t *>(mutex));
}

void OSystem_RP2350::unlockMutex(MutexRef mutex) {
	if (mutex) fq_rlock_exit(reinterpret_cast<fq_rlock_t *>(mutex));
}

void OSystem_RP2350::deleteMutex(MutexRef mutex) {
	free(reinterpret_cast<fq_rlock_t *>(mutex));
}

Audio::Mixer *OSystem_RP2350::getMixer() { return _mixer; }

void OSystem_RP2350::quit() { _quitRequested = true; }

void OSystem_RP2350::displayMessageOnOSD(const char *msg) { printf("OSD: %s\n", msg); }

void OSystem_RP2350::logMessage(LogMessageType::Type type, const char *message) { printf("%s", message); }
