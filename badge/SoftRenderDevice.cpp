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

SoftRenderDevice::SoftRenderDevice(Widget* viewport) { Viewport = viewport; }

bool SoftRenderDevice::SupportsTextureFormat(TextureFormat f) { return f == TextureFormat::P8; }

void SoftRenderDevice::Lock(vec4 scale, vec4 fog, vec4 clear, uint8_t*, int*)
{
	int w = Viewport->GetNativePixelWidth(), h = Viewport->GetNativePixelHeight();
	if (w != Width || h != Height)
	{
		Width = w; Height = h;
		Color.assign((size_t)w * h, 0);
		Depth.assign((size_t)w * h, 0);
		Stencil.assign((size_t)w * h, 0);
	}
	FlashScale = scale;
	FlashFog = fog;
	uint16_t c = pack565(clampi((int)(clear.x * 255), 0, 255), clampi((int)(clear.y * 255), 0, 255), clampi((int)(clear.z * 255), 0, 255));
	std::fill(Color.begin(), Color.end(), c);
	ClearZ();
	std::fill(Stencil.begin(), Stencil.end(), 0);
	StencilRef = 0;
	StencilUsed = false;
}

void SoftRenderDevice::Unlock(bool) { MipCache::NextFrame(); }
void SoftRenderDevice::ClearZ() { std::fill(Depth.begin(), Depth.end(), 0); }

