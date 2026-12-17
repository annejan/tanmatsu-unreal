#pragma once
// The badge's BspClipper: which pixels of the screen are still free while the BSP is walked from
// front to back. One bit for each pixel of the 400x240 screen, where upstream keeps lists of
// spans on 2048x1080. A pixel counts when its centre is inside, as in SoftRenderDevice.

#include "Math/vec.h"
#include <cmath>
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

	bool IsFull() const { return OpenTop >= OpenBottom; } // Nothing more can be visible

	// Is a ball outside of the view? Cheap: before the vertices of a surface are read.
	bool IsOutside(const vec3& center, float radius) const
	{
		const float w = RowW[0] * center.x + RowW[1] * center.y + RowW[2] * center.z + RowW[3];
		const float x = RowX[0] * center.x + RowX[1] * center.y + RowX[2] * center.z + RowX[3];
		if (w + std::fabs(x) < -radius * LengthX || w - std::fabs(x) < -radius * LengthX) return true;
		const float y = RowY[0] * center.x + RowY[1] * center.y + RowY[2] * center.z + RowY[3];
		return w - std::fabs(y) < -radius * LengthY;
	}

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
	void Shrink();
	bool DrawSpan(int y, int x0, int x1, bool solid, Array<PortalSpan>* spans);

	uint32_t Taken[ViewportHeight][Words];
	uint8_t FirstFree[ViewportHeight]; // All words before this one are taken
	int OpenTop = 0, OpenBottom = 0;   // All lines before and from these on are taken
	float RowX[4], RowY[4], RowW[4];   // Of ToProjection
	float LengthX = 0.0f, LengthY = 0.0f; // Of the normals of the planes at the sides, and at the top and bottom
	struct Extent { float X, Y, Z; };  // How far a box goes to both sides along a plane or an axis, for its half size
	Extent Sides[4], Near, AxisX, AxisY, AxisW; // Left, right, top, bottom
	mat4 ToProjection;
	vec4 PortalPlane = vec4(0.0f);
	bool HasPortalPlane = false;
};
