#include "Precomp.h"
#include "Render/BspClipper.h"
#include "Math/bbox.h"
#include <bit>
#include <cmath>
#include <cstring>

// The first pixel whose centre is at or after x
static inline int FirstPixel(float x)
{
#ifdef __riscv
	int i;
	asm("fcvt.w.s %0, %1, rup" : "=r"(i) : "f"(x - 0.5f));
	return i;
#else
	return (int)std::ceil(x - 0.5f);
#endif
}
static inline uint32_t MaskFrom(int bit) { return 0xffffffffu << bit; }        // bits bit..31
static inline uint32_t MaskTo(int bit) { return 0xffffffffu >> (31 - bit); }   // bits 0..bit

void BspClipper::Setup(const mat4& vertex_to_projection, const mat4&, const Array<PortalSpan>& portalSpans, const vec4& portalPlane)
{
	// The frames of this engine have ObjectToWorld = 1, so vertices are in the world, as the portal plane is
	ToProjection = vertex_to_projection;
	PortalPlane = portalPlane;
	HasPortalPlane = portalPlane.x != 0.0f || portalPlane.y != 0.0f || portalPlane.z != 0.0f;

	const bool portal = !portalSpans.empty();
	memset(Taken, portal ? 0xff : 0, sizeof(Taken));
	memset(FirstFree, 0, sizeof(FirstFree));
	for (const PortalSpan& s : portalSpans)
	{
		if (s.x0 >= s.x1) continue;
		int w0 = s.x0 >> 5, w1 = (s.x1 - 1) >> 5;
		for (int w = w0; w <= w1; w++)
		{
			uint32_t m = 0xffffffffu;
			if (w == w0) m &= MaskFrom(s.x0 & 31);
			if (w == w1) m &= MaskTo((s.x1 - 1) & 31);
			Taken[s.y][w] &= ~m;
		}
	}
	if (!portal && (ViewportWidth & 31))
		for (auto& row : Taken) row[Words - 1] = ~MaskTo((ViewportWidth - 1) & 31);

	OpenTop = 0; OpenBottom = ViewportHeight;
	if (portal)
	{
		for (int y = 0; y < ViewportHeight; y++)
			while (FirstFree[y] < Words && Taken[y][FirstFree[y]] == 0xffffffffu) FirstFree[y]++;
		Shrink();
	}

	const mat4& m = ToProjection;
	for (int i = 0; i < 4; i++) { RowX[i] = m[i * 4]; RowY[i] = m[i * 4 + 1]; RowW[i] = m[i * 4 + 3]; }
	auto extent = [&](const float* a, const float* b, float sign) { return Extent { std::fabs(a[0] + sign * b[0]), std::fabs(a[1] + sign * b[1]), std::fabs(a[2] + sign * b[2]) }; };
	auto length = [](const Extent& e) { return std::sqrt(e.X * e.X + e.Y * e.Y + e.Z * e.Z); };
	const float rowZ[3] = { m[2], m[6], m[10] };
	Sides[0] = extent(RowW, RowX, 1.0f); Sides[1] = extent(RowW, RowX, -1.0f);
	Sides[2] = extent(RowW, RowY, 1.0f); Sides[3] = extent(RowW, RowY, -1.0f);
	Near = extent(RowW, rowZ, 1.0f);
	AxisX = extent(RowX, RowX, 0.0f); AxisY = extent(RowY, RowY, 0.0f); AxisW = extent(RowW, RowW, 0.0f);
	LengthX = std::max(length(Sides[0]), length(Sides[1]));
	LengthY = std::max(length(Sides[2]), length(Sides[3]));
}

void BspClipper::Shrink()
{
	while (OpenTop < OpenBottom && FirstFree[OpenTop] == Words) OpenTop++;
	while (OpenTop < OpenBottom && FirstFree[OpenBottom - 1] == Words) OpenBottom--;
}

Array<PortalSpan> BspClipper::CheckPortal(const vec3* vertices, uint32_t count)
{
	Array<PortalSpan> spans;
	CheckSurface(vertices, count, true, &spans);
	return spans;
}

inline __attribute__((always_inline)) bool BspClipper::IsOpen(int y, int w0, uint32_t first, int w1, uint32_t last) const
{
	const int free = FirstFree[y];
	if (free > w1) return false;
	const uint32_t* row = Taken[y];
	if (w0 == w1) return (first & last & ~row[w0]) != 0;
	if (free <= w0 && (first & ~row[w0])) return true;
	for (int w = std::max(w0 + 1, free); w < w1; w++)
		if (row[w] != 0xffffffffu) return true;
	return (last & ~row[w1]) != 0;
}

