/*
 * FRANK Quest
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * https://github.com/rh1tech/frank-quest
 *
 * Derived from Cabal (https://github.com/project-cabal/cabal).
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The RP2350 OSystem, on frank-sdk (src/platform): the picture in SRAM frame
 * buffers flipped at vblank, the mixer on core 1, keyboards, mice and pads.
 */

#ifndef BACKENDS_PLATFORM_RP2350_SYSTEM_H
#define BACKENDS_PLATFORM_RP2350_SYSTEM_H

#include "common/rect.h"
#include "common/events.h"
#include "common/system.h"
#include "graphics/palette.h"
#include "graphics/surface.h"

namespace Audio {
class MixerImpl;
}

class OSystem_RP2350 : public OSystem, public Common::EventSource, public PaletteManager {
public:
	OSystem_RP2350();
	virtual ~OSystem_RP2350();

	virtual void initBackend();

	virtual bool hasFeature(Feature f);
	virtual void setFeatureState(Feature f, bool enable);
	virtual bool getFeatureState(Feature f);

	virtual const GraphicsMode *getSupportedGraphicsModes() const;
	virtual int getDefaultGraphicsMode() const;
	virtual bool setGraphicsMode(int mode);
	virtual int getGraphicsMode() const;
	virtual void initSize(uint width, uint height, const Graphics::PixelFormat *format = NULL);
	virtual int16 getHeight();
	virtual int16 getWidth();
	virtual PaletteManager *getPaletteManager();
	virtual void copyRectToScreen(const void *buf, int pitch, int x, int y, int w, int h);
	virtual Graphics::Surface *lockScreen();
	virtual void unlockScreen();
	virtual void fillScreen(uint32 col);
	virtual void updateScreen();
	virtual void setShakePos(int shakeOffset);

	virtual void setPalette(const byte *colors, uint start, uint num);
	virtual void grabPalette(byte *colors, uint start, uint num);

	virtual void showOverlay();
	virtual void hideOverlay();
	virtual Graphics::PixelFormat getOverlayFormat() const;
	virtual void clearOverlay();
	virtual void grabOverlay(void *buf, int pitch);
	virtual void copyRectToOverlay(const void *buf, int pitch, int x, int y, int w, int h);
	virtual int16 getOverlayHeight();
	virtual int16 getOverlayWidth();

	virtual bool showMouse(bool visible);
	virtual void warpMouse(int x, int y);
	virtual void setMouseCursor(const void *buf, uint w, uint h, int hotspotX, int hotspotY,
	                            uint32 keycolor, bool dontScale = false,
	                            const Graphics::PixelFormat *format = NULL);
	virtual void setCursorPalette(const byte *colors, uint start, uint num);

	virtual uint32 getMillis();
	virtual void delayMillis(uint msecs);
	virtual void getTimeAndDate(TimeDate &t) const;

	virtual MutexRef createMutex();
	virtual void lockMutex(MutexRef mutex);
	virtual void unlockMutex(MutexRef mutex);
	virtual void deleteMutex(MutexRef mutex);

	virtual Audio::Mixer *getMixer();

	virtual void quit();
	virtual void displayMessageOnOSD(const char *msg);
	virtual void logMessage(LogMessageType::Type type, const char *message);

	virtual bool pollEvent(Common::Event &event);

	/* the frame again (after the F12 window): the game's picture and palette */
	void redraw();
	/* F11, Ctrl+Alt+Del, the menu's "Game list": back to the launcher */
	bool launcherRequested() const { return _toLauncher; }

protected:
	Common::EventSource *getDefaultEventSource() { return this; }
	void compose();
	void runTimers();

	Graphics::Surface _screen;
	int _screenWidth, _screenHeight;
	int _shakeOffset;
	bool _overlayVisible;

	byte _palette[256 * 3];
	byte _cursorPalette[256 * 3];
	bool _cursorPaletteEnabled;
	bool _dirty;           // something to show since the last flip

	struct {
		int w, h, hotX, hotY;
		uint32 keycolor;
	} _cursor;
	int _mouseX, _mouseY;
	bool _mouseVisible;

	Audio::MixerImpl *_mixer;
	bool _quitRequested;
	bool _toLauncher;

	// the frame rate (the settings' "Show FPS")
	uint32 _fpsT0, _fpsFrames, _fps;

	// What each frame buffer lacks: the game's rows changed since it was
	// last composed (y0 >= y1: none), the rows its cursor covers, whether it
	// needs everything (the borders, after a shake, a mode change, the UI).
	struct BufState {
		int y0, y1;
		int curY0, curY1;
		bool full;
	} _buf[2];
	bool _fpsShown;
	// a 640x480 game (_big): the changed span of each of its rows, copied into
	// the one frame on screen
	bool _big;
	int16 _spanX0[480], _spanX1[480];
	int _bigY0, _bigY1;
	Common::Rect _bigCursor;
	void markSpan(int x0, int y0, int x1, int y1);
	void composeBig();
public:
	bool showFrame(const byte *px, int pitch, int w, int h);
private:
	bool _frameShown;	// the output is ahead of _screen
	void setBig(bool on);
	void showFps(uint8 *fb, int stride);
	void markRows(int y0, int y1);
	void markFull();
};

#endif // BACKENDS_PLATFORM_RP2350_SYSTEM_H
