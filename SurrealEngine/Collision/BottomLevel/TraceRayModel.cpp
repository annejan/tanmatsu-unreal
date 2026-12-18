
#include "Precomp.h"
#include "TraceRayModel.h"
#include "Packages/Engine/Resources/Level/UModel.h"

CollisionHitList TraceRayModel::Trace(UActor* owner, UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly)
{
	Owner = owner;
	Model = model;
#ifdef SURREAL_BADGE
	FloatOrigin = vec3(origin);
	FloatDir = vec3(dirNormalized);
	FloatTarget = FloatOrigin + FloatDir * (float)tmax;
#endif
	CollisionHitList hits;
	Trace(origin, tmin, dirNormalized, tmax, visibilityOnly, &Model->Nodes.front(), hits);
	hits.stable_sort([](const auto& a, const auto& b) { return a.Fraction < b.Fraction; });
	return hits;
}

bool TraceRayModel::TraceAnyHit(UActor* owner, UModel* model, const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly)
{
	Owner = owner;
	Model = model;
#ifdef SURREAL_BADGE
	return TraceAnyHitFloat(vec3(origin), (float)tmin, vec3(dirNormalized), (float)tmax, visibilityOnly, &Model->Nodes.front());
#endif
	return TraceAnyHit(origin, tmin, dirNormalized, tmax, visibilityOnly, &Model->Nodes.front());
}

void TraceRayModel::Trace(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly, BspNode* node, CollisionHitList& hits)
{
	BspNode* polynode = node;
	while (true)
	{
		if (!visibilityOnly || (polynode->NodeFlags & NF_NotVisBlocking) == 0)
		{
			double t = NodeRayIntersect(origin, tmin, dirNormalized, tmax, polynode);
			if (t >= tmin && t < tmax)
			{
				CollisionHit hit = { (float)t, vec3(node->PlaneX, node->PlaneY, node->PlaneZ), Owner, polynode, node };
				if (dot(to_dvec3(hit.Normal), dirNormalized) > 0.0)
					hit.Normal = -hit.Normal;
				hits.push_back(hit);
			}
		}

		if (polynode->Plane < 0) break;
		polynode = &Model->Nodes[polynode->Plane];
	}

#ifdef SURREAL_BADGE
	// In float with a margin: near the plane both sides are visited, as in double
	const vec3& o = FloatOrigin;
	const vec3& target = FloatTarget;
	const float margin = 0.5f;
	float fromSide = o.x * node->PlaneX + o.y * node->PlaneY + o.z * node->PlaneZ - node->PlaneW;
	float toSide = target.x * node->PlaneX + target.y * node->PlaneY + target.z * node->PlaneZ - node->PlaneW;
	fromSide = std::abs(fromSide) < margin ? 0.0f : fromSide;
	toSide = std::abs(toSide) < margin ? 0.0f : toSide;
#else
	dvec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
	double fromSide = dot(dvec4(origin, 1.0), plane);
	double toSide = dot(dvec4(origin + dirNormalized * tmax, 1.0), plane);
#endif

	if (node->Front >= 0 && (fromSide >= 0.0 || toSide >= 0.0))
		Trace(origin, tmin, dirNormalized, tmax, visibilityOnly, &Model->Nodes[node->Front], hits);
	if (node->Back >= 0 && (fromSide <= 0.0 || toSide <= 0.0))
		Trace(origin, tmin, dirNormalized, tmax, visibilityOnly, &Model->Nodes[node->Back], hits);
}

