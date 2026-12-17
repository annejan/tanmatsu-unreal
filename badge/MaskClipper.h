#pragma once
// The badge's BspClipper: which pixels of the screen are still free while the BSP is walked from
// front to back. One bit for each pixel of the 400x240 screen, where upstream keeps lists of
// spans on 2048x1080. A pixel counts when its centre is inside, as in SoftRenderDevice.

#include "Math/vec.h"
#include "Math/mat.h"

class BBox;

class PortalSpan
{
public:
	int16_t y;
	int16_t x0;
	int16_t x1;
};

class BspClipper
{
public:
	void Setup(const mat4& vertex_to_projection, const mat4& vertex_to_portal_plane, const Array<PortalSpan>& portalSpans, const vec4& portalPlane);

	// Is any pixel of the surface free? Adds the free spans to 'spans'. A solid surface takes them.
	bool CheckSurface(const vec3* vertices, uint32_t count, bool solid, Array<PortalSpan>* spans = nullptr);
	bool IsAABBVisible(const BBox& bbox);

	Array<PortalSpan> CheckPortal(const vec3* vertices, uint32_t count);

	int numDrawSpans = 0;
	int numSurfs = 0;
	int numTris = 0;

	static constexpr int ViewportWidth = 400;
	static constexpr int ViewportHeight = 240;

private:
	struct ClipVert { float x, y, z, w, d; };
	enum { Words = (ViewportWidth + 31) / 32, MaxVerts = 48 };

	bool IsOpen(int y, int w0, uint32_t first, int w1, uint32_t last) const;
	bool DrawSpan(int y, int x0, int x1, bool solid, Array<PortalSpan>* spans);

	uint32_t Taken[ViewportHeight][Words];
	uint8_t FirstFree[ViewportHeight]; // All words before this one are taken
	mat4 ToProjection;
	vec4 PortalPlane = vec4(0.0f);
	bool HasPortalPlane = false;
};
