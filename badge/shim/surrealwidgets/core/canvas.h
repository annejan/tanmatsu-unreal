#pragma once
#include "rect.h"
#include <memory>
#include <string>
class Colorf { public: float r = 0, g = 0, b = 0, a = 1; };
enum class ImageFormat { R8G8B8A8, B8G8R8A8 };
class CanvasTexture { public: virtual ~CanvasTexture() = default; int Width = 0; int Height = 0; };
class Canvas
{
public:
	virtual ~Canvas() = default;
	virtual void begin(const Colorf&) { }
	virtual void end() { }
	virtual void begin3d() { }
	virtual void end3d() { }
protected:
	virtual std::unique_ptr<CanvasTexture> createTexture(int, int, const void*, ImageFormat) { return {}; }
	virtual void drawLineAntialiased(float, float, float, float, Colorf) { }
	virtual void fillTile(float, float, float, float, Colorf) { }
	virtual void drawTile(CanvasTexture*, float, float, float, float, float, float, float, float, Colorf) { }
	virtual void drawGlyph(CanvasTexture*, float, float, float, float, float, float, float, float, Colorf) { }
};
