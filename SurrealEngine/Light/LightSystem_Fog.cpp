
#include "Precomp.h"
#include "LightSystem.h"
#include "RenderDevice/RenderDevice.h"
#include "FogmapBuilder.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Info//UZoneInfo.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/UPolys.h"
#include "Engine.h"
#include "Render/RenderSubsystem.h"
#include "Math/hsb.h"

#ifndef NOSSE
#include <immintrin.h>
#endif

// Don't render the fog in debug builds as we'd rather have a higher frame rate
#if defined(DEBUG) || defined(_DEBUG)
#define NOFOG
#endif

TextureInfo LightSystem::GetMoverFogmap(UMover* mover, const Poly& poly, UZoneInfo* zoneActor, UModel* model)
{
	Coords localCoords;
	localCoords.Origin = -poly.Base;
	localCoords.XAxis = poly.TextureU;
	localCoords.YAxis = poly.TextureV;
	localCoords.ZAxis = poly.Normal;

	vec3 moverLocation = mover->Location();// mover->BasePos() + mover->KeyPos()[mover->BrushRaytraceKey()];
	Rotator moverRotation = mover->Rotation();// mover->BaseRot() + mover->KeyRot()[mover->BrushRaytraceKey()];
	mat4 objectToWorld = mat4::translate(moverLocation) * Coords::Rotation(moverRotation).ToMatrix() * mat4::scale(mover->MainScale().Scale) * mat4::translate(-mover->PrePivot()) * localCoords.ToMatrix();
	Coords worldCoords = Coords::FromMatrix(objectToWorld);
	return GetFogmap(model, poly.BrushPolyIndex, worldCoords, zoneActor);
}

TextureInfo LightSystem::GetLevelFogmap(BspSurface& surface, UZoneInfo* zoneActor, UModel* model)
{
	Coords mapCoords;
	mapCoords.Origin = model->Points[surface.pBase];
	mapCoords.XAxis = model->Vectors[surface.vTextureU];
	mapCoords.YAxis = model->Vectors[surface.vTextureV];
	mapCoords.ZAxis = model->Vectors[surface.vNormal];
	return GetFogmap(model, surface.LightMap, mapCoords, zoneActor, surface.Center, surface.Radius);
}

