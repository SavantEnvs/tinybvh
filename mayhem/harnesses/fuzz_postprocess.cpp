// BVH post-processing: BVH_Verbose round trip, Optimize, SplitLeafs, MergeLeafs, Refit,
// Compact, driven by an op sequence taken from the input.
#include "geom.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	fz::Reader r( data, size );
	uint8_t ops[6];
	for (int i = 0; i < 6; i++) ops[i] = r.u8();
	const uint8_t nr = 4;
	fz::Geometry g;
	if (!g.Read( r, false, nr * 24 + 4, ops[1] & 0x80 )) return -1;
	BVH bvh;
	bvh.Build( g.verts, g.tris );
	BVH_Verbose v;
	v.ConvertFrom( bvh );
	for (int i = 0; i < 6; i++)
	{
		const uint8_t op = ops[i];
		switch (op % 8)
		{
		case 0: v.Optimize( 1 + (op >> 3) % 3 ); break;
		case 1: v.SplitLeafs( 1 + (op >> 3) % 4 ); break;
		case 2: v.MergeLeafs(); break;
		case 3: v.Refit(); break;
		case 4: v.Compact(); break;
		case 5: { // move a vertex then refit
			const uint32_t vi = r.u8() % (g.tris * 3);
			g.verts[vi].x += (float)(op >> 3);
			v.Refit();
			break; }
		default: break;
		}
	}
	BVH out;
	out.ConvertFrom( v );
	fz::FireRays( out, r, nr );
	if (ops[0] & 0x80)
	{
		out.Optimize( 2 );
		out.MergeLeafs();
		out.Compact();
		// BVH::Refit's documented preconditions (fatal otherwise): no spatial splits, no holes.
		if (out.isRefittable() && !out.mayHaveHoles()) out.Refit();
		fz::FireRays( out, r, 1 );
	}
	return 0;
}
