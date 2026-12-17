#pragma once

#include "Packages/Engine/Resources/UPrimitive.h"
#include "Packages/Engine/Resources/Textures/UBitmap.h"

class UTexture;
class UAnimation;
class UStaticMesh;

struct MeshTri
{
	uint16_t Indices[3];
	uvec2b UV[3];
	uint32_t PolyFlags;
	int32_t TextureIndex;
};

struct MeshAnimNotify
{
	float Time;
	NameString Function;
};

struct MeshAnimSeq
{
	NameString Name;
	NameString Group;
	int StartFrame;
	int NumFrames;
	float Rate;
	Array<MeshAnimNotify> Notifys;
};

struct MeshVertConnect
{
	int NumVertTriangles;
	uint32_t TriangleListOffset;
};

struct MeshFace
{
	uint16_t Indices[3];
	uint16_t MaterialIndex;
};

struct MeshWedge
{
	uint16_t Vertex;
	uint8_t U;
	uint8_t V;
};

struct MeshMaterial
{
	uint32_t PolyFlags = 0;
	int TextureIndex = 0;
};

struct MeshVertex
{
	vec3 Point;
	vec3 Normal;
	vec2 UV;
};

struct MeshDrawRange
{
	int TextureIndex;
	uint32_t Start;
	uint32_t Count;
	uint32_t PolyFlags;
};

class UMesh : public UPrimitive
{
public:
	using UPrimitive::UPrimitive;

	void Load(ObjectStream* stream) override;
	void Save(PackageStreamWriter* stream) override;

	virtual void CheckBuffers();

	MeshAnimSeq* GetSequence(const NameString& name)
	{
		for (MeshAnimSeq& seq : AnimSeqs)
			if (seq.Name == name)
				return &seq;
		return !AnimSeqs.empty() ? AnimSeqs.data() : nullptr;
	}

#ifdef SURREAL_BADGE
	// 11:11:10 bits, as in the package file
	struct PackedVerts
	{
		mutable UnrealMipmap Block; // In the package file until it is drawn, then in the mip cache
		size_t size() const { return Block.FileSize / 4; }
		const int32_t* Data() const { return (const int32_t*)Block.Pixels(); }
		static vec3 Unpack(int32_t v) { return { (float)((v << 21) >> 21), (float)((v << 10) >> 21), (float)(v >> 22) }; }
		vec3 operator[](size_t i) const { return Unpack(Data()[i]); }
	} Verts;
#else
	Array<vec3> Verts;
#endif
	Array<MeshTri> Tris;
	Array<MeshAnimSeq> AnimSeqs;
	Array<MeshVertConnect> Connects;
	Array<BBox> BoundingBoxes;
	Array<vec4> BoundingSpheres;
	BBox MeshBoundingBox;
	vec4 MeshBoundingSphere;
	Array<int> VertLinks;
	Array<UTexture*> Textures;
	Array<float> TextureLOD;
	int FrameVerts = 0;
	int AnimFrames = 0;
	uint32_t AndFlags = 0;
	uint32_t OrFlags = 0;
	vec3 Scale = { 0.0f };
	vec3 Origin = { 0.0f };
	Rotator RotOrigin;
	uint32_t CurPoly = 0;
	uint32_t CurVertex = 0;

	Array<vec3> Normals;
	mat4 meshToObject;

	struct
	{
		Array<MeshDrawRange> DrawRanges;
#ifdef SURREAL_BADGE
		Array<uint16_t> Indexes; // [FrameSize], into one animation frame
		Array<uvec2b> UVs;       // [FrameSize]
#endif
		Array<MeshVertex> FrameVertices; // [AnimFrames * FrameSize]
		Array<MeshVertex> BlendVertices; // [AnimFrames * FrameSize]
		int FrameSize = 0;
	} Buffers;
};
