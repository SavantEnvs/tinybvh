// Two-level BVH: BLASes from input geometry, a TLAS over BLASInstances with input
// transforms, then two-level traversal. Also the AABB-primitive builder (BuildAABB).
#include "geom.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	fz::Reader r( data, size );
	const uint8_t mode = r.u8(), nInst = r.u8() % 8 + 1, nBlas = r.u8() % 3 + 1;
	if (mode & 1)
	{
		// BuildAABB: pairs of (min, max) bvhvec4
		const uint32_t n = (uint32_t)((r.n > 96 ? r.n - 96 : 0) / 24);
		const uint32_t prims = n > fz::MAX_TRIS ? fz::MAX_TRIS : n;
		if (!prims) return -1;
		bvhvec4* aabbs = (bvhvec4*)malloc64( sizeof( bvhvec4 ) * 2 * prims );
		for (uint32_t i = 0; i < 2 * prims; i++) { const float x = r.f32(), y = r.f32(), z = r.f32(); aabbs[i] = bvhvec4( x, y, z, 0 ); }
		BVH b;
		b.BuildAABB( aabbs, prims );
		(void)b.SAHCost();
		free64( aabbs );
		return 0;
	}
	// instances: blasIdx byte + 12 transform floats (3x4, last row identity)
	BLASInstance inst[8];
	for (uint32_t i = 0; i < nInst; i++)
	{
		inst[i] = BLASInstance( r.u8() % nBlas );
		for (int c = 0; c < 12; c++) inst[i].transform[c] = r.f32();
		inst[i].mask = (mode & 2) ? r.u32() : (uint32_t)RAY_MASK_INTERSECT_ALL;
	}
	const uint32_t nr = 4, rayBytes = nr * 24;
	const size_t geomBytes = r.n > rayBytes ? r.n - rayBytes : 0;
	BVH blas[3];
	BVHBase* list[3];
	fz::Geometry g[3];
	for (uint32_t b = 0; b < nBlas; b++)
	{
		fz::Reader sub( r.p, geomBytes / nBlas );
		r.p += geomBytes / nBlas, r.n -= geomBytes / nBlas;
		if (!g[b].Read( sub, false, 0, mode & 4 )) return -1;
		blas[b].Build( g[b].verts, g[b].tris );
		list[b] = &blas[b];
	}
	BVH tlas;
	tlas.Build( inst, nInst, list, nBlas );
	fz::FireRays( tlas, r, nr );
	return 0;
}
