// Cache readers of the wide layouts: BVH_GPU, MBVH4/8, BVH4_CPU, BVH4_GPU, BVH8_CPU,
// BVH8_CWBVH ::Load(file), then traversal. Byte 0 picks the layout; the rest is the file.
#include "fuzz_common.h"
using namespace tinybvh;

extern "C" int LLVMFuzzerInitialize( int*, char*** ) { fz::Init(); return 0; }

template <class L> static void LoadAndTrace( const char* path )
{
	L l = L::Load( path );
	if (!l.triCount) return;
	for (int k = 0; k < 4; k++)
	{
		fz::Reader none( nullptr, 0 );
		Ray ray;
		fz::ReadRay( none, k, ray );
		l.Intersect( ray );
		Ray s;
		fz::ReadRay( none, k, s );
		(void)l.IsOccluded( s );
	}
}

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	if (size < 1) return -1;
	const uint8_t sel = data[0];
	fz::TempFile f( data + 1, size - 1 );
	if (!f.ok()) return 0;
	switch (sel % 5)
	{
	case 0: LoadAndTrace<BVH_GPU>( f.path.c_str() ); break;
	case 1: LoadAndTrace<BVH4_CPU>( f.path.c_str() ); break;
	case 2: LoadAndTrace<BVH4_GPU>( f.path.c_str() ); break;
	case 3: LoadAndTrace<BVH8_CPU>( f.path.c_str() ); break;
	case 4: LoadAndTrace<BVH8_CWBVH>( f.path.c_str() ); break;
	}
	return 0;
}
