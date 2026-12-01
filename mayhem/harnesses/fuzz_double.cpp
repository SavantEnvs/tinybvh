// Double precision BVH (BVH_Double = BVH<double, uint64_t>) builders + traversal.
#include "fuzz_common.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	fz::Reader r( data, size );
	const uint8_t sel = r.u8(), nr = 4;
	const bool quant = sel & 0x80; // vertices as int16/64 (6 bytes) instead of raw doubles (24 bytes)
	const size_t avail = r.n > nr * 48u ? r.n - nr * 48u : 0;
	uint64_t tris = avail / (quant ? 18 : 72);
	if (tris > 2048) tris = 2048;
	if (!tris) return -1;
	bvhdbl3* v = (bvhdbl3*)malloc64( sizeof( bvhdbl3 ) * 3 * tris );
	for (uint64_t i = 0; i < 3 * tris; i++)
	{
		double c[3];
		for (int k = 0; k < 3; k++)
		{
			if (!quant) { c[k] = r.f64(); continue; }
			uint16_t q = r.u8(); q |= (uint16_t)(r.u8() << 8);
			c[k] = (double)(int16_t)q / 64.0;
		}
		v[i] = bvhdbl3( c[0], c[1], c[2] );
	}
	BVH_Double b;
	switch (sel % 3)
	{
	case 0: b.Build( v, tris ); break;
	case 1: b.BuildHQ( v, tris ); break;
	case 2: b.BuildQuick( v, tris ); break;
	}
	if (sel & 4)
	{
		b.SplitLeafs( 2 );
		// BVH::Refit's documented preconditions (fatal otherwise): no spatial splits, no holes.
		if (b.isRefittable() && !b.mayHaveHoles()) b.Refit();
	}
	for (int k = 0; k < nr; k++)
	{
		const double ox = r.f64(), oy = r.f64(), oz = r.f64(), dx = r.f64(), dy = r.f64(), dz = r.f64();
		const double test = ox + oy + oz + dx + dy + dz; // VALIDATE_RAY: NaN rays are a fatal API misuse
		if (test != test) continue;
		RayEx ray( bvhdbl3( ox, oy, oz ), bvhdbl3( dx, dy, dz ) );
		b.Intersect( ray );
		RayEx s( bvhdbl3( ox, oy, oz ), bvhdbl3( dx, dy, dz ) );
		(void)b.IsOccluded( s );
	}
	free64( v );
	return 0;
}
