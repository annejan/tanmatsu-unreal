
#include "Precomp.h"
#include "TraceAABBModel.h"
#include "Packages/Engine/Resources/Level/UModel.h"

CollisionHitList TraceAABBModel::Trace(UActor* owner, UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const dvec3& extents, bool visibilityOnly)
{
	Owner = owner;
	Model = model;
	CollisionHitList hits;
	Trace(origin, tmin, dirNormalized, tmax, extents, visibilityOnly, &Model->Nodes.front(), hits);
	std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.Fraction < b.Fraction; });
	return hits;
}

#ifdef SURREAL_BADGE
bool TraceAABBModel::SweepHull(FloatSweep& sweep, const vec3& origin, const BBox& box, const int32_t* planeList, int planeCount)
{
	if (!sweep.ClipPlane({ 1.0f, 0.0f, 0.0f, box.max.x - origin.x }) || !sweep.ClipPlane({ -1.0f, 0.0f, 0.0f, origin.x - box.min.x }) ||
		!sweep.ClipPlane({ 0.0f, 1.0f, 0.0f, box.max.y - origin.y }) || !sweep.ClipPlane({ 0.0f, -1.0f, 0.0f, origin.y - box.min.y }) ||
		!sweep.ClipPlane({ 0.0f, 0.0f, 1.0f, box.max.z - origin.z }) || !sweep.ClipPlane({ 0.0f, 0.0f, -1.0f, origin.z - box.min.z }))
		return false;

	static Array<vec4> planes;
	planes.clear();
	for (int i = 0; i < planeCount; i++)
	{
		const BspNode& node = Model->Nodes[planeList[i] & ~0x4000'0000];
		const vec4 plane(node.PlaneX, node.PlaneY, node.PlaneZ, node.PlaneW - (node.PlaneX * origin.x + node.PlaneY * origin.y + node.PlaneZ * origin.z));
		planes.push_back((planeList[i] & 0x4000'0000) ? -plane : plane);
		if (!sweep.ClipPlane(planes.back()))
			return false;
	}

	// Bevel planes at the edges of the hull: see below
	for (int i = 0; i < planeCount; i++)
	{
		const vec4& a = planes[i];
		for (int j = 0; j < i; j++)
		{
			const vec4& b = planes[j];
			if (a.x * b.x < 0.0f && !sweep.ClipBevel(a, b, { 1.0f, 0.0f, 0.0f })) return false;
			if (a.y * b.y < 0.0f && !sweep.ClipBevel(a, b, { 0.0f, 1.0f, 0.0f })) return false;
			if (a.z * b.z < 0.0f && !sweep.ClipBevel(a, b, { 0.0f, 0.0f, 1.0f })) return false;
		}
	}
	return true;
}
#endif

static Array<dvec4> planes; // Grr, memory allocations all over this codebase

void TraceAABBModel::Trace(const dvec3 origin, const double tmin, const dvec3 dirNormalized, const double tmax, const dvec3 extents, const bool visibilityOnly, BspNode* node, CollisionHitList& hits)
{
	const dvec3 target = origin + dirNormalized * tmax;
	const dvec3 extentspadded = extents * 1.1; // For numerical stability
#ifdef SURREAL_BADGE
	// The box around the whole sweep, with a margin: what lies outside cannot be hit
	const vec3 sweepMargin = vec3(extents) + 1.0f;
	const vec3 sweepStart(origin), sweepEnd(target), sweepVector(dirNormalized * tmax);
	const vec3 sweepMin(std::min(sweepStart.x, sweepEnd.x) - sweepMargin.x, std::min(sweepStart.y, sweepEnd.y) - sweepMargin.y, std::min(sweepStart.z, sweepEnd.z) - sweepMargin.z);
	const vec3 sweepMax(std::max(sweepStart.x, sweepEnd.x) + sweepMargin.x, std::max(sweepStart.y, sweepEnd.y) + sweepMargin.y, std::max(sweepStart.z, sweepEnd.z) + sweepMargin.z);
#endif
	BspNode* nodeStack[64];
	nodeStack[0] = node;
	int stackIndex = 1;
	do
	{
		node = nodeStack[--stackIndex];

		if (node->CollisionBound >= 0)
		{
			int32_t* hullIndexList = &Model->LeafHulls[node->CollisionBound];
			int hullPlanesCount = 0;
			while (hullIndexList[hullPlanesCount] >= 0)
				hullPlanesCount++;

			vec3* bboxStart = (vec3*)(&hullIndexList[hullPlanesCount + 1]);

			BBox bbox;
			bbox.min = bboxStart[0];
			bbox.max = bboxStart[1];

			// Shave off part of the box, or ammo pickups can fall through the floor
			float boxEpsilon = 0.1f;
			bbox.min += boxEpsilon;
			bbox.max -= boxEpsilon;

			bool nearSweep = true;
#ifdef SURREAL_BADGE
			nearSweep = bbox.min.x <= sweepMax.x && bbox.max.x >= sweepMin.x && bbox.min.y <= sweepMax.y && bbox.max.y >= sweepMin.y && bbox.min.z <= sweepMax.z && bbox.max.z >= sweepMin.z;
#endif
#ifdef SURREAL_BADGE
			if (nearSweep)
			{
				FloatSweep sweep(sweepVector, (float)tmax, vec3(extents));
				if (SweepHull(sweep, sweepStart, bbox, hullIndexList, hullPlanesCount))
				{
					const float t = sweep.HitFraction();
					if (t >= (float)tmin && t < (float)tmax)
						hits.push_back({ t, sweep.hitnormal, Owner, node, node });
				}
			}
			nearSweep = false;
#endif
			SweepCursor cursor(origin, dirNormalized, tmax, extents);
			if (nearSweep && cursor.ClipBoxPlanes(bbox))
			{
				// Grab the hull planes and flip the plane direction if the plane points in the wrong direction.
				planes.clear();
				for (int i = 0; i < hullPlanesCount; i++)
				{
					int32_t hullIndex = hullIndexList[i];
					bool hullFlip = !!(hullIndex & 0x4000'0000);
					hullIndex = hullIndex & ~0x4000'0000;
					BspNode* hullnode = &Model->Nodes[hullIndex];
					dvec4 hullplane((double)hullnode->PlaneX, (double)hullnode->PlaneY, (double)hullnode->PlaneZ, (double)hullnode->PlaneW);
					planes.push_back(hullFlip ? -hullplane : hullplane);
				}

				// AABB/hull sweep test.
				//
				// This is the same as a ray/hull sweep test, except with extended and bevel planes so that it works for AABB.
				//
				// The basic idea here is that you can find the solid line segment of a ray passing through the planes of a convex hull.
				// While we are not interested in the line segment itself, the start of the line segment will give us the the hit point.
				//
				// We can sweep with an AABB instead of a ray by moving the planes outwards by the extents of the AABB. This will produce
				// inaccuracies in the result, which we can reduce by adding bevel planes when the angle between the planes passes a threshold.

				// Check for collision for each hull plane
				for (int i = 0; i < hullPlanesCount; i++)
				{
					if (!cursor.ClipPlane(planes[i]))
					{
						break;
					}
				}

				// Check for collision for any bevel plane we need to insert at the hull edges
				for (int i = 0; i < hullPlanesCount; i++)
				{
					dvec4 plane0 = planes[i];
					for (int j = 0; j < i; j++)
					{
						dvec4 plane1 = planes[j];

						if ((plane0.x < 0.0 && plane1.x > 0.0) || (plane0.x > 0.0 && plane1.x < 0.0))
						{
							cursor.ClipBevel(plane0, plane1, dvec3(1.0, 0.0, 0.0));
						}
						if ((plane0.y < 0.0 && plane1.y > 0.0) || (plane0.y > 0.0 && plane1.y < 0.0))
						{
							cursor.ClipBevel(plane0, plane1, dvec3(0.0, 1.0, 0.0));
						}
						if ((plane0.z < 0.0 && plane1.z > 0.0) || (plane0.z > 0.0 && plane1.z < 0.0))
						{
							cursor.ClipBevel(plane0, plane1, dvec3(0.0, 0.0, 1.0));
						}
					}
				}

				// Did we hit anything?
				double t = cursor.HitFraction();
				if (t >= tmin && t < tmax)
				{
					CollisionHit hit = { (float)t, vec3(cursor.HitNormal()), Owner, node, node };
					hits.push_back(hit);
				}
			}
		}

		if (stackIndex < 64)
		{
			int startSide = NodeAABBOverlap(origin, extentspadded, node);
			int endSide = NodeAABBOverlap(target, extentspadded, node);

			if (node->Front >= 0 && (startSide <= 0 || endSide <= 0))
				nodeStack[stackIndex++] = &Model->Nodes[node->Front];

			if (node->Back >= 0 && (startSide >= 0 || endSide >= 0))
				nodeStack[stackIndex++] = &Model->Nodes[node->Back];
		}

	} while (stackIndex > 0);
}

double TraceAABBModel::TriangleAABBIntersect(const dvec3& from, const dvec3& to, const dvec3& extents, const dvec3* points)
{
	// Simplify check by re-orienting to center
	dvec3 v[3] =
	{
		points[0] - to,
		points[1] - to,
		points[2] - to
	};

	dvec3 f[3] =
	{
		v[1] - v[0],
		v[2] - v[1],
		v[0] - v[2]
	};

	// TODO: Optimize
	dvec3 a[9] =
	{
		{0, -f[0].z, f[0].y}, // a00
		{0, -f[1].z, f[1].y}, // a01
		{0, -f[2].z, f[2].y}, // a02
		{f[0].z, 0, -f[0].x}, // a10
		{f[1].z, 0, -f[1].x}, // a11
		{f[2].z, 0, -f[2].x}, // a12
		{-f[0].y, f[0].x, 0}, // a20
		{-f[1].y, f[1].x, 0}, // a21
		{-f[2].y, f[2].x, 0}  // a22
	};

	dvec3 p;
	double r;

	for (int i = 0; i < 9; i++)
	{
		p[0] = dot(v[0], a[i]);
		p[1] = dot(v[1], a[i]);
		p[2] = dot(v[2], a[i]);
		r = extents.x * std::abs(a[i].x) + extents.y * std::abs(a[i].y) + extents.z * std::abs(a[i].z);
	
		double m[2];
		m[0] = std::max(std::max(p[0], p[1]), p[2]);
		m[1] = std::min(std::min(p[0], p[1]), p[2]);
	
		if (std::max(-m[0], m[1]) > r)
			return 1.0;
	}

	// Test the three axes corresponding to the face normals of the AABB (category 1)
	if (std::max(std::max(v[0].x, v[1].x), v[2].x) < -extents[0] || std::min(std::min(v[0].x, v[1].x), v[2].x) > extents[0])
		return 1.0;

	if (std::max(std::max(v[0].y, v[1].y), v[2].y) < -extents[1] || std::min(std::min(v[0].y, v[1].y), v[2].y) > extents[1])
		return 1.0;

	if (std::max(std::max(v[0].z, v[1].z), v[2].z) < -extents[2] || std::min(std::min(v[0].z, v[1].z), v[2].z) > extents[2])
		return 1.0;

	// Test separating axis corresponding to triangle face normal (category 2)
	dvec3 pn = cross(f[0], f[1]);
	double pd = std::abs(dot(pn, v[0]));

	r = extents.x * std::abs(pn.x) + extents.y * std::abs(pn.y) + extents.z * std::abs(pn.z);
	if (pd > r)
		return 1.0;

	// Get intersection time
	double t = (pd / r);
	return t;
}

double TraceAABBModel::NodeAABBIntersect(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, const dvec3& extents, BspNode* node)
{
	if (node->NumVertices < 3 || (node->Surf >= 0 && Model->Surfaces[node->Surf].PolyFlags & PF_NotSolid))
		return tmax;

	dvec3 target = origin + dirNormalized * tmax;

	// Test if plane is actually crossed
	dvec3 extentspadded = extents * 1.1; // For numerical stability
	int startSide = NodeAABBOverlap(origin, extentspadded, node);
	int endSide = NodeAABBOverlap(origin + dirNormalized * tmax, extentspadded, node);
	if (startSide == 1 && endSide == 1)
		return tmax;

	BspVert* v = &Model->Vertices[node->VertPool];
	vec3* points = Model->Points.data();

	dvec3 p[3];
	p[0] = to_dvec3(points[v[0].Vertex]);
	p[1] = to_dvec3(points[v[1].Vertex]);

	double t = tmax;
	int count = node->NumVertices;
	for (int i = 2; i < count; i++)
	{
		p[2] = to_dvec3(points[v[i].Vertex]);
		double tval = TriangleAABBIntersect(origin, target, extents, p) * tmax;
		if (tval >= tmin)
			t = std::min(tval, t);
		p[1] = p[2];
	}
	return t;
}

// -1 = inside, 0 = intersects, 1 = outside
int TraceAABBModel::NodeAABBOverlap(const dvec3& center, const dvec3& extents, BspNode* node)
{
#ifdef SURREAL_BADGE
	// The P4 has no double in hardware. Only a close result needs it.
	{
		float e = (float)extents.x * std::abs(node->PlaneX) + (float)extents.y * std::abs(node->PlaneY) + (float)extents.z * std::abs(node->PlaneZ);
		float s = (float)center.x * node->PlaneX + (float)center.y * node->PlaneY + (float)center.z * node->PlaneZ - node->PlaneW;
		const float margin = 0.25f;
		if (s - e > margin) return -1;
		if (s + e < -margin) return 1;
		if (s - e < -margin && s + e > margin) return 0;
	}
#endif
	double e =
		extents.x * std::abs(node->PlaneX) +
		extents.y * std::abs(node->PlaneY) +
		extents.z * std::abs(node->PlaneZ);
	double s =
		center.x * node->PlaneX +
		center.y * node->PlaneY +
		center.z * node->PlaneZ -
		node->PlaneW;
	if (s - e > 0)
		return -1;
	else if (s + e < 0)
		return 1;
	else
		return 0;
}
