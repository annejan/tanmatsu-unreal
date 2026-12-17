#pragma once

#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"

class TraceAABBModel
{
public:
	CollisionHitList Trace(UActor* owner, UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const dvec3& extents, bool visibilityOnly);

private:
	void Trace(const dvec3 origin, const double tmin, const dvec3 dirNormalized, const double tmax, const dvec3 extents, const bool visibilityOnly, BspNode* node, CollisionHitList& hits);
	double TriangleAABBIntersect(const dvec3& origin, const dvec3& target, const dvec3& extents, const dvec3* points);
	double NodeAABBIntersect(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const dvec3& extents, BspNode* node);

	int NodeAABBOverlap(const dvec3& center, const dvec3& extents, BspNode* node);
#ifdef SURREAL_BADGE
	// The P4 has no double in hardware. Only a close result needs it.
	int NodeAABBOverlap(const vec3& center, const vec3& extents, const dvec3& exactCenter, const dvec3& exactExtents, BspNode* node)
	{
		float e = extents.x * std::abs(node->PlaneX) + extents.y * std::abs(node->PlaneY) + extents.z * std::abs(node->PlaneZ);
		float s = center.x * node->PlaneX + center.y * node->PlaneY + center.z * node->PlaneZ - node->PlaneW;
		const float margin = 0.02f;
		if (s - e > margin) return -1;
		if (s + e < -margin) return 1;
		if (s - e < -margin && s + e > margin) return 0;
		return NodeAABBOverlap(exactCenter, exactExtents, node);
	}
#endif

	struct SweepCursor
	{
		SweepCursor(const dvec3& origin, const dvec3& dir, double tmax, const dvec3& extents) : start(origin), end(origin + dir * tmax), tmax(tmax), extents(extents)
		{
		}

		bool ClipPlane(const dvec4& plane)
		{
			// Push out plane by the extents of the AABB
			double aabbpushout = std::abs(plane.x * extents.x) + std::abs(plane.y * extents.y) + std::abs(plane.z * extents.z);

			double dist0 = plane.x * start.x + plane.y * start.y + plane.z * start.z - plane.w;
			double dist1 = plane.x * end.x + plane.y * end.y + plane.z * end.z - plane.w;
			double planeFrontFace = dist0 - dist1;

			// Is the AABB intersecting with the plane?
			double aabbdist = dist0 - aabbpushout;
			if (dist0 > dist1 && aabbdist >= -aabbpushout && aabbdist < 0.0)
				aabbdist = 0.0;

			// Where did we hit the plane?
			double t = aabbdist / (dist0 - dist1);

			if (planeFrontFace > 0.00001) // Plane normal is pointing towards our movement direction. Update the start hit location for the line segment
			{
				if (t > tstart)
				{
					tstart = t;
					hitnormal = plane.xyz();
				}
			}
			else if (planeFrontFace < -0.00001) // Plane normal is pointing away from our movement direction. Update the end hit location for the line segment
			{
				tend = std::min(t, tend);
			}
			else if (dist0 > aabbpushout && dist1 > aabbpushout) // Line segment never hits our plane
			{
				nohit = true;
				return false;
			}

			if (tstart < tend)
			{
				return true;
			}
			else
			{
				nohit = true;
				return false;
			}
		}

		bool ClipBevel(const dvec4& plane0, const dvec4& plane1, const dvec3& bevelDirection)
		{
			dvec3 cross1 = cross(bevelDirection, plane0.xyz());
			dvec3 cross2 = cross(bevelDirection, plane1.xyz());
			if (dot(cross1, cross2) > 0.00001)
			{
				dvec3 linedir = cross(plane0.xyz(), plane1.xyz());
				double length2 = dot(linedir, linedir);
				if (length2 >= 0.000001)
				{
					dvec3 point = (plane0.w * cross(plane1.xyz(), linedir) + plane1.w * cross(linedir, plane0.xyz())) / length2;
					linedir = normalize(linedir);

					dvec3 normal = normalize(cross(bevelDirection, linedir));
					if (dot(plane0.xyz(), normal) < 0.0)
					{
						normal = -normal;
					}

					dvec4 bevelplane(normal, dot(point, normal));
					if (!ClipPlane(bevelplane))
					{
						return false;
					}
				}
			}
			return true;
		}

