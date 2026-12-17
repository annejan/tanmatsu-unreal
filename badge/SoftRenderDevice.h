#pragma once
#include "RenderDevice/RenderDevice.h"
#include "MaskClipper.h"
#include <vector>

// Software renderer for the badge: RGB565, 16-bit depth, no GPU.
class SoftRenderDevice : public RenderDevice
{
public:
	SoftRenderDevice(Widget* viewport);

	void Flush(bool AllowPrecache) override { }
	void Lock(vec4 FlashScale, vec4 FlashFog, vec4 ScreenClear, uint8_t* HitData, int* HitSize) override;
	void Unlock(bool Blit) override;
	void DrawComplexSurface(SurfaceInfo& Surface, SurfaceFacet& Facet) override;
	void DrawGouraudPolygon(TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags) override;
	void DrawStencilPolygon(StencilPolygonType type, const vec3* Pts, int NumPts) override;
	void DrawPortalSpans(StencilPolygonType type, const vec4& plane, const PortalSpan* spans, int count, int depth) override;
	void DrawTile(TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags) override;
	void Draw3DLine(vec4, uint32_t, vec3, vec3) override { }
	void Draw2DLine(vec4, uint32_t, vec3, vec3) override { }
	void Draw2DPoint(vec4, uint32_t, float, float, float, float, float) override { }
	void SetStencilRef(int reference) override { StencilRef = (uint8_t)reference; }
	void ClearZ() override;
	void PushHit(const uint8_t*, int) override { }
	void PopHit(int, bool) override { }
	void ReadPixels(TextureColor*) override { }
	void EndFlash() override;
	void SetSceneNode(SceneNode* Frame) override;
	void PrecacheTexture(TextureInfo&, uint32_t) override { }
	bool SupportsTextureFormat(TextureFormat Format) override;
	void UpdateTextureRect(TextureInfo&, int, int, int, int) override { }

	bool SavePPM(const char* filename) const;

	struct { long Surfaces = 0, MeshPolys = 0, Tiles = 0, Pixels = 0; long long RasterTime = 0; } Count; // RasterTime: see BadgeInstructions()
	const uint16_t* Pixels() const { return Color.empty() ? nullptr : Color.data(); }

private:
	enum { MaxVerts = 40 };
	enum class Blend { Opaque, Masked, Translucent, Modulated, Highlighted };
	enum class Job { Surface, Mesh };

	// Attributes in texel units: u, v, then light (surface: lightmap u, v; mesh: r, g, b) and fog.
	struct Vert { float x, y, z; float a[9]; };
	struct Sampler
	{
		const uint8_t* Data = nullptr;
		const TextureColor* Palette = nullptr;
		int UMask = 0, VMask = 0, UShift = 0;
		int W = 0, H = 0;
		bool Rgba = false;
	};

	// What is linear on the screen: 1/z, and each attribute over z
	struct Linear { float At, X, Y; };
	struct Shade
	{
		Job Kind = Job::Surface;
		Blend Mode = Blend::Opaque;
		const TextureInfo* Tex = nullptr;
		const TextureInfo* Light = nullptr;
		const TextureInfo* Fog = nullptr;
		bool HasFog = false;     // Mesh
		bool TestStencil = false;
		int Slack = 0;           // Depth test: a surface on another one
		int Attrs = 0;
		Linear G[10];            // 0 is 1/z, i + 1 is attribute i over z
	};

	int Clip(Vert* v, int n, int attrs);
	void Raster(const Vert* v, int n, Shade& s);
	bool SetLinear(Linear* g, const vec4& plane) const;
	void TranslucentRow(const Shade& s, int y, int x0, int x1);
	void Row(const Shade& s, int y, int x0, int x1);
	template<bool WithFog> void NearestRow(const Shade& s, int y, int x0, int x1);
	Sampler PickMip(const Shade& s, float yc, int x0, int x1) const;
	Sampler GetMip(const TextureInfo& tex, int mip) const;
	static void SampleLight(const TextureInfo& lm, float u, float v, float* rgba);
	static Blend GetBlend(uint32_t polyFlags);

	int Width = 0, Height = 0;
	std::vector<uint16_t> Color;
	std::vector<uint16_t> Depth;
	std::vector<uint8_t> Stencil;
	uint8_t StencilRef = 0;

	SceneNode* Frame = nullptr;
	mat4 ToView;
	float Focal = 200.0f, CenterX = 200.0f, CenterY = 120.0f;
	int ClipX0 = 0, ClipY0 = 0, ClipX1 = 0, ClipY1 = 0;
	vec4 PortalClip;
	vec4 FlashScale, FlashFog;
};