bool BspClipper::DrawSpan(int y, int x0, int x1, bool solid, Array<PortalSpan>* spans)
{
	uint32_t* row = Taken[y];
	int w0 = x0 >> 5, w1 = (x1 - 1) >> 5;
	uint32_t first = MaskFrom(x0 & 31), last = MaskTo((x1 - 1) & 31);
	const int free = FirstFree[y];
	if (w0 < free)
	{
		if (w1 < free) return false;
		w0 = free;
		first = 0xffffffffu;
	}
	bool visible = false;
	int start = -1; // of the open run
	for (int w = w0; w <= w1; w++)
	{
		uint32_t m = 0xffffffffu;
		if (w == w0) m = first;
		if (w == w1) m &= last;
		uint32_t open = m & ~row[w];
		if (open)
		{
			visible = true;
			if (solid) row[w] |= m;
		}
		if (!spans) continue;

		// Runs of ones in 'open', joined over the words
		if (open == 0xffffffffu) { if (start < 0) start = w * 32; continue; }
		int bit = 0;
		uint32_t rest = open;
		while (bit < 32)
		{
			if (start < 0)
			{
				if (!rest) break;
				int n = std::countr_zero(rest);
				bit += n;
				rest >>= n;
				start = w * 32 + bit;
			}
			int n = rest == 0xffffffffu ? 32 : std::countr_zero(~rest);
			bit += n;
			if (bit >= 32) break; // Goes on in the next word
			rest >>= n;
			spans->push_back({ (int16_t)y, (int16_t)start, (int16_t)(w * 32 + bit) });
			start = -1;
		}
	}
	if (start >= 0)
		spans->push_back({ (int16_t)y, (int16_t)start, (int16_t)((w1 + 1) * 32) });
	if (solid && visible)
	{
		int f = free;
		while (f < Words && row[f] == 0xffffffffu) f++;
		FirstFree[y] = (uint8_t)f;
	}
	return visible;
}

bool BspClipper::CheckSurface(const vec3* vertices, uint32_t count, bool solid, Array<PortalSpan>* spans)
{
	if (count < 3 || IsFull()) return false;
	count = std::min<uint32_t>(count, MaxVerts - 8);
	numSurfs++;

	ClipVert buffer[2][MaxVerts];
	ClipVert* in = buffer[0];
	ClipVert* out = buffer[1];
	const mat4& m = ToProjection;
	unsigned any = 0, all = 0x3f;
	for (uint32_t i = 0; i < count; i++)
	{
		const vec3& p = vertices[i];
		ClipVert& v = in[i];
		v.x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
		v.y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
		v.z = m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14];
		v.w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
		v.d = HasPortalPlane ? PortalPlane.x * p.x + PortalPlane.y * p.y + PortalPlane.z * p.z + PortalPlane.w : 1.0f;
		unsigned code = (v.z < -v.w) | (v.x < -v.w) << 1 | (v.x > v.w) << 2 | (v.y < -v.w) << 3 | (v.y > v.w) << 4 | (v.d < 0.0f) << 5;
		any |= code;
		all &= code;
	}
	if (all) return false;

	int n = (int)count;
	for (int plane = 0; plane < 6; plane++)
	{
		if (!(any >> plane & 1)) continue;
		auto distance = [plane](const ClipVert& v)
		{
			switch (plane)
			{
			case 0: return v.w + v.z;
			case 1: return v.w + v.x;
			case 2: return v.w - v.x;
			case 3: return v.w + v.y;
			case 4: return v.w - v.y;
			default: return v.d;
			}
		};
		int k = 0;
		float d0 = distance(in[0]);
		const float first = d0;
		for (int i = 0; i < n && k < MaxVerts - 2; i++)
		{
			const ClipVert& a = in[i];
			const ClipVert& b = in[i + 1 == n ? 0 : i + 1];
			float d1 = i + 1 == n ? first : distance(b);
			if (d0 >= 0.0f) out[k++] = a;
			if ((d0 >= 0.0f) != (d1 >= 0.0f))
			{
				float t = d0 / (d0 - d1);
				out[k++] = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t, a.d + (b.d - a.d) * t };
			}
			d0 = d1;
		}
		n = k;
		if (n < 3) return false;
		std::swap(in, out);
	}

	const float halfWidth = ViewportWidth * 0.5f, halfHeight = ViewportHeight * 0.5f;
	float ymin = 1e9f, ymax = -1e9f;
	for (int i = 0; i < n; i++)
	{
		ClipVert& v = in[i];
		float iw = 1.0f / v.w;
		v.x = halfWidth + halfWidth * v.x * iw;
		v.y = halfHeight + halfHeight * v.y * iw;
		ymin = std::min(ymin, v.y);
		ymax = std::max(ymax, v.y);
	}
	const int top = std::max(FirstPixel(ymin), OpenTop), bottom = std::min(FirstPixel(ymax), OpenBottom);
	if (top >= bottom) return false;

	// The polygon is convex: the edges that go down are on one side, those that go up on the other
	int16_t sides[2][ViewportHeight];
	float area = 0.0f;
	for (int i = 0; i < n; i++)
	{
		const ClipVert* a = &in[i];
		const ClipVert* b = &in[i + 1 == n ? 0 : i + 1];
		area += a->x * b->y - b->x * a->y;
		const bool up = a->y > b->y;
		if (up) std::swap(a, b);
		const int y0 = std::max(FirstPixel(a->y), top), y1 = std::min(FirstPixel(b->y), bottom);
		if (y0 >= y1) continue;
		// 65536 is a pixel
		const float step = (b->x - a->x) / (b->y - a->y);
		unsigned x = (unsigned)(int)((a->x + step * (y0 + 0.5f - a->y)) * 65536.0f) + 32767;
		const unsigned s = (unsigned)(int)(step * 65536.0f);
		for (int16_t *p = &sides[up][y0], *end = &sides[up][y1]; p != end; p++, x += s) *p = (int16_t)((int)x >> 16);
	}

	const int16_t *left = sides[area > 0.0f], *right = sides[area <= 0.0f];
	bool visible = false;
	for (int y = top; y < bottom; y++)
	{
		const int x0 = std::max<int>(left[y], 0), x1 = std::min<int>(right[y], ViewportWidth);
		if (x0 >= x1 || !IsOpen(y, x0 >> 5, MaskFrom(x0 & 31), (x1 - 1) >> 5, MaskTo((x1 - 1) & 31))) continue;
		if (!solid && !spans) return true;
		visible |= DrawSpan(y, x0, x1, solid, spans);
	}
	if (solid && visible) Shrink();
	return visible;
}

