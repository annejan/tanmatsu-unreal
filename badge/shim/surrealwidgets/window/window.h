#pragma once
// Stand-in for SurrealWidgets in the headless build: only the names the engine uses.
#include <cstdint>
enum class InputKey : uint32_t { None };
enum class RenderAPI { Unspecified, Bitmap, Vulkan, OpenGL, D3D11, D3D12, Metal };
enum class WidgetType { Child, Window, Popup };
