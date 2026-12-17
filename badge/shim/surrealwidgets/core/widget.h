#pragma once
#include "canvas.h"
#include "../window/window.h"
class Widget
{
public:
	Widget(Widget* = nullptr, WidgetType = WidgetType::Child, RenderAPI = RenderAPI::Unspecified) { }
	virtual ~Widget() = default;
	int GetNativePixelWidth() const { return PixelWidth; }
	int GetNativePixelHeight() const { return PixelHeight; }
	double GetDpiScale() const { return 1.0; }
	void SetWindowTitle(const std::string&) { }
	void SetFrameGeometry(const Rect&) { }
	void ShowFullscreen() { }
	void ShowNormal() { }
	bool IsFullscreen() { return false; }
	void LockCursor() { }
	void UnlockCursor() { }
	std::string GetClipboardText() { return Clipboard; }
	void SetClipboardText(const std::string& text) { Clipboard = text; }
	std::string Clipboard;
	int PixelWidth = 400;
	int PixelHeight = 240;
protected:
	virtual void OnPaint(Canvas*) { }
	virtual bool OnMouseDown(const Point&, InputKey) { return false; }
	virtual bool OnMouseDoubleclick(const Point&, InputKey) { return false; }
	virtual bool OnMouseUp(const Point&, InputKey) { return false; }
	virtual bool OnMouseWheel(const Point&, InputKey) { return false; }
	virtual void OnMouseMove(const Point&) { }
	virtual void OnRawMouseMove(int, int) { }
	virtual void OnKeyChar(std::string) { }
	virtual void OnKeyDown(InputKey) { }
	virtual void OnKeyUp(InputKey) { }
	virtual void OnGeometryChanged() { }
	virtual void OnClose() { }
	virtual void OnSetFocus() { }
	virtual void OnLostFocus() { }
};
