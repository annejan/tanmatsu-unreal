#pragma once
#include "RenderDevice/RenderDevice.h"
#include "MaskClipper.h"
#include "DrawQueue.h"
#include "Aligned.h"
#include <memory>
#include <vector>

// Software renderer for the badge: RGB565, 16-bit depth, no GPU. The calls of the engine are copied into a queue
// and drawn on the second core, which goes on after Unlock, while the engine prepares the next picture.
// It is at most one picture behind: Unlock waits for the one before. What a picture is drawn from
// (textures, light maps) must stay as it is until then.
class SoftRenderDevice : public RenderDevice
{
public:
	SoftRenderDevice(Widget* viewport);
	~SoftRenderDevice() { Queue.reset(); } // The last picture may still be drawn: before the buffers go

	void Flush(bool AllowPrecache) override { Finish(); }
	void FinishLast() override;
	void UpdateTexture(UFractalTexture* texture, int steps, float time) override;
	void Finish() { if (Queue) Queue->Finish(); }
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
	void SetStencilRef(int reference) override;
	void ClearZ() override;
	void PushHit(const uint8_t*, int) override { }
	void PopHit(int, bool) override { }
	void ReadPixels(TextureColor*) override { }
	void EndFlash() override;
	void SetSceneNode(SceneNode* Frame) override;
	void PrecacheTexture(TextureInfo&, uint32_t) override { }
	bool SupportsTextureFormat(TextureFormat Format) override;
	void UpdateTextureRect(TextureInfo&, int, int, int, int) override { }

	bool SavePPM(const char* filename); // The last picture that is complete

	// Times: see BadgeInstructions()
	struct Counts { long Surfaces = 0, MeshPolys = 0, Tiles = 0, Pixels = 0; long long RasterTime = 0, WaitTime = 0, LoadTime = 0; long Loads = 0; size_t BytesRead = 0; };
	Counts Last; // Of the last picture that was complete when this one began

	// Shows a picture and gives the buffer for the next one. At first it gets no picture. Runs on the second core.
	static std::function<uint16_t*(uint16_t* picture)> Present;
	static long long TypeTime[16]; // Of each kind of command, since the start
	static bool SecondCore; // Set before the first device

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

	// The commands in the queue. Spans, vertices or points come after the struct.
	enum class Draw : uint32_t { Clear, ClearZ, Scene, StencilRef, Surface, Polygon, Portal, Tile, EndFlash, Present, Texture };
	struct SceneState
	{
		mat4 ToView;
		float Focal = 200.0f, CenterX = 200.0f, CenterY = 120.0f;
		int ClipX0 = 0, ClipY0 = 0, ClipX1 = 0, ClipY1 = 0;
		int XB = 0, YB = 0;
		vec4 PortalClip;
	};
	struct ClearCommand : DrawQueue::Command { uint16_t Color; };
	struct NumberCommand : DrawQueue::Command { int Number; };
	struct SceneCommand : DrawQueue::Command { SceneState State; };
	struct SurfaceCommand : DrawQueue::Command
	{
		TextureInfo Tex, Light, Fog; // Without Light or Fog: NumMips is 0
		Coords MapCoords;
		vec4 Plane;
		uint32_t PolyFlags;
		int NumSpans, NumVertices; // One of both
		bool Nearest;
	};
	struct PolygonCommand : DrawQueue::Command { TextureInfo Tex; uint32_t PolyFlags; int Count; };
	struct PortalCommand : DrawQueue::Command { StencilPolygonType Kind; vec4 Plane; int Count, Depth; };
	struct TileCommand : DrawQueue::Command { TextureInfo Tex; float X, Y, XL, YL, U, V, UL, VL; vec4 Color; uint32_t PolyFlags; };
	struct TextureCommand : DrawQueue::Command { UFractalTexture* Texture; int Steps; float Time; std::atomic<int> State; }; // 0: to do, 1: a core does it, 2: done
	struct FlashCommand : DrawQueue::Command { vec4 Scale, Fog; };
	template<typename T> T* Reserve(Draw type, size_t extra = 0) { return static_cast<T*>(Queue->Reserve((uint32_t)type, sizeof(T) + extra)); }

	void Run(const DrawQueue::Command& c);
	void Capture(const DrawQueue::Command& c);
	void DoSurface(const SurfaceCommand& c);
	void DoPolygon(const PolygonCommand& c);
	void DoPortal(const PortalCommand& c);
	void DoTile(const TileCommand& c);
	void DoFlash(const FlashCommand& c);

	int Clip(Vert* v, int n, int attrs);
	void Raster(const Vert* v, int n, Shade& s);
	bool SetLinear(Linear* g, const vec4& plane) const;
	void Row(const Shade& s, int y, int x0, int x1);
	template<bool Blended, int Maps> void DrawSpans(const Shade& s, const PortalSpan* span, const PortalSpan* end);
	Sampler PickMip(const Shade& s, float yc, int x0, int x1, int* chosen = nullptr) const;
	Sampler GetMip(const TextureInfo& tex, int mip, int* chosen = nullptr) const;
	static void SampleLight(const TextureInfo& lm, float u, float v, float* rgba);
	static Blend GetBlend(uint32_t polyFlags);

	std::unique_ptr<DrawQueue> Queue;
	bool LastPending = false;
	uint32_t LastEnd = 0; // In the queue
	std::vector<TextureCommand*> Updates; // Of this picture
	static bool Update(TextureCommand& c); // False: the other core has it
	vec4 FlashScale, FlashFog;

	// What follows belongs to the second core between Lock and Unlock
	int Width = 0, Height = 0;
	Counts Count;
	std::vector<uint16_t> Buffer; // Without Present
	uint16_t* Color = nullptr;
	struct { uint16_t* Picture = nullptr; Counts Count; } Complete;
	AlignedVector<uint16_t> Depth;
	std::vector<uint8_t> Stencil;
	uint8_t StencilRef = 0;

	// Clear only marks all pixels as bare, for opaque surfaces cover most of them, color and depth. The others are
	// cleared just before something reads them: a bit for each pixel.
	std::vector<uint32_t> Bare;
	int BareWords = 0; // In a line
	bool AnyBare = false;
	uint16_t BareColor = 0;
	void Cover(int y, int x0, int x1);
	void Settle(int y, int x0, int x1);
	void SettleAll();
	uint32_t Read[3] = {}; // The counts of MipCache at the end of the last picture

	SceneState Scene;
};
