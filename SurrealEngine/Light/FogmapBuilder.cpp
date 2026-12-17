
#include "Precomp.h"
#include "FogmapBuilder.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Actors/UActor.h"
#include "RenderDevice/RenderDevice.h"
#include "Math/hsb.h"

#ifndef NOSSE
#include <immintrin.h>
#endif

void FogmapBuilder::Setup(UModel* model, const Coords& mapCoords, int lightMap, UZoneInfo* zoneActor)
{
	const LightMapIndex& lmindex = model->LightMap[lightMap];

	width = lmindex.UClamp;
	height = lmindex.VClamp;

	// Stop allocations over time by building up a reserve

	size_t size = (size_t)width * height;
#ifdef SURREAL_BADGE
	if (rows.size() < (size_t)height)
		rows.resize(height);
#else
	if (points.size() < size)
		points.resize(size);
#endif
	if (fogcolors.size() < size)
		fogcolors.resize(size);

	CalcWorldLocations(mapCoords, lmindex);

	// Initialize fogmap with full transparency

	std::fill(fogcolors.begin(), fogcolors.begin() + size, vec4(0.0f));
}

void FogmapBuilder::UpdateFogInfo(UActor* light)
{
	if (light->FogInfo.brightness < 0.0f)
	{
		light->FogInfo.fogcolor = hsbtorgb(light->LightHue(), light->LightSaturation(), 128);
		light->FogInfo.brightness = light->LightBrightness() * (1.0f / 255.0f) * light->VolumeBrightness() * (1.0f / 64.0f);
		light->FogInfo.fog = light->VolumeFog() * (1.0f / 255.0f);
		light->FogInfo.radius = light->WorldVolumetricRadius();
		light->FogInfo.location = light->Location();
	}
}

void FogmapBuilder::AddLight(UActor* light, vec3 view)
{
	UpdateFogInfo(light);

	vec3 fogcolor = light->FogInfo.fogcolor;
	float brightness = light->FogInfo.brightness;

	float fog = light->FogInfo.fog;
	float radius = light->FogInfo.radius;
	vec3 lightpos = light->FogInfo.location;

#ifdef SURREAL_BADGE
	// The sums of SphereDensity, with the square roots and divisions only for rays that meet the sphere
	const vec3 rc = (view - lightpos) * (1.0f / radius);
	const float c = dot(rc, rc) - 1.0f;
	const float scale = 3.0f / 4.0f * 4.0f * brightness;
	for (int y = 0; y < height; y++)
	{
		vec3 ray = rows[y].Start - view;
		const vec3 step = rows[y].Step;
		float along = dot(ray, rc);
		const float alongStep = dot(step, rc);
		vec4* dest = fogcolors.data() + (size_t)y * width;
		for (vec4* end = dest + width; dest != end; dest++, ray += step, along += alongStep)
		{
			const float depth2 = dot(ray, ray);
			if (along * along < c * depth2 || (c > 0.0f && along > 0.0f)) continue; // Beside the sphere, or the sphere is behind the camera
			const float depth = std::sqrt(depth2), b = along / depth;
			const float h = std::sqrt(std::max(b * b - c, 0.0f));
			const float t1 = std::max(-b - h, 0.0f), t2 = std::min(-b + h, depth / radius);
			if (t2 <= t1) continue;
			const float i1 = t1 * (c + t1 * (b + t1 * (1.0f / 3.0f))), i2 = t2 * (c + t2 * (b + t2 * (1.0f / 3.0f)));
			const float fogamount = std::min((i1 - i2) * scale, 1.0f);
			const float alpha = std::min(fogamount * fog * 2.0f, 1.0f);
			const float invalpha = 1.0f - alpha;
			dest->r = std::min(fogcolor.r * fogamount + dest->r * invalpha, 1.0f);
			dest->g = std::min(fogcolor.g * fogamount + dest->g * invalpha, 1.0f);
			dest->b = std::min(fogcolor.b * fogamount + dest->b * invalpha, 1.0f);
			dest->a = std::min(dest->a + alpha, 1.0f);
		}
	}
	return;
#endif

	size_t size = (size_t)width * height;
	const vec3* locations = WorldLocations();
	vec4* dest = fogcolors.data();
	for (size_t i = 0; i < size; i++)
	{
		vec3 rayDirection = locations[i] - view;
#ifndef NOSSE
		float depth = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(dot(rayDirection, rayDirection))));
#else
		float depth = std::sqrt(dot(rayDirection, rayDirection));
#endif
		rayDirection *= (1.0f / depth);

		float fogamount = std::min(SphereDensity(view, rayDirection, lightpos, radius, depth) * 4.0f * light->FogInfo.brightness, 1.0f);
		float alpha = std::min(fogamount * fog * 2.0f, 1.0f);
		float invalpha = 1.0f - alpha;
		dest[i].r = std::min(fogcolor.r * fogamount + dest[i].r * invalpha, 1.0f);
		dest[i].g = std::min(fogcolor.g * fogamount + dest[i].g * invalpha, 1.0f);
		dest[i].b = std::min(fogcolor.b * fogamount + dest[i].b * invalpha, 1.0f);
		dest[i].a = std::min(dest[i].a + alpha, 1.0f);
	}
}

