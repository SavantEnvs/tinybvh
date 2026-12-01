// Wide / alternative layouts: BVH_GPU, MBVH4/8, BVH4_CPU, BVH4_GPU, BVH8_CPU, BVH8_CWBVH,
// built straight from geometry (their own Build) or converted from a BVH, then traversed.
#include "geom.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

template <class L> static void BuildAndTrace( fz::Geometry& g, bool indexed, fz::Reader& r, uint32_t nr )
{
	L layout;
	if (indexed) layout.Build( g.verts, g.indices, g.tris ); else layout.Build( g.verts, g.tris );
	fz::FireRays( layout, r, nr );
}

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	fz::Reader r( data, size );
	const uint8_t sel = r.u8(), flags = r.u8(), nr = r.u8() % 8 + 1;
	const bool indexed = flags & 1, quant = flags & 0x80;
	fz::Geometry g;
	if (!g.Read( r, indexed, nr * 24, quant )) return -1;
	switch (sel % 7)
	{
	case 0: BuildAndTrace<BVH_GPU>( g, indexed, r, nr ); break;
	case 1: BuildAndTrace<BVH4_CPU>( g, indexed, r, nr ); break;
	case 2: BuildAndTrace<BVH4_GPU>( g, indexed, r, nr ); break;
	case 3: BuildAndTrace<BVH8_CPU>( g, indexed, r, nr ); break;
	case 4: BuildAndTrace<BVH8_CWBVH>( g, indexed, r, nr ); break;
	case 5: // explicit conversion chain: BVH -> MBVH<8> -> BVH8_CWBVH (leaves split to <= 3 first)
	{
		BVH bvh;
		if (indexed) bvh.BuildHQ( g.verts, g.indices, g.tris ); else bvh.BuildHQ( g.verts, g.tris );
		bvh.SplitLeafs( 3 );
		MBVH<8> m8;
		m8.ConvertFrom( bvh );
		BVH8_CWBVH cw;
		cw.ConvertFrom( m8 );
		fz::FireRays( cw, r, nr );
		break;
	}
	case 6: // BVH -> MBVH<4> -> BVH4_CPU / BVH4_GPU
	{
		BVH bvh;
		if (indexed) bvh.Build( g.verts, g.indices, g.tris ); else bvh.Build( g.verts, g.tris );
		if (flags & 2) bvh.SplitLeafs( 4 );
		MBVH<4> m4;
		m4.ConvertFrom( bvh );
		BVH4_GPU g4;
		g4.ConvertFrom( m4 );
		fz::FireRays( g4, r, nr );
		break;
	}
	}
	return 0;
}