TextureInfo LightSystem::GetFogmap(UModel* model, int lightmapIndex, const Coords& coords, UZoneInfo* zoneActor, const vec3& center, float radius)
{
#ifdef NOFOG
	return {};
#else
	if (!zoneActor || !zoneActor->bFogZone() || lightmapIndex < 0)
		return {};

#ifdef SURREAL_BADGE
	// Only the fog between the camera and the surface. Most surfaces have none, and then no fog map.
	FogBallsInFront.clear();
	for (UActor* light : FogBalls)
	{
		if (light->FogInfo.brightness < 0.0f)
			FogmapBuilder::UpdateFogInfo(light);
		if (light->FogInfo.brightness > 0.0f && light->FogInfo.radius > 0.0001f &&
			(radius < 0.0f || IsFogballBetweenCameraAndMesh(engine->CameraLocation, center, radius, light->FogInfo.location, light->FogInfo.radius)))
			FogBallsInFront.push_back(light);
	}
	if (FogBallsInFront.empty())
		return {};
#endif

	uint32_t ambientID = (((uint32_t)zoneActor->AmbientHue()) << 16) | (((uint32_t)zoneActor->AmbientSaturation()) << 8) | (uint32_t)zoneActor->AmbientBrightness();
	uint64_t cacheID = (((uint64_t)model->LightMap[lightmapIndex].LMCacheID) << 32) | (((uint64_t)ambientID) << 8) | 2;

	const LightMapIndex& lmindex = model->LightMap[lightmapIndex];
	auto& fogtex = fogtextures[cacheID];
	std::unique_ptr<LightmapTexture>& fogtexture = fogtex.second;
	if (!fogtexture)
	{
#ifdef SURREAL_BADGE
		fogtexture = std::make_unique<LightmapTexture>();
		fogtexture->Format = TextureFormat::BGRA8;
		fogtexture->Mip.Width = lmindex.UClamp;
		fogtexture->Mip.Height = lmindex.VClamp;
#elif 1 // Float high quality lightmaps
		UnrealMipmap fogmip;
		fogmip.Width = lmindex.UClamp;
		fogmip.Height = lmindex.VClamp;
		fogmip.Data.resize((size_t)fogmip.Width * fogmip.Height * sizeof(vec4));

		fogtexture = std::make_unique<LightmapTexture>();
		fogtexture->Format = TextureFormat::RGBA32_F;
		fogtexture->Mip = std::move(fogmip);
#else // Low quality lightmaps like UE1 got them
		UnrealMipmap fogmip;
		fogmip.Width = lmindex.UClamp;
		fogmip.Height = lmindex.VClamp;
		fogmip.Data.resize((size_t)fogmip.Width * fogmip.Height * 4);

		fogtexture = std::make_unique<LightmapTexture>();
		fogtexture->Format = TextureFormat::BGRA8_LM;
		fogtexture->Mip = std::move(fogmip);
#endif
	}

	bool firstDrawThisScene = false;
	if (fogtex.first != FrameCounter)
	{
		firstDrawThisScene = true;
		fogtex.first = FrameCounter;
	}

	if (firstDrawThisScene)
	{
#ifdef SURREAL_BADGE
		UpdateFogmapTexture((uint32_t*)fogtexture->NextMip().Data.data(), model, coords, lightmapIndex, zoneActor);
#else
		UpdateFogmapTexture((uint32_t*)fogtexture->Mip.Data.data(), model, coords, lightmapIndex, zoneActor);
#endif
	}

	TextureInfo texinfo;
	texinfo.CacheID = cacheID;
	texinfo.bRealtimeChanged = firstDrawThisScene;
	texinfo.Format = fogtexture->Format;
#ifdef SURREAL_BADGE
	texinfo.Mips = &fogtexture->CurrentMip();
#else
	texinfo.Mips = &fogtexture->Mip;
#endif
	texinfo.NumMips = 1;
	texinfo.USize = texinfo.Mips[0].Width;
	texinfo.VSize = texinfo.Mips[0].Height;
	texinfo.Pan = { lmindex.PanX, lmindex.PanY };
	texinfo.UScale = lmindex.UScale;
	texinfo.VScale = lmindex.VScale;
	return texinfo;
#endif
}

void LightSystem::UpdateFogmapTexture(uint32_t* dest, UModel* model, const Coords& mapCoords, int lightMap, UZoneInfo* zoneActor)
{
#ifdef SURREAL_BADGE
	static FogmapBuilder builder; // Keeps its buffers
#else
	FogmapBuilder builder;
#endif
	builder.Setup(model, mapCoords, lightMap, zoneActor);

#ifdef SURREAL_BADGE
	for (UActor* light : FogBallsInFront)
#else
	for (UActor* light : FogBalls)
#endif
	{
		builder.AddLight(light, engine->CameraLocation);
	}

#ifdef SURREAL_BADGE
	size_t size = (size_t)builder.Width() * builder.Height();
	const vec4* src = builder.Pixels();
	for (size_t i = 0; i < size; i++)
	{
		if (src[i].a == 0.0f) { dest[i] = 0; continue; }
		auto bits = [](float v) { return (uint32_t)(clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
		dest[i] = (bits(src[i].a) << 24) | (bits(src[i].r) << 16) | (bits(src[i].g) << 8) | bits(src[i].b);
	}
#elif 1 // Float high quality lightmaps
	size_t size = (size_t)builder.Width() * builder.Height();
	const vec4* src = builder.Pixels();
	memcpy(dest, src, size * sizeof(vec4));
#else // Low quality lightmaps like UE1 got them
	size_t size = (size_t)builder.Width() * builder.Height();
	const vec4* src = builder.Pixels();
	for (size_t i = 0; i < size; i++)
	{
		const vec4& color = src[i];

		uint32_t red = (uint32_t)clamp(src[i].r * 127.0f + 0.5f, 0.0f, 127.0f);
		uint32_t green = (uint32_t)clamp(src[i].g * 127.0f + 0.5f, 0.0f, 127.0f);
		uint32_t blue = (uint32_t)clamp(src[i].b * 127.0f + 0.5f, 0.0f, 127.0f);
		uint32_t alpha = (uint32_t)clamp(src[i].a * 127.0f + 0.5f, 0.0f, 127.0f);

		dest[i] = (alpha << 24) | (red << 16) | (green << 8) | blue;
	}
#endif
}