bool BspClipper::IsAABBVisible(const BBox& box)
{
	if (IsFull() || (HasPortalPlane && FrustumPlanes::planeAABB(PortalPlane, box) == IntersectionTestResult::outside))
		return false;

	const float cx = (box.min.x + box.max.x) * 0.5f, cy = (box.min.y + box.max.y) * 0.5f, cz = (box.min.z + box.max.z) * 0.5f;
	const float sx = box.max.x - cx, sy = box.max.y - cy, sz = box.max.z - cz;
	auto at = [&](const float* row) { return row[0] * cx + row[1] * cy + row[2] * cz + row[3]; };
	auto size = [&](const Extent& e) { return e.X * sx + e.Y * sy + e.Z * sz; };
	const float w = at(RowW), x = at(RowX);
	if (w + x < -size(Sides[0]) || w - x < -size(Sides[1])) return false;
	const float y = at(RowY);
	if (w + y < -size(Sides[2]) || w - y < -size(Sides[3])) return false;
	const mat4& m = ToProjection;
	const float z = m[2] * cx + m[6] * cy + m[10] * cz + m[14];
	const float nearest = w - size(AxisW);
	if (w + z < size(Near) || nearest < 0.01f) return true; // Through the near plane

	// The box that the view sees: round the real one, so it can be visible when the real one is not
	const float close = 1.0f / nearest, far = 1.0f / (2.0f * w - nearest);
	const float ex = size(AxisX), ey = size(AxisY);
	const float halfWidth = ViewportWidth * 0.5f, halfHeight = ViewportHeight * 0.5f;
	auto low = [&](float v) { return std::max(v * (v < 0.0f ? close : far), -1.0f); };
	auto high = [&](float v) { return std::min(v * (v > 0.0f ? close : far), 1.0f); };
	// A little larger than the box: never lose a surface to rounding
	const int left = std::max((int)(halfWidth + halfWidth * low(x - ex) - 0.5f), 0);
	const int right = std::min((int)(halfWidth + halfWidth * high(x + ex) + 1.0f), (int)ViewportWidth);
	const int top = std::max((int)(halfHeight + halfHeight * low(y - ey) - 0.5f), OpenTop);
	const int bottom = std::min((int)(halfHeight + halfHeight * high(y + ey) + 1.0f), OpenBottom);
	if (left >= right) return false;
	const int w0 = left >> 5, w1 = (right - 1) >> 5;
	const uint32_t first = MaskFrom(left & 31), last = MaskTo((right - 1) & 31);
	for (int line = top; line < bottom; line++)
		if (IsOpen(line, w0, first, w1, last))
			return true;
	return false;
}
