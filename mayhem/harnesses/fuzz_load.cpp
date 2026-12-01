// BVH cache files: BVH::Load (static form, geometry from the file) and the member form
// with caller geometry, then traversal over the file-supplied nodes.
// Byte 0 picks the mode; the rest is the file.
#include "fuzz_common.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

static void Trace( const BVH& b )
{
	for (int k = 0; k < 4; k++)
	{
		fz::Reader none( nullptr, 0 );
		Ray ray;
		fz::ReadRay( none, k, ray );
		b.Intersect( ray );
		Ray s;
		fz::ReadRay( none, k, s );
		(void)b.IsOccluded( s );
	}
}

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	if (size < 1) return -1;
	const uint8_t mode = data[0];
	fz::TempFile f( data + 1, size - 1 );
	if (!f.ok()) return 0;
	if ((mode & 1) == 0)
	{
		BVH b = BVH::Load( f.path.c_str() );
		if (b.triCount) Trace( b );
	}
	else
	{
		// caller geometry: a fixed triangle soup; Load must reject a file whose prim count differs.
		const uint32_t tris = 1 + (mode >> 1) % 64;
		bvhvec4* v = (bvhvec4*)malloc64( sizeof( bvhvec4 ) * 3 * tris );
		for (uint32_t i = 0; i < tris * 3; i++) v[i] = bvhvec4( (float)(i % 7), (float)(i % 5), (float)(i / 3), 0 );
		BVH b;
		if (b.Load( f.path.c_str(), v, tris )) Trace( b );
		free64( v );
	}
	return 0;
}
