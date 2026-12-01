// Geometry decoding shared by the builder/layout harnesses.
#pragma once
#include "fuzz_common.h"

namespace fz {

static const uint32_t MAX_TRIS = 2048;

// Input layout: [hdr bytes consumed by caller] [geometry] [rays: 24 bytes each].
// Non-indexed: 36 bytes/triangle. Indexed: 'tris' vertices (12 bytes) + 3 u16 indices
// per triangle (reduced modulo the vertex count, the API's documented precondition).
struct Geometry
{
	tinybvh::bvhvec4* verts = nullptr;
	uint32_t* indices = nullptr;
	uint32_t tris = 0, vertCount = 0;
	~Geometry() { tinybvh::free64( verts ); free( indices ); }
	// quant: vertices are 3 x int16 / 64 (6 bytes: finite, grid-snapped, many duplicates)
	// instead of 3 raw IEEE floats (12 bytes: any value incl. NaN / inf / huge).
	bool Read( Reader& r, bool indexed, uint32_t rayBytes, bool quant = false )
	{
		const size_t avail = r.n > rayBytes ? r.n - rayBytes : 0;
		const uint32_t vb = quant ? 6 : 12;
		tris = (uint32_t)(avail / (indexed ? vb + 6 : 3 * vb));
		if (tris > MAX_TRIS) tris = MAX_TRIS;
		if (tris == 0) return false;
		vertCount = indexed ? tris : tris * 3;
		verts = (tinybvh::bvhvec4*)tinybvh::malloc64( sizeof( tinybvh::bvhvec4 ) * vertCount );
		for (uint32_t i = 0; i < vertCount; i++)
		{
			float c[3];
			for (int k = 0; k < 3; k++)
			{
				if (!quant) { c[k] = r.f32(); continue; }
				uint16_t q = r.u8(); q |= (uint16_t)(r.u8() << 8);
				c[k] = (float)(int16_t)q / 64.0f;
			}
			verts[i] = tinybvh::bvhvec4( c[0], c[1], c[2], 0 );
		}
		if (!indexed) return true;
		indices = (uint32_t*)malloc( sizeof( uint32_t ) * 3 * tris );
		for (uint32_t i = 0; i < 3 * tris; i++) { uint32_t v = r.u8(); v |= (uint32_t)r.u8() << 8; indices[i] = v % vertCount; }
		return true;
	}
};

template <class B> void FireRays( const B& bvh, Reader& r, uint32_t rays )
{
	for (uint32_t k = 0; k < rays; k++)
	{
		tinybvh::Ray ray;
		if (!ReadRay( r, (int)k, ray )) continue;
		bvh.Intersect( ray );
		tinybvh::Ray shadow = ray;
		shadow.hit.t = 1e30f;
		(void)bvh.IsOccluded( shadow );
	}
}

} // namespace fz
