// BVH (binary, Wald layout) builders + traversal.
// Byte 0 picks the builder (bit 7: quantized vertices), byte 1 the build settings / indexed mode, byte 2 the ray count;
// the rest is triangle geometry followed by rays.
#include "geom.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	fz::Reader r( data, size );
	const uint8_t sel = r.u8(), flags = r.u8(), nr = r.u8() % 8 + 1;
	const bool quant = sel & 0x80;
	const bool indexed = flags & 1;
	fz::Geometry g;
	if (!g.Read( r, indexed, nr * 24, quant )) return -1;
	BVH bvh;
	bvh.settings.usePresplitting = flags & 2;
	bvh.settings.useFullSweep = flags & 4;
	bvh.settings.binnedBVH = flags & 8;
	bvh.settings.useHPLOC = flags & 16;
	bvh.settings.keepSplitting = flags & 32;
	bvh.settings.postOptimize = flags & 64;
	bvh.settings.optimizeIterations = 2;
	bvh.settings.useSIMDifavailable = !(flags & 128);
	switch (sel % 4)
	{
	case 0: if (indexed) bvh.Build( g.verts, g.indices, g.tris ); else bvh.Build( g.verts, g.tris ); break;
	case 1: if (indexed) bvh.Build( g.verts, g.indices, g.tris ); else bvh.BuildQuick( g.verts, g.tris ); break;
	case 2: if (indexed) bvh.BuildHQ( g.verts, g.indices, g.tris ); else bvh.BuildHQ( g.verts, g.tris ); break;
	case 3:
		if (!impl::BVHSIMDBuilders<float, uint32_t>::available) bvh.Build( g.verts, g.tris );
		else if (indexed) bvh.BuildSIMD( g.verts, g.indices, g.tris ); else bvh.BuildSIMD( g.verts, g.tris );
		break;
	}
	fz::FireRays( bvh, r, nr );
	(void)bvh.SAHCost();
	return 0;
}
