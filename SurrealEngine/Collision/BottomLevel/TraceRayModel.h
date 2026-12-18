#pragma once

#include "Packages/Engine/Resources/Level/ULevel.h"

class TraceRayModel
{
public:
	CollisionHitList Trace(UActor* owner, UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly);
	bool TraceAnyHit(UActor* owner, UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly);

private:
	void Trace(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly, BspNode* node, CollisionHitList& hits);
	bool TraceAnyHit(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly, BspNode* node);

	double NodeRayIntersect(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, BspNode* node);
	double TriangleRayIntersect(const dvec3& origin, const dvec3& dirNormalized, double tmax, const dvec3* points);

#ifdef SURREAL_BADGE
	bool TraceAnyHitFloat(const vec3& origin, float tmin, const vec3& dir, float tmax, bool visibilityOnly, BspNode* node);
	bool NodeAnyHitFloat(const vec3& origin, float tmin, const vec3& dir, float tmax, BspNode* node);
	// The ray of Trace in float, made once: converting double to float is a call on the P4 too
	vec3 FloatOrigin, FloatTarget, FloatDir;
#endif

	UActor* Owner = nullptr;
	UModel* Model = nullptr;
};