void SoftRenderDevice::SetSceneNode(SceneNode* f)
{
	Frame = f;
	ToView = f->WorldToView * f->ObjectToWorld;
	Focal = f->FX * 0.5f / std::tan(f->FovAngle * (3.14159265f / 360.0f));
	CenterX = f->XB + f->FX2;
	CenterY = f->YB + f->FY2;
	ClipX0 = clampi(f->XB, 0, Width);
	ClipY0 = clampi(f->YB, 0, Height);
	ClipX1 = clampi(f->XB + f->X, 0, Width);
	ClipY1 = clampi(f->YB + f->Y, 0, Height);
	PortalClip = f->PortalClip;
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

void SoftRenderDevice::Raster(const Vert* v, int n, int attrs, Job job, Blend blend, const TextureInfo* tex, const TextureInfo* lightmap, const TextureInfo* fogmap, bool hasFog)
{
	TIME_RASTER;
	float sx[MaxVerts], sy[MaxVerts], iz[MaxVerts];
	float ymin = 1e9f, ymax = -1e9f;
	for (int i = 0; i < n; i++)
	{
		iz[i] = 1.0f / v[i].z;
		sx[i] = CenterX + v[i].x * iz[i] * Focal;
		sy[i] = CenterY + v[i].y * iz[i] * Focal;
		ymin = std::min(ymin, sy[i]); ymax = std::max(ymax, sy[i]);
	}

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
	// Index 0 is 1/z, index i + 1 is attribute i over z.
	float g0[10], gx[10], gy[10];
	for (int a = 0; a <= attrs; a++)
	{
		float p0 = a ? v[0].a[a - 1] * iz[0] : iz[0];
		float p1 = a ? v[bi].a[a - 1] * iz[bi] : iz[bi];
		float p2 = a ? v[bi + 1].a[a - 1] * iz[bi + 1] : iz[bi + 1];
		gx[a] = ((p1 - p0) * dy2 - (p2 - p0) * dy1) * inv;
		gy[a] = ((p2 - p0) * dx1 - (p1 - p0) * dx2) * inv;
		g0[a] = p0 - gx[a] * sx[0] - gy[a] * sy[0];
	}

	int y0 = std::max(ClipY0, (int)std::ceil(ymin - 0.5f)), y1 = std::min(ClipY1, (int)std::ceil(ymax - 0.5f));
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
		if (x0 >= x1) continue;

		uint16_t* cb = &Color[(size_t)y * Width];
		uint16_t* zb = &Depth[(size_t)y * Width];
		uint8_t* sb = &Stencil[(size_t)y * Width];
		float base = g0[0] + gy[0] * yc;

		if (job != Job::Surface && job != Job::Mesh)
		{
			for (int x = x0; x < x1; x++)
			{
				if (job == Job::DepthClear) { if (sb[x] == StencilRef) zb[x] = 0; continue; }
				if (sb[x] != StencilRef) continue;
				int z = clampi((int)((base + gx[0] * (x + 0.5f)) * DepthScale), 1, 65535);
				if (job == Job::StencilInc) { if (z >= zb[x]) sb[x]++; }
				else { sb[x]--; zb[x] = (uint16_t)z; }
			}
			continue;
		}

		// Mip level from the texel area of one pixel in the middle of the span.
		float xm = (x0 + x1) * 0.5f, izm = base + gx[0] * xm, zm = 1.0f / izm;
		float um = (g0[1] + gy[1] * yc + gx[1] * xm) * zm, vm = (g0[2] + gy[2] * yc + gx[2] * xm) * zm;
		float dudx = (gx[1] - um * gx[0]) * zm, dudy = (gy[1] - um * gy[0]) * zm;
		float dvdx = (gx[2] - vm * gx[0]) * zm, dvdy = (gy[2] - vm * gy[0]) * zm;
		float area = std::max(dudx * dudx + dvdx * dvdx, dudy * dudy + dvdy * dvdy);
		int mip = 0;
		while (area > 2.0f && mip < tex->NumMips - 1) { area *= 0.25f; mip++; }
		Sampler s = GetMip(*tex, mip);
		if (!s.Data) return;
		float mu = (float)s.W / tex->USize * 65536.0f, mv = (float)s.H / tex->VSize * 65536.0f;

		auto point = [&](int x, int& u, int& vv, int* l, int* f)
		{
			float xc = x + 0.5f, z = 1.0f / std::max(base + gx[0] * xc, 1e-6f);
			float a[9];
			for (int i = 0; i < attrs; i++) a[i] = (g0[i + 1] + gy[i + 1] * yc + gx[i + 1] * xc) * z;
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
		const bool testStencil = StencilUsed;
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
			float zf = (base + gx[0] * (x + 0.5f)) * DepthScale;
			int zi = (int)(std::min(std::max(zf, 1.0f), 65535.0f) * 256.0f), dz = (int)(gx[0] * DepthScale * 256.0f);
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
					if (z >= zb[x])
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
				if (z >= zb[x] && (!testStencil || sb[x] == StencilRef))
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
}

void SoftRenderDevice::DrawComplexSurface(SurfaceInfo& s, SurfaceFacet& facet)
{
	Count.Surfaces++;
	if (!s.Texture || s.Texture->NumMips == 0 || (s.PolyFlags & PF_Invisible)) return;
	int n = std::min((int)facet.VertexCount, (int)MaxVerts - 8);
	if (n < 3) return;
	const vec3 &xa = facet.MapCoords.XAxis, &ya = facet.MapCoords.YAxis;
	float ud = dot(xa, facet.MapCoords.Origin), vd = dot(ya, facet.MapCoords.Origin);
	const TextureInfo& t = *s.Texture;
	const TextureInfo* lm = s.LightMap;
	const TextureInfo* fm = s.FogMap && !s.FogMap->Mips[0].Data.empty() ? s.FogMap : nullptr;
	Vert v[MaxVerts];
	for (int i = 0; i < n; i++)
	{
		const vec3& p = facet.Vertices[i];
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
	int attrs = fm ? 6 : lm ? 4 : 2;
	n = Clip(v, n, attrs);
	if (n >= 3) Raster(v, n, attrs, Job::Surface, GetBlend(s.PolyFlags), &t, lm, fm, false);
}

void SoftRenderDevice::DrawGouraudPolygon(TextureInfo& t, const GouraudVertex* pts, int n, uint32_t flags)
{
	Count.MeshPolys++;
	if (t.NumMips == 0 || (flags & PF_Invisible)) return;
	n = std::min(n, (int)MaxVerts - 8);
	if (n < 3) return;
	Vert v[MaxVerts];
	bool fog = false;
	bool useFog = (flags & (PF_RenderFog | PF_Translucent | PF_Modulated)) == PF_RenderFog;
	for (int i = 0; i < n; i++)
	{
		const GouraudVertex& p = pts[i];
		vec3 q = (ToView * vec4(p.Point, 1.0f)).xyz();
		v[i] = { q.x, q.y, q.z, { p.UV.x, p.UV.y, p.Light.x, p.Light.y, p.Light.z, p.Fog.x, p.Fog.y, p.Fog.z, p.Fog.w } };
		if (useFog && p.Fog.w > 0.0f) fog = true;
	}
	int attrs = fog ? 9 : 5;
	n = Clip(v, n, attrs);
	if (n >= 3) Raster(v, n, attrs, Job::Mesh, GetBlend(flags), &t, nullptr, nullptr, fog);
}

void SoftRenderDevice::DrawStencilPolygon(StencilPolygonType type, const vec3* pts, int n)
{
	n = std::min(n, (int)MaxVerts - 8);
	if (n < 3) return;
	StencilUsed = true;
	Vert v[MaxVerts];
	for (int i = 0; i < n; i++) { vec3 q = (ToView * vec4(pts[i], 1.0f)).xyz(); v[i].x = q.x; v[i].y = q.y; v[i].z = q.z; }
	n = Clip(v, n, 0);
	Job job = type == StencilPolygonType::Increment ? Job::StencilInc : type == StencilPolygonType::Decrement ? Job::StencilDec : Job::DepthClear;
	if (n >= 3) Raster(v, n, 0, job, Blend::Opaque, nullptr, nullptr, nullptr, false);
}

void SoftRenderDevice::DrawTile(TextureInfo& t, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float, vec4 col, vec4, uint32_t flags)
{
	TIME_RASTER;
	Count.Tiles++;
	if (t.NumMips == 0 || !Frame || XL <= 0 || YL <= 0) return;
	Sampler s = GetMip(t, 0);
	if (!s.Data) return;
	Blend blend = flags == (uint32_t)PF_SubpixelFont ? Blend::Masked : GetBlend(flags);
	X += Frame->XB; Y += Frame->YB;
	int x0 = std::max(ClipX0, (int)std::ceil(X - 0.5f)), x1 = std::min(ClipX1, (int)std::ceil(X + XL - 0.5f));
	int y0 = std::max(ClipY0, (int)std::ceil(Y - 0.5f)), y1 = std::min(ClipY1, (int)std::ceil(Y + YL - 0.5f));
	float us = UL / XL * s.W / t.USize, vs = VL / YL * s.H / t.VSize;
	float u0 = U * s.W / t.USize, v0 = V * s.H / t.VSize;
	int du = (int)(us * 65536.0f);
	int cr = clampi((int)(col.x * 256), 0, 256), cg = clampi((int)(col.y * 256), 0, 256), cb = clampi((int)(col.z * 256), 0, 256);
	if (blend == Blend::Modulated) cr = cg = cb = 256;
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

void SoftRenderDevice::EndFlash()
{
	if (FlashScale == vec4(0.5f, 0.5f, 0.5f, 0.0f) && FlashFog == vec4(0.0f, 0.0f, 0.0f, 0.0f)) return;
	int k = clampi((int)(FlashScale.x * 512.0f), 0, 256);
	int fr = clampi((int)(FlashFog.x * 255), 0, 255), fg = clampi((int)(FlashFog.y * 255), 0, 255), fb = clampi((int)(FlashFog.z * 255), 0, 255);
	if (k == 256 && !(fr | fg | fb)) return;
	for (uint16_t& c : Color)
	{
		int r = (c >> 8) & 0xf8, g = (c >> 3) & 0xfc, b = (c << 3) & 0xf8;
		c = pack565(std::min((r * k >> 8) + fr, 255), std::min((g * k >> 8) + fg, 255), std::min((b * k >> 8) + fb, 255));
	}
}

bool SoftRenderDevice::SavePPM(const char* filename) const
{
	FILE* f = fopen(filename, "wb");
	if (!f) return false;
	fprintf(f, "P6\n%d %d\n255\n", Width, Height);
	for (uint16_t c : Color)
	{
		uint8_t p[3] = { (uint8_t)((c >> 8) & 0xf8), (uint8_t)((c >> 3) & 0xfc), (uint8_t)((c << 3) & 0xf8) };
		fwrite(p, 1, 3, f);
	}
	return fclose(f) == 0;
}