bool TraceRayModel::TraceAnyHit(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, bool visibilityOnly, BspNode* node)
{
	BspNode* polynode = node;
	while (true)
	{
		if (!visibilityOnly || (polynode->NodeFlags & NF_NotVisBlocking) == 0)
		{
			double t = NodeRayIntersect(origin, tmin, dirNormalized, tmax, polynode);
			if (t >= tmin && t < tmax)
				return true;
		}

		if (polynode->Plane < 0) break;
		polynode = &Model->Nodes[polynode->Plane];
	}

	dvec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
	double fromSide = dot(dvec4(origin, 1.0), plane);
	double toSide = dot(dvec4(origin + dirNormalized * tmax, 1.0), plane);

	if (node->Front >= 0 && (fromSide >= 0.0 || toSide >= 0.0) && TraceAnyHit(origin, tmin, dirNormalized, tmax, visibilityOnly, &Model->Nodes[node->Front]))
		return true;
	else if (node->Back >= 0 && (fromSide <= 0.0 || toSide <= 0.0) && TraceAnyHit(origin, tmin, dirNormalized, tmax, visibilityOnly, &Model->Nodes[node->Back]))
		return true;
	else
		return false;
}

double TraceRayModel::NodeRayIntersect(const dvec3& origin, double tmin, const dvec3& dirNormalized, double tmax, BspNode* node)
{
	if (node->NumVertices < 3 || (node->Surf >= 0 && Model->Surfaces[node->Surf].PolyFlags & PF_NotSolid))
		return tmax;

#ifdef SURREAL_BADGE
	// The P4 has no double in hardware. First in float, with margins: what clearly misses
	// returns here, all else goes on in double as before, so the result does not change.
	{
		const vec3& o = FloatOrigin;
		const vec3& d = FloatDir;
		const vec3& target = FloatTarget;
		const float fs = o.x * node->PlaneX + o.y * node->PlaneY + o.z * node->PlaneZ - node->PlaneW;
		const float ts = target.x * node->PlaneX + target.y * node->PlaneY + target.z * node->PlaneZ - node->PlaneW;
		const float margin = 0.5f;
		if ((fs > margin && ts > margin) || (fs < -margin && ts < -margin))
			return tmax;

		const BspVert* fv = &Model->Vertices[node->VertPool];
		const vec3* fp = Model->Points.data();
		const vec3& p0 = fp[fv[0].Vertex];
		const vec3 T = o - p0;
		vec3 e1 = fp[fv[1].Vertex] - p0;
		bool near = false;
		for (int i = 2; i < node->NumVertices && !near; i++)
		{
			const vec3 e2 = fp[fv[i].Vertex] - p0;
			const vec3 P = cross(d, e2);
			const float det = dot(e1, P);
			// A ray that grazes the triangle's plane: leave it to the double code
			if (det * det <= 1e-6f * dot(e1, e1) * dot(e2, e2))
			{
				near = true;
				break;
			}
			const float inv_det = 1.0f / det;
			const float u = dot(T, P) * inv_det;
			const float edge = 0.01f;
			if (u >= -edge && u <= 1.0f + edge)
			{
				const float w = dot(d, cross(T, e1)) * inv_det;
				near = w >= -edge && u + w <= 1.0f + edge;
			}
			e1 = e2;
		}
		if (!near)
			return tmax;
	}
#endif

	// Test if plane is actually crossed.
	dvec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
	double fromSide = dot(dvec4(origin, 1.0), plane);
	double toSide = dot(dvec4(origin + dirNormalized * tmax, 1.0), plane);
	if ((fromSide > 0.0 && toSide > 0.0) || (fromSide < 0.0 && toSide < 0.0))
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
		double tval = TriangleRayIntersect(origin, dirNormalized, tmax, p);
		if (tval >= tmin)
			t = std::min(tval, t);
		p[1] = p[2];
	}
	return t;
}