// The MIT License
// https://www.youtube.com/c/InigoQuilez
// https://iquilezles.org/
// Copyright (c) 2015 Inigo Quilez
//
// Analytically integrating quadratically decaying participating media within a sphere.
// Related info: https://iquilezles.org/articles/spherefunctions
//
float FogmapBuilder::SphereDensity(const vec3& rayOrigin, const vec3& rayDirection, const vec3& sphereCenter, float sphereRadius, float dbuffer)
{
	// normalize the problem to the canonical sphere
	float rcp_radius = 1.0f / sphereRadius;
	float ndbuffer = dbuffer * rcp_radius;
	//vec3 rc = (rayOrigin - sphereCenter) * rcp_radius;
	float rc_x = (rayOrigin.x - sphereCenter.x) * rcp_radius;
	float rc_y = (rayOrigin.y - sphereCenter.y) * rcp_radius;
	float rc_z = (rayOrigin.z - sphereCenter.z) * rcp_radius;

	// find intersection with sphere
	float b = rayDirection.x * rc_x + rayDirection.y * rc_y + rayDirection.z * rc_z; // dot(rayDirection, rc)
	float c = rc_x * rc_x + rc_y * rc_y + rc_z * rc_z - 1.0f; // dot(rc, rc) - 1.0f
	float h = b * b - c;

	// not intersecting
	if (h < 0.0f) return 0.0f;

#ifndef NOSSE
	h = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(h)));
#else
	h = std::sqrt(h);
#endif

	//return h*h*h;

	float t1 = -b - h;
	float t2 = -b + h;

	// not visible (behind camera or behind ndbuffer)
	if (t2 < 0.0f || t1 > ndbuffer) return 0.0f;

	// clip integration segment from camera to ndbuffer
	t1 = std::max(t1, 0.0f);
	t2 = std::min(t2, ndbuffer);

	// analytical integration of an inverse squared density
	float i1 = -(c * t1 + b * t1 * t1 + t1 * t1 * t1 * (1.0f / 3.0f));
	float i2 = -(c * t2 + b * t2 * t2 + t2 * t2 * t2 * (1.0f / 3.0f));
	return (i2 - i1) * (3.0f / 4.0f);
}

void FogmapBuilder::CalcWorldLocations(Coords MapCoords, const LightMapIndex& lmindex)
{
	// Note: this could be simplified a lot for better performance

	// Allow optimizer to move them into registers
	int width = this->width;
	int height = this->height;

	float UDot = dot(MapCoords.XAxis, MapCoords.Origin);
	float VDot = dot(MapCoords.YAxis, MapCoords.Origin);
	float LMUPan = UDot + lmindex.PanX - 0.5f * lmindex.UScale;
	float LMVPan = VDot + lmindex.PanY - 0.5f * lmindex.VScale;
	float LMUMult = 1.0f / lmindex.UScale;
	float LMVMult = 1.0f / lmindex.VScale;

	vec3 p[3] =
	{
		MapCoords.Origin,
		MapCoords.Origin + MapCoords.XAxis,
		MapCoords.Origin + MapCoords.YAxis
	};

	vec2 uv[3];
	for (int j = 0; j < 3; j++)
	{
		uv[j] =
		{
			(dot(MapCoords.XAxis, p[j]) - LMUPan) * LMUMult,
			(dot(MapCoords.YAxis, p[j]) - LMVPan) * LMVMult
		};
	}

	float leftDX = uv[2].x - uv[0].x;
	float leftDY = uv[2].y - uv[0].y;
	float leftStep = leftDX / leftDY;
	float rightDX = uv[2].x - uv[1].x;
	float rightDY = uv[2].y - uv[1].y;
	float rightStep = rightDX / rightDY;

	for (int y = 0; y < height; y++)
	{
		float x0 = uv[0].x + leftStep * (y + 0.5f - uv[0].y) + 0.5f;
		float x1 = uv[1].x + rightStep * (y + 0.5f - uv[1].y) + 0.5f;
		float t0 = (y + 0.5f - uv[0].y) / leftDY;
		float t1 = (y + 0.5f - uv[1].y) / rightDY;
		vec3 p0 = mix(p[0], p[2], t0);
		vec3 p1 = mix(p[1], p[2], t1);
		if (x1 < x0)
		{
			std::swap(x0, x1);
			std::swap(p0, p1);
		}

#ifdef SURREAL_BADGE
		const float across = 1.0f / (x1 - x0);
		rows[y] = { mix(p0, p1, (0.5f - x0) * across), (p1 - p0) * across };
		continue;
#endif
		vec3* dest = &points[y * width];
		for (int i = 0; i < width; i++)
		{
			float t = (i + 0.5f - x0) / (x1 - x0);
			dest[i] = mix(p0, p1, t);
		}
	}
}
