#include "Precomp.h"
#include "SoftRenderDevice.h"
#include "GameWindow.h"
#include "MipCache.h"
#include "BadgeStats.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include <cmath>
#include <cstdio>
#include <cstring>

RenderDevice::RenderDevice() { }
std::unique_ptr<RenderDevice> RenderDevice::Create(Widget* viewport, RenderAPI) { return std::make_unique<SoftRenderDevice>(viewport); }

// Texture coordinates wrap, so only the low 32 bits count. The P4 converts to 64 bits in software.
static inline int wrapToInt(float f) { return std::fabs(f) < 2147483000.0f ? (int)f : (int)(int64_t)f; }
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline uint16_t pack565(int r, int g, int b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

// 1/z as 16 bits: 65535 at z = 1. Larger is nearer.
static const float DepthScale = 65535.0f;

#ifdef ESP_PLATFORM
// Adds the time of a block to the pixel work. On the PC a reading is a system call: not there.
struct TimeRaster
{
	// Less the reads from the card in it
	long long& Sum; long long Start = BadgeInstructions() - MipCache::LoadTime;
	TimeRaster(long long& sum) : Sum(sum) { }
	~TimeRaster() { Sum += BadgeInstructions() - MipCache::LoadTime - Start; }
};
#define TIME_RASTER TimeRaster timeRaster(Count.RasterTime)
#else
#define TIME_RASTER
#endif

bool SoftRenderDevice::SecondCore = false;
std::function<uint16_t*(uint16_t*)> SoftRenderDevice::Present;

SoftRenderDevice::SoftRenderDevice(Widget* viewport) { Viewport = viewport; }

bool SoftRenderDevice::SupportsTextureFormat(TextureFormat f) { return f == TextureFormat::P8; }

void SoftRenderDevice::Lock(vec4 scale, vec4 fog, vec4 clear, uint8_t*, int*)
{
	if (!Queue) Queue = std::make_unique<DrawQueue>(1024 * 1024, [this](const DrawQueue::Command& c) { Run(c); }, SecondCore);
	int w = Viewport->GetNativePixelWidth(), h = Viewport->GetNativePixelHeight();
	if (w != Width || h != Height)
	{
		Queue->Finish();
		Width = w; Height = h;
		if (!Present) Buffer.assign((size_t)w * h, 0);
		Color = Present ? Present(nullptr) : Buffer.data();
		Depth.assign((size_t)w * h, 0);
		Stencil.assign((size_t)w * h, 0);
	}
	FlashScale = scale;
	FlashFog = fog;
	Reserve<ClearCommand>(Draw::Clear)->Color = pack565(clampi((int)(clear.x * 255), 0, 255), clampi((int)(clear.y * 255), 0, 255), clampi((int)(clear.z * 255), 0, 255));
	Queue->Commit();
	LastPending = true;
}

void SoftRenderDevice::FinishLast()
{
	if (!LastPending) return;
	LastPending = false;
	Queue->Finish();
	Last = Complete.Count;
	Last.WaitTime = Queue->WaitTime; Queue->WaitTime = 0;
	Last.LoadTime = MipCache::LoadTime; MipCache::LoadTime = 0;
	Last.Loads = MipCache::Loads; MipCache::Loads = 0;
	Last.BytesRead = MipCache::BytesRead; MipCache::BytesRead = 0;
	MipCache::NextFrame();
}

void SoftRenderDevice::Unlock(bool)
{
	FinishLast();
	Reserve<DrawQueue::Command>(Draw::Present);
	Queue->Commit();
}

void SoftRenderDevice::ClearZ()
{
	Reserve<DrawQueue::Command>(Draw::ClearZ);
	Queue->Commit();
}

void SoftRenderDevice::SetStencilRef(int reference)
{
	Reserve<NumberCommand>(Draw::StencilRef)->Number = reference;
	Queue->Commit();
}

void SoftRenderDevice::SetSceneNode(SceneNode* f)
{
	SceneState& s = *new(&Reserve<SceneCommand>(Draw::Scene)->State) SceneState();
	s.ToView = f->WorldToView * f->ObjectToWorld;
	s.Focal = f->FX * 0.5f / std::tan(f->FovAngle * (3.14159265f / 360.0f));
	s.CenterX = f->XB + f->FX2;
	s.CenterY = f->YB + f->FY2;
	s.ClipX0 = clampi(f->XB, 0, Width);
	s.ClipY0 = clampi(f->YB, 0, Height);
	s.ClipX1 = clampi(f->XB + f->X, 0, Width);
	s.ClipY1 = clampi(f->YB + f->Y, 0, Height);
	s.XB = f->XB;
	s.YB = f->YB;
	s.PortalClip = f->PortalClip;
	Queue->Commit();
}

void SoftRenderDevice::DrawComplexSurface(SurfaceInfo& s, SurfaceFacet& facet)
{
	if (!s.Texture || s.Texture->NumMips == 0 || (s.PolyFlags & PF_Invisible)) return;
	const int vertices = facet.Spans ? 0 : std::min((int)facet.VertexCount, (int)MaxVerts - 8);
	if (facet.Spans ? facet.NumSpans == 0 : vertices < 3) return;
	const int most = (int)((Queue->MaxSize() - sizeof(SurfaceCommand)) / sizeof(PortalSpan));
	int first = 0;
	do
	{
		const int spans = facet.Spans ? std::min(facet.NumSpans - first, most) : 0;
		SurfaceCommand* c = Reserve<SurfaceCommand>(Draw::Surface, spans * sizeof(PortalSpan) + vertices * sizeof(vec3));
		c->Tex = *s.Texture;
		c->Light = s.LightMap ? *s.LightMap : TextureInfo();
		c->Fog = s.FogMap && !s.FogMap->Mips[0].Data.empty() ? *s.FogMap : TextureInfo();
		c->MapCoords = facet.MapCoords;
		c->Plane = facet.Plane;
		c->PolyFlags = s.PolyFlags;
		c->NumSpans = spans;
		c->NumVertices = vertices;
		c->Nearest = facet.Nearest;
		if (spans) memcpy((void*)(c + 1), facet.Spans + first, spans * sizeof(PortalSpan));
		else if (vertices) memcpy((void*)(c + 1), facet.Vertices, vertices * sizeof(vec3));
		Queue->Commit();
		first += spans;
	} while (first < facet.NumSpans && facet.Spans);
}

void SoftRenderDevice::DrawGouraudPolygon(TextureInfo& t, const GouraudVertex* pts, int n, uint32_t flags)
{
	n = std::min(n, (int)MaxVerts - 8);
	if (n < 3 || t.NumMips == 0 || (flags & PF_Invisible)) return;
	PolygonCommand* c = Reserve<PolygonCommand>(Draw::Polygon, n * sizeof(GouraudVertex));
	c->Tex = t;
	c->PolyFlags = flags;
	c->Count = n;
	memcpy((void*)(c + 1), pts, n * sizeof(GouraudVertex));
	Queue->Commit();
}

void SoftRenderDevice::DrawPortalSpans(StencilPolygonType type, const vec4& plane, const PortalSpan* spans, int count, int depth)
{
	const int most = (int)((Queue->MaxSize() - sizeof(PortalCommand)) / sizeof(PortalSpan));
	for (int n; count > 0; count -= n, spans += n)
	{
		n = std::min(count, most);
		PortalCommand* c = Reserve<PortalCommand>(Draw::Portal, n * sizeof(PortalSpan));
		c->Kind = type;
		c->Plane = plane;
		c->Count = n;
		c->Depth = depth;
		memcpy((void*)(c + 1), spans, n * sizeof(PortalSpan));
		Queue->Commit();
	}
}

void SoftRenderDevice::DrawTile(TextureInfo& t, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float, vec4 col, vec4, uint32_t flags)
{
	if (t.NumMips == 0 || XL <= 0 || YL <= 0) return;
	TileCommand* c = Reserve<TileCommand>(Draw::Tile);
	c->Tex = t;
	c->X = X; c->Y = Y; c->XL = XL; c->YL = YL;
	c->U = U; c->V = V; c->UL = UL; c->VL = VL;
	c->Color = col;
	c->PolyFlags = flags;
	Queue->Commit();
}

void SoftRenderDevice::EndFlash()
{
	if (FlashScale == vec4(0.5f, 0.5f, 0.5f, 0.0f) && FlashFog == vec4(0.0f, 0.0f, 0.0f, 0.0f)) return;
	FlashCommand* c = Reserve<FlashCommand>(Draw::EndFlash);
	c->Scale = FlashScale;
	c->Fog = FlashFog;
	Queue->Commit();
}

// Portals and the sky use DrawPortalSpans
void SoftRenderDevice::DrawStencilPolygon(StencilPolygonType, const vec3*, int) { }

// From here on: the second core

void SoftRenderDevice::Run(const DrawQueue::Command& c)
{
	TIME_RASTER;
	switch ((Draw)c.Type)
	{
	case Draw::Clear:
		std::fill(Color, Color + (size_t)Width * Height, static_cast<const ClearCommand&>(c).Color);
		StencilRef = 0; // The portals leave the stencil at 0
		[[fallthrough]];
	case Draw::ClearZ: std::fill(Depth.begin(), Depth.end(), 0); break;
	case Draw::Scene: Scene = static_cast<const SceneCommand&>(c).State; break;
	case Draw::StencilRef: StencilRef = (uint8_t)static_cast<const NumberCommand&>(c).Number; break;
	case Draw::Surface: DoSurface(static_cast<const SurfaceCommand&>(c)); break;
	case Draw::Polygon: DoPolygon(static_cast<const PolygonCommand&>(c)); break;
	case Draw::Portal: DoPortal(static_cast<const PortalCommand&>(c)); break;
	case Draw::Tile: DoTile(static_cast<const TileCommand&>(c)); break;
	case Draw::EndFlash: DoFlash(static_cast<const FlashCommand&>(c)); break;
	case Draw::Present:
		Complete = { Color, Count };
		Count = {};
		if (Present) Color = Present(Color);
		break;
	}
}

SoftRenderDevice::Blend SoftRenderDevice::GetBlend(uint32_t f)
{
	if (f & PF_Translucent) return Blend::Translucent;
	if (f & PF_Modulated) return Blend::Modulated;
	if (f & PF_Highlighted) return Blend::Highlighted;
	if (f & PF_Masked) return Blend::Masked;
	return Blend::Opaque;
}

int SoftRenderDevice::Clip(Vert* v, int n, int attrs)
{
	const float Focal = Scene.Focal, CenterX = Scene.CenterX, CenterY = Scene.CenterY;
	const int ClipX0 = Scene.ClipX0, ClipY0 = Scene.ClipY0, ClipX1 = Scene.ClipX1, ClipY1 = Scene.ClipY1;
	const vec4& PortalClip = Scene.PortalClip;
	float l = (CenterX - ClipX0) / Focal, r = (ClipX1 - CenterX) / Focal;
	float t = (CenterY - ClipY0) / Focal, b = (ClipY1 - CenterY) / Focal;
	const float planes[6][4] = {
		{ 0, 0, 1, -1 }, { PortalClip.x, PortalClip.y, PortalClip.z, PortalClip.w },
		{ 1, 0, l, 0 }, { -1, 0, r, 0 }, { 0, 1, t, 0 }, { 0, -1, b, 0 } };
	Vert tmp[MaxVerts];
	Vert* in = v; Vert* out = tmp;
	for (const auto& p : planes)
	{
		float d[MaxVerts];
		bool any = false, all = true;
		for (int i = 0; i < n; i++)
		{
			d[i] = p[0] * in[i].x + p[1] * in[i].y + p[2] * in[i].z + p[3];
			if (d[i] < 0) any = true; else all = false;
		}
		if (!any) continue;
		if (all) return 0;
		int m = 0;
		for (int i = 0; i < n && m < MaxVerts - 2; i++)
		{
			int j = i + 1 == n ? 0 : i + 1;
			if (d[i] >= 0) out[m++] = in[i];
			if ((d[i] >= 0) != (d[j] >= 0))
			{
				float k = d[i] / (d[i] - d[j]);
				Vert& o = out[m++];
				o.x = in[i].x + (in[j].x - in[i].x) * k;
				o.y = in[i].y + (in[j].y - in[i].y) * k;
				o.z = in[i].z + (in[j].z - in[i].z) * k;
				for (int a = 0; a < attrs; a++) o.a[a] = in[i].a[a] + (in[j].a[a] - in[i].a[a]) * k;
			}
		}
		n = m;
		std::swap(in, out);
		if (n < 3) return 0;
	}
	if (in != v) memcpy(v, in, n * sizeof(Vert));
	return n;
}

SoftRenderDevice::Sampler SoftRenderDevice::GetMip(const TextureInfo& t, int mip) const
{
	Sampler s;
	mip = clampi(mip, 0, t.NumMips - 1);
	while (mip > 0 && !t.Mips[mip].HasPixels()) mip--;
	UnrealMipmap& m = t.Mips[mip];
	if (!m.HasPixels()) return s;
	s.W = m.Width; s.H = m.Height;
	s.UMask = m.Width - 1; s.VMask = m.Height - 1;
	while ((1 << s.UShift) < m.Width) s.UShift++;
	s.Rgba = t.Format == TextureFormat::BGRA8;
	if (t.Format != TextureFormat::P8 && !s.Rgba) return s;
	if (!s.Rgba && !t.Palette) return s;
	s.Data = m.Pixels();
	s.Palette = t.Palette;
	return s;
}

void SoftRenderDevice::SampleLight(const TextureInfo& lm, float u, float v, float* out)
{
	const UnrealMipmap& m = lm.Mips[0];
	const uint8_t* d = m.Data.data(); // BGRA
	u = std::min(std::max(u - 0.5f, 0.0f), (float)(m.Width - 1));
	v = std::min(std::max(v - 0.5f, 0.0f), (float)(m.Height - 1));
	int x = (int)u, y = (int)v;
	int x1 = std::min(x + 1, m.Width - 1), y1 = std::min(y + 1, m.Height - 1);
	float fx = u - x, fy = v - y;
	const uint8_t *pa = d + (y * m.Width + x) * 4, *pb = d + (y * m.Width + x1) * 4, *pc = d + (y1 * m.Width + x) * 4, *pe = d + (y1 * m.Width + x1) * 4;
	static const int order[4] = { 2, 1, 0, 3 };
	for (int i = 0; i < 4; i++)
	{
		int o = order[i];
		float top = pa[o] + (pb[o] - pa[o]) * fx, bot = pc[o] + (pe[o] - pc[o]) * fx;
		out[i] = (top + (bot - top) * fy) * (1.0f / 255.0f);
	}
}

// As above, in whole numbers: each channel is 0 to 65280, red and blue in one word, alpha and green in another
static inline __attribute__((always_inline)) void SampleMap(const UnrealMipmap& m, float u, float v, uint32_t& rb, uint32_t& ag)
{
	const uint32_t* d = (const uint32_t*)m.Data.data(); // BGRA
	const int ui = (int)(std::min(std::max(u - 0.5f, 0.0f), (float)(m.Width - 1)) * 256.0f);
	const int vi = (int)(std::min(std::max(v - 0.5f, 0.0f), (float)(m.Height - 1)) * 256.0f);
	const int x = ui >> 8, y = vi >> 8;
	const uint32_t fx = ui & 255, fy = vi & 255, gx = 256 - fx, gy = 256 - fy;
	const uint32_t* a = d + y * m.Width + x;
	const uint32_t* c = y + 1 < m.Height ? a + m.Width : a;
	const int right = x + 1 < m.Width ? 1 : 0;
	const uint32_t a0 = a[0], a1 = a[right], c0 = c[0], c1 = c[right], two = 0xff00ff;
	rb = ((((a0 & two) * gx + (a1 & two) * fx) >> 8) & two) * gy + ((((c0 & two) * gx + (c1 & two) * fx) >> 8) & two) * fy;
	ag = (((((a0 >> 8) & two) * gx + ((a1 >> 8) & two) * fx) >> 8) & two) * gy + (((((c0 >> 8) & two) * gx + ((c1 >> 8) & two) * fx) >> 8) & two) * fy;
}

// The texel area of one pixel in the middle of the row gives the mip level
SoftRenderDevice::Sampler SoftRenderDevice::PickMip(const Shade& s, float yc, int x0, int x1) const
{
	const Linear* g = s.G;
	float xm = (x0 + x1) * 0.5f, zm = 1.0f / (g[0].At + g[0].Y * yc + g[0].X * xm);
	float um = (g[1].At + g[1].Y * yc + g[1].X * xm) * zm, vm = (g[2].At + g[2].Y * yc + g[2].X * xm) * zm;
	float dudx = (g[1].X - um * g[0].X) * zm, dudy = (g[1].Y - um * g[0].Y) * zm;
	float dvdx = (g[2].X - vm * g[0].X) * zm, dvdy = (g[2].Y - vm * g[0].Y) * zm;
	float area = std::max(dudx * dudx + dvdx * dvdx, dudy * dudy + dvdy * dvdy);
	int mip = 0;
	while (area > 2.0f && mip < s.Tex->NumMips - 1) { area *= 0.25f; mip++; }
	return GetMip(*s.Tex, mip);
}

// 65536 / n, rounded up: a division for a short piece of a row
static const int Inverse[17] = { 0, 65536, 32768, 21846, 16384, 13108, 10923, 9363, 8192, 7282, 6554, 5958, 5462, 5042, 4682, 4370, 4096 };
static inline int divide(int v, int n) { return (int)(((long long)v * Inverse[n]) >> 16); }

// The common row: an opaque palette texture with its lightmap, and no test, for the BSP knows that nothing is nearer.
template<bool WithFog> void SoftRenderDevice::NearestRow(const Shade& s, int y, int x0, int x1)
{
	const float yc = y + 0.5f;
	const Sampler t = PickMip(s, yc, x0, x1);
	if (!t.Data) return;
	const float mu = (float)t.W / s.Tex->USize * 65536.0f, mv = (float)t.H / s.Tex->VSize * 65536.0f;
	const UnrealMipmap* const light = s.Light ? &s.Light->Mips[0] : nullptr;
	const uint8_t* const data = t.Data;
	const TextureColor* const palette = t.Palette;
	const unsigned umask = t.UMask, vmask = t.VMask, ushift = t.UShift;

	const float xc = x0 + 0.5f;
	const int attrs = WithFog ? 7 : light ? 5 : 3;
	float value[7], step[7];
	for (int i = 0; i < attrs; i++)
	{
		value[i] = s.G[i].At + s.G[i].Y * yc + s.G[i].X * xc;
		step[i] = s.G[i].X;
	}
	// Light: 65536 * 2 is full, which makes a texel twice as bright. Fog: 65280.
	// A bit more than nothing is the least: the steps of a row round down and must not pass 0.
	struct Point { int U, V, Z, R, G, B, FogR, FogG, FogB; };
	auto point = [&](Point& p) __attribute__((always_inline))
	{
		const float iz = std::min(std::max(value[0], 1e-6f), 1.0f), z = 1.0f / iz;
		p.Z = (int)(iz * (DepthScale * 256.0f));
		p.U = wrapToInt(value[1] * z * mu);
		p.V = wrapToInt(value[2] * z * mv);
		uint32_t r = 32768, g = 32768, b = 32768;
		if (light)
		{
			uint32_t rb, ag;
			SampleMap(*light, value[3] * z, value[4] * z, rb, ag);
			r = rb >> 16; g = ag & 0xffff; b = rb & 0xffff;
		}
		if (WithFog)
		{
			uint32_t rb, ag;
			SampleMap(s.Fog->Mips[0], value[5] * z, value[6] * z, rb, ag);
			p.FogR = (rb >> 16) + 64; p.FogG = (ag & 0xffff) + 64; p.FogB = (rb & 0xffff) + 64;
			const uint32_t through = 256 - (ag >> 24);
			r = (r * through) >> 8; g = (g * through) >> 8; b = (b * through) >> 8;
		}
		p.R = (int)(r * 2 + (r >> 7)) + 64; p.G = (int)(g * 2 + (g >> 7)) + 64; p.B = (int)(b * 2 + (b >> 7)) + 64;
	};
	Point a, e;
	point(a);
	uint16_t* color = &Color[(size_t)y * Width + x0];
	uint16_t* zb = &Depth[(size_t)y * Width + x0];
	int left = x1 - x0;
	Count.Pixels += left;
	while (left > 0)
	{
		const int len = std::min(16, left);
		left -= len;
		for (int i = 0; i < attrs; i++) value[i] += step[i] * len;
		point(e);
		Point d;
		if (len == 16)
		{
			d.U = (e.U - a.U) >> 4; d.V = (e.V - a.V) >> 4; d.Z = (e.Z - a.Z) >> 4;
			d.R = (e.R - a.R) >> 4; d.G = (e.G - a.G) >> 4; d.B = (e.B - a.B) >> 4;
			if (WithFog) { d.FogR = (e.FogR - a.FogR) >> 4; d.FogG = (e.FogG - a.FogG) >> 4; d.FogB = (e.FogB - a.FogB) >> 4; }
		}
		else
		{
			d.U = divide(e.U - a.U, len); d.V = divide(e.V - a.V, len); d.Z = divide(e.Z - a.Z, len);
			d.R = divide(e.R - a.R, len); d.G = divide(e.G - a.G, len); d.B = divide(e.B - a.B, len);
			if (WithFog) { d.FogR = divide(e.FogR - a.FogR, len); d.FogG = divide(e.FogG - a.FogG, len); d.FogB = divide(e.FogB - a.FogB, len); }
		}
		for (uint16_t* end = color + len; color != end; color++, zb++)
		{
			const TextureColor p = palette[data[(((a.V >> 16) & vmask) << ushift) + ((a.U >> 16) & umask)]];
			int r = p.R * (a.R >> 8), g = p.G * (a.G >> 8), b = p.B * (a.B >> 8);
			if (WithFog) { r += a.FogR; g += a.FogG; b += a.FogB; a.FogR += d.FogR; a.FogG += d.FogG; a.FogB += d.FogB; }
			*color = pack565(std::min(r >> 8, 255), std::min(g >> 8, 255), std::min(b >> 8, 255));
			*zb = (uint16_t)(a.Z >> 8);
			a.U += d.U; a.V += d.V; a.Z += d.Z;
			a.R += d.R; a.G += d.G; a.B += d.B;
		}
		a = e;
	}
}

// A translucent palette texture, unlit or with a lightmap: the clouds of the sky, water, light beams
template<bool WithFog> void SoftRenderDevice::TranslucentRow(const Shade& s, int y, int x0, int x1)
{
	const float yc = y + 0.5f;
	const Sampler t = PickMip(s, yc, x0, x1);
	if (!t.Data) return;
	const float mu = (float)t.W / s.Tex->USize * 65536.0f, mv = (float)t.H / s.Tex->VSize * 65536.0f;
	const UnrealMipmap* const light = s.Light ? &s.Light->Mips[0] : nullptr;
	const uint8_t* const data = t.Data;
	const TextureColor* const palette = t.Palette;
	const unsigned umask = t.UMask, vmask = t.VMask, ushift = t.UShift;
	const float xc = x0 + 0.5f;
	const int attrs = WithFog ? 7 : light ? 5 : 3;
	float value[7], step[7];
	for (int i = 0; i < attrs; i++)
	{
		value[i] = s.G[i].At + s.G[i].Y * yc + s.G[i].X * xc;
		step[i] = s.G[i].X;
	}
	struct Point { int U, V, Z, R, G, B, FogR, FogG, FogB; };
	auto point = [&](Point& p) __attribute__((always_inline))
	{
		const float iz = std::min(std::max(value[0], 1e-6f), 1.0f), z = 1.0f / iz;
		p.Z = (int)(iz * (DepthScale * 256.0f));
		p.U = wrapToInt(value[1] * z * mu);
		p.V = wrapToInt(value[2] * z * mv);
		uint32_t r = 32768, g = 32768, b = 32768;
		if (light)
		{
			uint32_t rb, ag;
			SampleMap(*light, value[3] * z, value[4] * z, rb, ag);
			r = rb >> 16; g = ag & 0xffff; b = rb & 0xffff;
		}
		if (WithFog)
		{
			uint32_t rb, ag;
			SampleMap(s.Fog->Mips[0], value[5] * z, value[6] * z, rb, ag);
			p.FogR = (rb >> 16) + 64; p.FogG = (ag & 0xffff) + 64; p.FogB = (rb & 0xffff) + 64;
			const uint32_t through = 256 - (ag >> 24);
			r = (r * through) >> 8; g = (g * through) >> 8; b = (b * through) >> 8;
		}
		p.R = (int)(r * 2 + (r >> 7)) + 64; p.G = (int)(g * 2 + (g >> 7)) + 64; p.B = (int)(b * 2 + (b >> 7)) + 64;
	};
	Point a, e;
	point(a);
	uint16_t* color = &Color[(size_t)y * Width + x0];
	const uint16_t* zb = &Depth[(size_t)y * Width + x0];
	int left = x1 - x0;
	Count.Pixels += left;
	while (left > 0)
	{
		const int len = std::min(16, left);
		left -= len;
		for (int i = 0; i < attrs; i++) value[i] += step[i] * len;
		point(e);
		const int du = divide(e.U - a.U, len), dv = divide(e.V - a.V, len), dz = divide(e.Z - a.Z, len);
		const int dr = divide(e.R - a.R, len), dg = divide(e.G - a.G, len), db = divide(e.B - a.B, len);
		const int dfr = WithFog ? divide(e.FogR - a.FogR, len) : 0, dfg = WithFog ? divide(e.FogG - a.FogG, len) : 0, dfb = WithFog ? divide(e.FogB - a.FogB, len) : 0;
		for (uint16_t* end = color + len; color != end; color++, zb++)
		{
			if ((a.Z >> 8) + 2 >= *zb)
			{
				const TextureColor p = palette[data[(((a.V >> 16) & vmask) << ushift) + ((a.U >> 16) & umask)]];
				int r = p.R * (a.R >> 8), g = p.G * (a.G >> 8), b = p.B * (a.B >> 8);
				if (WithFog) { r += a.FogR; g += a.FogG; b += a.FogB; }
				r = std::min(r >> 8, 255); g = std::min(g >> 8, 255); b = std::min(b >> 8, 255);
				if (r | g | b)
				{
					const int d = *color, r0 = (d >> 8) & 0xf8, g0 = (d >> 3) & 0xfc, b0 = (d << 3) & 0xf8;
					*color = pack565(r + ((r0 * (255 - r) * 257) >> 16), g + ((g0 * (255 - g) * 257) >> 16), b + ((b0 * (255 - b) * 257) >> 16));
				}
			}
			a.U += du; a.V += dv; a.Z += dz;
			a.R += dr; a.G += dg; a.B += db;
			if (WithFog) { a.FogR += dfr; a.FogG += dfg; a.FogB += dfb; }
		}
		a = e;
	}
}

void SoftRenderDevice::Row(const Shade& sh, int y, int x0, int x1)
{
	const Linear* g0 = sh.G;
	const float yc = y + 0.5f;
	const Blend blend = sh.Mode;
	const Job job = sh.Kind;
	const int attrs = sh.Attrs;
	const bool hasFog = sh.HasFog;
	const TextureInfo *lightmap = sh.Light, *fogmap = sh.Fog;
	Sampler s = PickMip(sh, yc, x0, x1);
	if (!s.Data) return;
	uint16_t* cb = &Color[(size_t)y * Width];
	uint16_t* zb = &Depth[(size_t)y * Width];
	uint8_t* sb = &Stencil[(size_t)y * Width];
	const float base = g0[0].At + g0[0].Y * yc, baseX = g0[0].X;
	float mu = (float)s.W / sh.Tex->USize * 65536.0f, mv = (float)s.H / sh.Tex->VSize * 65536.0f;

	auto point = [&](int x, int& u, int& vv, int* l, int* f)
	{
		float xc = x + 0.5f, z = 1.0f / std::max(base + baseX * xc, 1e-6f);
		float a[9];
		for (int i = 0; i < attrs; i++) a[i] = (g0[i + 1].At + g0[i + 1].Y * yc + g0[i + 1].X * xc) * z;
		u = wrapToInt(a[0] * mu); vv = wrapToInt(a[1] * mv);
		float c[4] = { 0.5f, 0.5f, 0.5f, 1.0f }, g[4] = { 0, 0, 0, 0 };
		float ls = 2.0f;
		if (job == Job::Mesh) { c[0] = a[2]; c[1] = a[3]; c[2] = a[4]; ls = 1.0f; if (hasFog) memcpy(g, a + 5, sizeof(g)); }
		else
		{
			if (lightmap) SampleLight(*lightmap, a[2], a[3], c);
			if (fogmap) SampleLight(*fogmap, a[4], a[5], g);
		}
		float k = (1.0f - std::min(std::max(g[3], 0.0f), 1.0f)) * ls * 65536.0f; // 256 = 1.0, with 8 more bits
		for (int i = 0; i < 3; i++)
		{
			l[i] = (int)(std::min(std::max(c[i], 0.0f), 1.0f) * k);
			f[i] = (int)(std::min(std::max(g[i], 0.0f), 1.0f) * 255.0f * 256.0f);
		}
	};

	int u, vv, l[3], f[3];
	point(x0, u, vv, l, f);
	const bool testStencil = sh.TestStencil;
	const int slack = sh.Slack;
	const bool plain = blend == Blend::Opaque && !testStencil && !s.Rgba && (job == Job::Mesh ? !hasFog : !fogmap);
	int drawn = 0;
	const bool writeZ = blend == Blend::Opaque || blend == Blend::Masked;
	for (int x = x0; x < x1;)
	{
		int len = std::min(16, x1 - x), ue, ve, le[3], fe[3];
		point(x + len, ue, ve, le, fe);
		int du, dv, dl[3], df[3];
		auto steps = [&](int n)
		{
			du = (ue - u) / n; dv = (ve - vv) / n;
			for (int i = 0; i < 3; i++) { dl[i] = (le[i] - l[i]) / n; df[i] = (fe[i] - f[i]) / n; }
		};
		if (len == 16) steps(16); else steps(len); // A constant divides without a division
		float zf = (base + baseX * (x + 0.5f)) * DepthScale;
		int zi = (int)(std::min(std::max(zf, 1.0f), 65535.0f) * 256.0f), dz = (int)(baseX * DepthScale * 256.0f);
		if (plain)
		{
			// Most pixels: an opaque palette texture without fog and stencil. The same sums as below.
			const uint8_t* data = s.Data;
			const TextureColor* palette = s.Palette;
			const unsigned umask = s.UMask, vmask = s.VMask, ushift = s.UShift;
			int l0 = l[0], l1 = l[1], l2 = l[2];
			for (int e = x + len; x < e; x++)
			{
				int z = clampi(zi >> 8, 1, 65535);
				if (z + slack >= zb[x])
				{
					const TextureColor p = palette[data[(((vv >> 16) & vmask) << ushift) + ((u >> 16) & umask)]];
					int r = std::min((p.R * (l0 >> 8)) >> 8, 255), g = std::min((p.G * (l1 >> 8)) >> 8, 255), b = std::min((p.B * (l2 >> 8)) >> 8, 255);
					cb[x] = pack565(r, g, b);
					zb[x] = (uint16_t)z;
					drawn++;
				}
				u += du; vv += dv; zi += dz;
				l0 += dl[0]; l1 += dl[1]; l2 += dl[2];
			}
		}
		else for (int e = x + len; x < e; x++)
		{
			int z = clampi(zi >> 8, 1, 65535);
			if (z + slack >= zb[x] && (!testStencil || sb[x] == StencilRef))
			{
				int idx = (((vv >> 16) & s.VMask) << s.UShift) + ((u >> 16) & s.UMask);
				int r, g, b, al = 255;
				bool skip = false;
				if (s.Rgba) { const uint8_t* p = s.Data + idx * 4; b = p[0]; g = p[1]; r = p[2]; al = p[3]; skip = blend == Blend::Masked && al < 128; }
				else { int pi = s.Data[idx]; const TextureColor& p = s.Palette[pi]; r = p.R; g = p.G; b = p.B; skip = blend == Blend::Masked && pi == 0; }
				if (!skip)
				{
					if (blend != Blend::Modulated)
					{
						r = std::min((r * (l[0] >> 8) + f[0]) >> 8, 255);
						g = std::min((g * (l[1] >> 8) + f[1]) >> 8, 255);
						b = std::min((b * (l[2] >> 8) + f[2]) >> 8, 255);
					}
					if (blend > Blend::Masked)
					{
						uint16_t d = cb[x];
						int r0 = (d >> 8) & 0xf8, g0 = (d >> 3) & 0xfc, b0 = (d << 3) & 0xf8;
						if (blend == Blend::Translucent) { r += r0 * (255 - r) / 255; g += g0 * (255 - g) / 255; b += b0 * (255 - b) / 255; }
						else if (blend == Blend::Modulated) { r = std::min(r * r0 >> 7, 255); g = std::min(g * g0 >> 7, 255); b = std::min(b * b0 >> 7, 255); }
						else { r = std::min(r + r0 * (255 - al) / 255, 255); g = std::min(g + g0 * (255 - al) / 255, 255); b = std::min(b + b0 * (255 - al) / 255, 255); }
					}
					cb[x] = pack565(r, g, b);
					if (writeZ) zb[x] = (uint16_t)z;
					drawn++;
				}
			}
			u += du; vv += dv; zi += dz;
			l[0] += dl[0]; l[1] += dl[1]; l[2] += dl[2];
			f[0] += df[0]; f[1] += df[1]; f[2] += df[2];
		}
		u = ue; vv = ve;
		for (int i = 0; i < 3; i++) { l[i] = le[i]; f[i] = fe[i]; }
	}
	Count.Pixels += drawn;
}

void SoftRenderDevice::Raster(const Vert* v, int n, Shade& s)
{
	const float Focal = Scene.Focal, CenterX = Scene.CenterX, CenterY = Scene.CenterY;
	const int ClipX0 = Scene.ClipX0, ClipY0 = Scene.ClipY0, ClipX1 = Scene.ClipX1, ClipY1 = Scene.ClipY1;
	float sx[MaxVerts], sy[MaxVerts], iz[MaxVerts];
	float ymin = 1e9f, ymax = -1e9f;
	for (int i = 0; i < n; i++)
	{
		iz[i] = 1.0f / v[i].z;
		sx[i] = CenterX + v[i].x * iz[i] * Focal;
		sy[i] = CenterY + v[i].y * iz[i] * Focal;
		ymin = std::min(ymin, sy[i]); ymax = std::max(ymax, sy[i]);
	}
	int y0 = std::max(ClipY0, (int)std::ceil(ymin - 0.5f)), y1 = std::min(ClipY1, (int)std::ceil(ymax - 0.5f));
	if (y0 >= y1) return;

	// The largest triangle of the fan gives the gradients.
	float best = 0; int bi = 1;
	for (int i = 1; i + 1 < n; i++)
	{
		float ar = (sx[i] - sx[0]) * (sy[i + 1] - sy[0]) - (sx[i + 1] - sx[0]) * (sy[i] - sy[0]);
		if (std::fabs(ar) > std::fabs(best)) { best = ar; bi = i; }
	}
	if (std::fabs(best) < 1e-3f) return;
	float inv = 1.0f / best;
	float dx1 = sx[bi] - sx[0], dy1 = sy[bi] - sy[0], dx2 = sx[bi + 1] - sx[0], dy2 = sy[bi + 1] - sy[0];
	for (int a = 0; a <= s.Attrs; a++)
	{
		float p0 = a ? v[0].a[a - 1] * iz[0] : iz[0];
		float p1 = a ? v[bi].a[a - 1] * iz[bi] : iz[bi];
		float p2 = a ? v[bi + 1].a[a - 1] * iz[bi + 1] : iz[bi + 1];
		Linear& g = s.G[a];
		g.X = ((p1 - p0) * dy2 - (p2 - p0) * dy1) * inv;
		g.Y = ((p2 - p0) * dx1 - (p1 - p0) * dx2) * inv;
		g.At = p0 - g.X * sx[0] - g.Y * sy[0];
	}

	for (int y = y0; y < y1; y++)
	{
		float yc = y + 0.5f, xl = 1e9f, xr = -1e9f;
		for (int i = 0; i < n; i++)
		{
			int j = i + 1 == n ? 0 : i + 1;
			if ((sy[i] <= yc) == (sy[j] <= yc)) continue;
			float x = sx[i] + (sx[j] - sx[i]) * (yc - sy[i]) / (sy[j] - sy[i]);
			xl = std::min(xl, x); xr = std::max(xr, x);
		}
		int x0 = std::max(ClipX0, (int)std::ceil(xl - 0.5f)), x1 = std::min(ClipX1, (int)std::ceil(xr - 0.5f));
		if (x0 < x1) Row(s, y, x0, x1);
	}
}

// 1/z on the screen of a plane in the world: xyz * p = w
bool SoftRenderDevice::SetLinear(Linear* g, const vec4& plane) const
{
	const mat4& m = Scene.ToView;
	const float Focal = Scene.Focal, CenterX = Scene.CenterX, CenterY = Scene.CenterY;
	const float x = m[0] * plane.x + m[4] * plane.y + m[8] * plane.z;
	const float y = m[1] * plane.x + m[5] * plane.y + m[9] * plane.z;
	const float z = m[2] * plane.x + m[6] * plane.y + m[10] * plane.z;
	const float d = plane.w + x * m[12] + y * m[13] + z * m[14];
	if (std::fabs(d) < 1e-4f) return false; // The eye is in the plane
	const float k = 1.0f / d, f = k / Focal;
	g->X = x * f;
	g->Y = y * f;
	g->At = z * k - g->X * CenterX - g->Y * CenterY;
	return true;
}

void SoftRenderDevice::DoPortal(const PortalCommand& c)
{
	const StencilPolygonType type = c.Kind;
	const vec4& plane = c.Plane;
	const PortalSpan* spans = (const PortalSpan*)(&c + 1);
	const int count = c.Count, depth = c.Depth;
	Linear g;
	if (type == StencilPolygonType::Decrement && !SetLinear(&g, plane)) return;
	for (const PortalSpan* s = spans; s != spans + count; s++)
	{
		const size_t at = (size_t)s->y * Width + s->x0, n = s->x1 - s->x0;
		if (type == StencilPolygonType::Increment) memset(&Stencil[at], depth + 1, n);
		else if (type == StencilPolygonType::DepthClear) memset(&Depth[at], 0, n * 2);
		else
		{
			memset(&Stencil[at], depth, n);
			auto value = [&](int x) { return (int)(std::min(std::max((g.At + g.Y * (s->y + 0.5f) + g.X * (x + 0.5f)) * DepthScale, 1.0f), 65535.0f) * 256.0f); };
			int z = value(s->x0), step = (value(s->x1) - z) / (int)n;
			for (uint16_t *p = &Depth[at], *end = p + n; p != end; p++, z += step) *p = (uint16_t)(z >> 8);
		}
	}
}

void SoftRenderDevice::DoSurface(const SurfaceCommand& facet)
{
	Count.Surfaces++;
	const vec3 &xa = facet.MapCoords.XAxis, &ya = facet.MapCoords.YAxis;
	const float ud = dot(xa, facet.MapCoords.Origin), vd = dot(ya, facet.MapCoords.Origin);
	const TextureInfo& t = facet.Tex;
	const TextureInfo* lm = facet.Light.NumMips ? &facet.Light : nullptr;
	const TextureInfo* fm = facet.Fog.NumMips ? &facet.Fog : nullptr;
	const float CenterX = Scene.CenterX, CenterY = Scene.CenterY;
	const mat4& ToView = Scene.ToView;
	Shade shade;
	shade.Mode = GetBlend(facet.PolyFlags);
	shade.Tex = &t;
	shade.Light = lm;
	shade.Fog = fm;
	shade.Attrs = fm ? 6 : lm ? 4 : 2;

	if (facet.NumSpans)
	{
		// The plane gives 1/z and the texture coordinates on the screen: no vertices needed
		if (!SetLinear(&shade.G[0], facet.Plane)) return;
		const mat4& m = ToView;
		const float k = 1.0f / Scene.Focal;
		auto attribute = [&](Linear& g, const vec3& axis, float offset, float wrap, float scale)
		{
			const float f = 1.0f / scale;
			const float x = (m[0] * axis.x + m[4] * axis.y + m[8] * axis.z) * f;
			const float y = (m[1] * axis.x + m[5] * axis.y + m[9] * axis.z) * f;
			const float z = (m[2] * axis.x + m[6] * axis.y + m[10] * axis.z) * f;
			float c = offset * f - x * m[12] - y * m[13] - z * m[14];
			if (wrap > 0.0f) c -= std::floor(c / wrap) * wrap; // A small number keeps its precision
			g.X = x * k + c * shade.G[0].X;
			g.Y = y * k + c * shade.G[0].Y;
			g.At = z - (x * CenterX + y * CenterY) * k + c * shade.G[0].At;
		};
		attribute(shade.G[1], xa, -ud - t.Pan.x, (float)t.USize, t.UScale);
		attribute(shade.G[2], ya, -vd - t.Pan.y, (float)t.VSize, t.VScale);
		auto map = [&](Linear* g, const TextureInfo& i)
		{
			attribute(g[0], xa, -ud - i.Pan.x + 0.5f * i.UScale, 0.0f, i.UScale);
			attribute(g[1], ya, -vd - i.Pan.y + 0.5f * i.VScale, 0.0f, i.VScale);
		};
		if (lm) map(&shade.G[3], *lm);
		if (fm) map(&shade.G[5], *fm);
		const PortalSpan *spans = (const PortalSpan*)(&facet + 1), *end = spans + facet.NumSpans;
		if (facet.Nearest && shade.Mode == Blend::Opaque && t.Format == TextureFormat::P8 && t.Palette && (lm || !fm))
		{
			if (fm) for (const PortalSpan* p = spans; p != end; p++) NearestRow<true>(shade, p->y, p->x0, p->x1);
			else for (const PortalSpan* p = spans; p != end; p++) NearestRow<false>(shade, p->y, p->x0, p->x1);
		}
		else if (shade.Mode == Blend::Translucent && t.Format == TextureFormat::P8 && t.Palette && (lm || !fm))
		{
			if (fm) for (const PortalSpan* p = spans; p != end; p++) TranslucentRow<true>(shade, p->y, p->x0, p->x1);
			else for (const PortalSpan* p = spans; p != end; p++) TranslucentRow<false>(shade, p->y, p->x0, p->x1);
		}
		else
		{
			shade.Slack = facet.Nearest ? 65535 : 2;
			for (const PortalSpan* p = spans; p != end; p++) Row(shade, p->y, p->x0, p->x1);
		}
		return;
	}

	int n = facet.NumVertices;
	const vec3* vertices = (const vec3*)(&facet + 1);
	Vert v[MaxVerts];
	for (int i = 0; i < n; i++)
	{
		const vec3& p = vertices[i];
		vec3 q = (ToView * vec4(p, 1.0f)).xyz();
		float u = dot(xa, p) - ud, w = dot(ya, p) - vd;
		v[i].x = q.x; v[i].y = q.y; v[i].z = q.z;
		v[i].a[0] = (u - t.Pan.x) / t.UScale;
		v[i].a[1] = (w - t.Pan.y) / t.VScale;
		v[i].a[2] = lm ? (u - lm->Pan.x) / lm->UScale + 0.5f : 0.0f;
		v[i].a[3] = lm ? (w - lm->Pan.y) / lm->VScale + 0.5f : 0.0f;
		v[i].a[4] = fm ? (u - fm->Pan.x) / fm->UScale + 0.5f : 0.0f;
		v[i].a[5] = fm ? (w - fm->Pan.y) / fm->VScale + 0.5f : 0.0f;
	}
	shade.TestStencil = StencilRef != 0;
	n = Clip(v, n, shade.Attrs);
	if (n >= 3) Raster(v, n, shade);
}

void SoftRenderDevice::DoPolygon(const PolygonCommand& c)
{
	Count.MeshPolys++;
	const TextureInfo& t = c.Tex;
	const GouraudVertex* pts = (const GouraudVertex*)(&c + 1);
	const uint32_t flags = c.PolyFlags;
	int n = c.Count;
	Vert v[MaxVerts];
	bool fog = false;
	bool useFog = (flags & (PF_RenderFog | PF_Translucent | PF_Modulated)) == PF_RenderFog;
	for (int i = 0; i < n; i++)
	{
		const GouraudVertex& p = pts[i];
		vec3 q = (Scene.ToView * vec4(p.Point, 1.0f)).xyz();
		v[i] = { q.x, q.y, q.z, { p.UV.x, p.UV.y, p.Light.x, p.Light.y, p.Light.z, p.Fog.x, p.Fog.y, p.Fog.z, p.Fog.w } };
		if (useFog && p.Fog.w > 0.0f) fog = true;
	}
	Shade shade;
	shade.Kind = Job::Mesh;
	shade.Mode = GetBlend(flags);
	shade.Tex = &t;
	shade.HasFog = fog;
	shade.TestStencil = StencilRef != 0;
	shade.Attrs = fog ? 9 : 5;
	n = Clip(v, n, shade.Attrs);
	if (n >= 3) Raster(v, n, shade);
}

void SoftRenderDevice::DoTile(const TileCommand& c)
{
	Count.Tiles++;
	const TextureInfo& t = c.Tex;
	const float X = c.X + Scene.XB, Y = c.Y + Scene.YB, XL = c.XL, YL = c.YL, U = c.U, V = c.V, UL = c.UL, VL = c.VL;
	const vec4& col = c.Color;
	const uint32_t flags = c.PolyFlags;
	const int ClipX0 = Scene.ClipX0, ClipY0 = Scene.ClipY0, ClipX1 = Scene.ClipX1, ClipY1 = Scene.ClipY1;
	Sampler s = GetMip(t, 0);
	if (!s.Data) return;
	Blend blend = flags == (uint32_t)PF_SubpixelFont ? Blend::Masked : GetBlend(flags);
	int x0 = std::max(ClipX0, (int)std::ceil(X - 0.5f)), x1 = std::min(ClipX1, (int)std::ceil(X + XL - 0.5f));
	int y0 = std::max(ClipY0, (int)std::ceil(Y - 0.5f)), y1 = std::min(ClipY1, (int)std::ceil(Y + YL - 0.5f));
	float us = UL / XL * s.W / t.USize, vs = VL / YL * s.H / t.VSize;
	float u0 = U * s.W / t.USize, v0 = V * s.H / t.VSize;
	int du = (int)(us * 65536.0f);
	int cr = clampi((int)(col.x * 256), 0, 256), cg = clampi((int)(col.y * 256), 0, 256), cb = clampi((int)(col.z * 256), 0, 256);
	if (blend == Blend::Modulated) cr = cg = cb = 256;
	if (x0 >= x1 || y0 >= y1) return;
	if (!s.Rgba && (blend == Blend::Opaque || blend == Blend::Masked || blend == Blend::Translucent))
	{
		const TextureColor* palette = s.Palette;
		for (int y = y0; y < y1; y++)
		{
			const uint8_t* row = s.Data + ((((int)std::floor(v0 + (y + 0.5f - Y) * vs)) & s.VMask) << s.UShift);
			int u = (int)((u0 + (x0 + 0.5f - X) * us) * 65536.0f);
			const int umask = s.UMask;
			uint16_t* d = &Color[(size_t)y * Width + x0];
			for (uint16_t* end = d + (x1 - x0); d != end; d++, u += du)
			{
				const int i = row[(u >> 16) & umask];
				if (i == 0 && blend == Blend::Masked) continue;
				const TextureColor p = palette[i];
				int r = p.R * cr >> 8, g = p.G * cg >> 8, b = p.B * cb >> 8;
				if (blend == Blend::Translucent)
				{
					if (!(r | g | b)) continue;
					const int c = *d, r0 = (c >> 8) & 0xf8, g0 = (c >> 3) & 0xfc, b0 = (c << 3) & 0xf8;
					r += (r0 * (255 - r) * 257) >> 16; g += (g0 * (255 - g) * 257) >> 16; b += (b0 * (255 - b) * 257) >> 16;
				}
				*d = pack565(r, g, b);
			}
		}
		Count.Pixels += (long)(x1 - x0) * (y1 - y0);
		return;
	}
	for (int y = y0; y < y1; y++)
	{
		const uint8_t* row = s.Data + ((((int)std::floor(v0 + (y + 0.5f - Y) * vs)) & s.VMask) << s.UShift) * (s.Rgba ? 4 : 1);
		int u = (int)((u0 + (x0 + 0.5f - X) * us) * 65536.0f);
		uint16_t* d = &Color[(size_t)y * Width];
		for (int x = x0; x < x1; x++, u += du)
		{
			int i = (u >> 16) & s.UMask, r, g, b, al = 255;
			if (s.Rgba) { const uint8_t* p = row + i * 4; b = p[0]; g = p[1]; r = p[2]; al = p[3]; if (blend == Blend::Masked && al < 128) continue; }
			else { int pi = row[i]; if (pi == 0 && blend == Blend::Masked) continue; const TextureColor& p = s.Palette[pi]; r = p.R; g = p.G; b = p.B; }
			r = r * cr >> 8; g = g * cg >> 8; b = b * cb >> 8;
			if (blend > Blend::Masked)
			{
				int r0 = (d[x] >> 8) & 0xf8, g0 = (d[x] >> 3) & 0xfc, b0 = (d[x] << 3) & 0xf8;
				if (blend == Blend::Translucent) { r += r0 * (255 - r) / 255; g += g0 * (255 - g) / 255; b += b0 * (255 - b) / 255; }
				else if (blend == Blend::Modulated) { r = std::min(r * r0 >> 7, 255); g = std::min(g * g0 >> 7, 255); b = std::min(b * b0 >> 7, 255); }
				else { r = std::min(r + r0 * (255 - al) / 255, 255); g = std::min(g + g0 * (255 - al) / 255, 255); b = std::min(b + b0 * (255 - al) / 255, 255); }
			}
			d[x] = pack565(r, g, b);
			Count.Pixels++;
		}
	}
}

void SoftRenderDevice::DoFlash(const FlashCommand& flash)
{
	const vec4 &FlashScale = flash.Scale, &FlashFog = flash.Fog;
	int k = clampi((int)(FlashScale.x * 512.0f), 0, 256);
	int fr = clampi((int)(FlashFog.x * 255), 0, 255), fg = clampi((int)(FlashFog.y * 255), 0, 255), fb = clampi((int)(FlashFog.z * 255), 0, 255);
	if (k == 256 && !(fr | fg | fb)) return;
	for (uint16_t *at = Color, *end = Color + (size_t)Width * Height; at != end; at++)
	{
		uint16_t& c = *at;
		int r = (c >> 8) & 0xf8, g = (c >> 3) & 0xfc, b = (c << 3) & 0xf8;
		c = pack565(std::min((r * k >> 8) + fr, 255), std::min((g * k >> 8) + fg, 255), std::min((b * k >> 8) + fb, 255));
	}
}

bool SoftRenderDevice::SavePPM(const char* filename)
{
	Finish();
	if (!Complete.Picture) return false;
	FILE* f = fopen(filename, "wb");
	if (!f) return false;
	fprintf(f, "P6\n%d %d\n255\n", Width, Height);
	for (size_t i = 0; i < (size_t)Width * Height; i++)
	{
		const uint16_t c = Complete.Picture[i];
		uint8_t p[3] = { (uint8_t)((c >> 8) & 0xf8), (uint8_t)((c >> 3) & 0xfc), (uint8_t)((c << 3) & 0xf8) };
		fwrite(p, 1, 3, f);
	}
	return fclose(f) == 0;
}