		bool ClipBoxPlanes(const BBox& box)
		{ 
			// Treat the sides of each AABB as a plane
			dvec4 boxPlanes[] =
			{
				{ 1.0,  0.0,  0.0,  box.max.x},
				{-1.0,  0.0,  0.0, -box.min.x},
				{ 0.0,  1.0,  0.0,  box.max.y},
				{ 0.0, -1.0,  0.0, -box.min.y},
				{ 0.0,  0.0,  1.0,  box.max.z},
				{ 0.0,  0.0, -1.0, -box.min.z}
			};

			for (int i = 0; i < 6; i++)
			{
				if (!ClipPlane(boxPlanes[i]))
					return false;
			}

			return true;
		}

		double HitFraction()
		{
			if (!nohit && tstart > -1.0 && tstart < tend && tend > 0.0)
			{
				return std::max(tstart * tmax - 0.1, 0.0);
			}
			else
			{
				return tmax;
			}
		}

		dvec3 HitNormal()
		{
			return hitnormal;
		}

	private:
		dvec3 start;
		dvec3 end;
		double tstart = -1.0;
		double tend = 2.0;
		double tmax;
		dvec3 extents;
		dvec3 hitnormal = { 0.0, 0.0, 0.0 };
		bool nohit = false;
	};

#ifdef SURREAL_BADGE
	// The same sweep in float: the P4 has no double in hardware. All places are relative to the
	// start of the sweep, so that the numbers stay small, and the first plane that shows a miss ends it.
	struct FloatSweep
	{
		FloatSweep(const vec3& sweep, float tmax, const vec3& extents) : end(sweep), tmax(tmax), extents(extents) { }

		// False: no hit
		bool ClipPlane(const vec4& plane)
		{
			const float pushout = std::abs(plane.x * extents.x) + std::abs(plane.y * extents.y) + std::abs(plane.z * extents.z);
			const float dist0 = -plane.w;
			const float front = -(plane.x * end.x + plane.y * end.y + plane.z * end.z); // dist0 - dist1
			float dist = dist0 - pushout;
			if (front > 0.0f && dist >= -pushout && dist < 0.0f)
				dist = 0.0f;
			if (front > 0.00001f)
			{
				const float t = dist / front;
				if (t > tstart)
				{
					tstart = t;
					hitnormal = plane.xyz();
				}
			}
			else if (front < -0.00001f)
				tend = std::min(dist / front, tend);
			else if (dist0 > pushout && dist0 - front > pushout)
				return false;
			return tstart < tend;
		}

		bool ClipBevel(const vec4& plane0, const vec4& plane1, const vec3& direction)
		{
			const vec3 n0 = plane0.xyz(), n1 = plane1.xyz();
			if (dot(cross(direction, n0), cross(direction, n1)) <= 0.00001f) return true;
			vec3 line = cross(n0, n1);
			const float length2 = dot(line, line);
			if (length2 < 0.000001f) return true;
			const vec3 point = (plane0.w * cross(n1, line) + plane1.w * cross(line, n0)) / length2;
			vec3 normal = normalize(cross(direction, line));
			if (dot(n0, normal) < 0.0f) normal = -normal;
			return ClipPlane(vec4(normal, dot(point, normal)));
		}

		float HitFraction() const { return tstart > -1.0f && tend > 0.0f ? std::max(tstart * tmax - 0.1f, 0.0f) : tmax; }

		vec3 end;
		float tstart = -1.0f, tend = 2.0f, tmax;
		vec3 extents;
		vec3 hitnormal = { 0.0f };
	};
	bool SweepHull(FloatSweep& sweep, const vec3& origin, const BBox& box, const int32_t* planeList, int planeCount);
#endif

	UActor* Owner = nullptr;
	UModel* Model = nullptr;
};