double TraceRayModel::TriangleRayIntersect(const dvec3& origin, const dvec3& dirNormalized, double tmax, const dvec3* p)
{
	// Moeller-Trumbore ray-triangle intersection algorithm:

	// Find vectors for two edges sharing p[0]
	dvec3 e1 = p[1] - p[0];
	dvec3 e2 = p[2] - p[0];

	// Begin calculating determinant - also used to calculate u parameter
	dvec3 P = cross(dirNormalized, e2);
	double det = dot(e1, P);

	// Backface check
	//if (det < 0.0)
	//	return tmax;

	// If determinant is near zero, ray lies in plane of triangle
	if (det > -FLT_EPSILON && det < FLT_EPSILON)
		return tmax;

	double inv_det = 1.0 / det;

	// Calculate distance from p[0] to ray origin
	dvec3 T = origin - p[0];

	// Calculate u parameter and test bound
	double u = dot(T, P) * inv_det;

	// Check if the intersection lies outside of the triangle
	if (u < 0.f || u > 1.f)
		return tmax;

	// Prepare to test v parameter
	dvec3 Q = cross(T, e1);

	// Calculate V parameter and test bound
	double v = dot(dirNormalized, Q) * inv_det;

	// The intersection lies outside of the triangle
	if (v < 0.f || u + v  > 1.f)
		return tmax;

	double t = dot(e2, Q) * inv_det;
	if (t <= FLT_EPSILON)
		return tmax;

	// Return hit location on triangle in barycentric coordinates
	// barycentricB = u;
	// barycentricC = v;

	return std::min(t, tmax);
}

#ifdef SURREAL_BADGE
// TraceAnyHit, NodeRayIntersect and TriangleRayIntersect in single precision, for a yes or no: the P4
// has no double in hardware. Coplanar nodes share the plane, so its distances are needed only once.
bool TraceRayModel::TraceAnyHitFloat(const vec3& origin, float tmin, const vec3& dir, float tmax, bool visibilityOnly, BspNode* node)
{
	const vec3 target = origin + dir * tmax;
	while (true)
	{
		const float fromSide = origin.x * node->PlaneX + origin.y * node->PlaneY + origin.z * node->PlaneZ - node->PlaneW;
		const float toSide = target.x * node->PlaneX + target.y * node->PlaneY + target.z * node->PlaneZ - node->PlaneW;

		if (!((fromSide > 0.0f && toSide > 0.0f) || (fromSide < 0.0f && toSide < 0.0f)))
		{
			for (BspNode* polynode = node; ; polynode = &Model->Nodes[polynode->Plane])
			{
				if ((!visibilityOnly || (polynode->NodeFlags & NF_NotVisBlocking) == 0) && NodeAnyHitFloat(origin, tmin, dir, tmax, polynode))
					return true;
				if (polynode->Plane < 0) break;
			}
		}

		const bool front = node->Front >= 0 && (fromSide >= 0.0f || toSide >= 0.0f);
		const bool back = node->Back >= 0 && (fromSide <= 0.0f || toSide <= 0.0f);
		if (front && back)
		{
			if (TraceAnyHitFloat(origin, tmin, dir, tmax, visibilityOnly, &Model->Nodes[node->Front]))
				return true;
			node = &Model->Nodes[node->Back];
		}
		else if (front) node = &Model->Nodes[node->Front];
		else if (back) node = &Model->Nodes[node->Back];
		else return false;
	}
}

bool TraceRayModel::NodeAnyHitFloat(const vec3& origin, float tmin, const vec3& dir, float tmax, BspNode* node)
{
	if (node->NumVertices < 3 || (node->Surf >= 0 && Model->Surfaces[node->Surf].PolyFlags & PF_NotSolid))
		return false;

	const BspVert* v = &Model->Vertices[node->VertPool];
	const vec3* points = Model->Points.data();
	const vec3& p0 = points[v[0].Vertex];
	const vec3 T = origin - p0;
	vec3 e1 = points[v[1].Vertex] - p0;
	for (int i = 2; i < node->NumVertices; i++)
	{
		const vec3 e2 = points[v[i].Vertex] - p0;
		const vec3 P = cross(dir, e2);
		const float det = dot(e1, P);
		if (det <= -FLT_EPSILON || det >= FLT_EPSILON)
		{
			const float inv_det = 1.0f / det;
			const float u = dot(T, P) * inv_det;
			if (u >= 0.0f && u <= 1.0f)
			{
				const vec3 Q = cross(T, e1);
				const float w = dot(dir, Q) * inv_det;
				if (w >= 0.0f && u + w <= 1.0f)
				{
					const float t = dot(e2, Q) * inv_det;
					if (t > FLT_EPSILON && t >= tmin && t < tmax)
						return true;
				}
			}
		}
		e1 = e2;
	}
	return false;
}
#endif
