/* The C API (tiny_bvh_c.h / tiny_bvh_c.cpp): layout dispatch, build settings, build,
   refit/optimize, traversal, save -> load round trip, and tbvh_load of an input file. */
#include "tiny_bvh_c.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const tbvh_layout layouts[] = {
	TBVH_LAYOUT_BVH, TBVH_LAYOUT_BVH_GPU, TBVH_LAYOUT_BVH4_CPU, TBVH_LAYOUT_BVH4_GPU, TBVH_LAYOUT_BVH8_CPU,
	TBVH_LAYOUT_BVH8_CWBVH, TBVH_LAYOUT_BVH4_AMD_HW, TBVH_LAYOUT_CWBVH8_AMD_HW, TBVH_LAYOUT_BVH_DOBB };

typedef struct { const uint8_t* p; size_t n; } rd;
static uint8_t u8( rd* r ) { if (!r->n) return 0; r->n--; return *r->p++; }
static uint32_t u32( rd* r ) { uint32_t v = 0; for (int i = 0; i < 4; i++) v |= (uint32_t)u8( r ) << (8 * i); return v; }
static float f32( rd* r ) { uint32_t v = u32( r ); float f; memcpy( &f, &v, 4 ); return f; }

static int tmpfile_path( char* buf, size_t len )
{
	const char* t = getenv( "TMPDIR" );
	snprintf( buf, len, "%s/tbvh_c_fuzz_XXXXXX", t && *t ? t : "/tmp" );
	int fd = mkstemp( buf );
	if (fd < 0) return -1;
	return fd;
}

int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	rd r = { data, size };
	const uint8_t sel = u8( &r ), quality = u8( &r ) % 3, mode = u8( &r );
	const uint32_t flags = u32( &r );
	const tbvh_layout layout = layouts[sel % (sizeof( layouts ) / sizeof( layouts[0] ))];
	tbvh_bvh* bvh = 0;
	if (tbvh_create( layout, 0, &bvh ) != TBVH_SUCCESS) return 0;
	char path[512];
	if (mode & 1)
	{
		/* the rest of the input is a cache file for this layout */
		int fd = tmpfile_path( path, sizeof( path ) );
		if (fd >= 0)
		{
			if (r.n) { ssize_t w = write( fd, r.p, r.n ); (void)w; }
			close( fd );
			if (tbvh_load( bvh, path, 0 ) == TBVH_SUCCESS)
			{
				tbvh_ray ray;
				tbvh_ray_init( &ray, -5, 0.1f, 0.2f, 1, 0.01f, 0.02f, TBVH_FAR );
				tbvh_intersect( bvh, &ray );
				tbvh_is_occluded( bvh, &ray );
			}
			unlink( path );
		}
		tbvh_destroy( bvh );
		return 0;
	}
	tbvh_build_settings s;
	tbvh_build_settings_default( &s );
	s.flags = flags & ~(uint32_t)TBVH_BUILD_THREADED;
	s.optimize_iterations = 2;
	/* tbvh_set_build_settings accepts hq_bins in [2, hq_bins_max] (tiny_bvh_c.cpp); stay inside it so
	   every fuzzed setting reaches the builder. Any other rejection is a contract break: abort. */
	tbvh_config cfg;
	tbvh_get_config( &cfg );
	s.hq_bins = 2 + (flags >> 16) % (cfg.hq_bins_max - 1);
	if (tbvh_set_build_settings( bvh, &s ) != TBVH_SUCCESS) abort();
	/* geometry: 12 bytes per vertex, 3 vertices per triangle (or indexed: u16 indices) */
	const int indexed = mode & 2;
	size_t avail = r.n > 96 ? r.n - 96 : 0;
	uint32_t tris = (uint32_t)(avail / (indexed ? 18 : 36));
	if (tris > 2048) tris = 2048;
	if (!tris) { tbvh_destroy( bvh ); return -1; }
	const uint32_t vcount = indexed ? tris : tris * 3;
	float* v = (float*)aligned_alloc( 64, ((sizeof( float ) * 4 * vcount + 63) / 64) * 64 );
	for (uint32_t i = 0; i < vcount; i++) { v[i * 4] = f32( &r ); v[i * 4 + 1] = f32( &r ); v[i * 4 + 2] = f32( &r ); v[i * 4 + 3] = 0; }
	uint32_t* idx = 0;
	if (indexed)
	{
		idx = (uint32_t*)malloc( sizeof( uint32_t ) * 3 * tris );
		for (uint32_t i = 0; i < 3 * tris; i++) { uint32_t x = u8( &r ); x |= (uint32_t)u8( &r ) << 8; idx[i] = x % vcount; }
	}
	tbvh_geometry geo = { v, vcount, 0, idx, tris };
	if (tbvh_build( bvh, &geo, (tbvh_quality)quality ) == TBVH_SUCCESS)
	{
		if (mode & 4) tbvh_refit( bvh );
		if (mode & 8) tbvh_optimize( bvh, 2 );
		for (int k = 0; k < 4; k++)
		{
			tbvh_ray ray;
			const float ox = f32( &r ), oy = f32( &r ), oz = f32( &r ), dx = f32( &r ), dy = f32( &r ), dz = f32( &r );
			tbvh_ray_init( &ray, ox, oy, oz, dx, dy, dz, TBVH_FAR );
			tbvh_intersect( bvh, &ray );
			tbvh_is_occluded( bvh, &ray );
		}
		tbvh_info info;
		tbvh_get_info( bvh, &info );
		if (mode & 16)
		{
			int fd = tmpfile_path( path, sizeof( path ) );
			if (fd >= 0)
			{
				close( fd );
				if (tbvh_save( bvh, path ) == TBVH_SUCCESS)
				{
					tbvh_bvh* b2 = 0;
					if (tbvh_create( layout, 0, &b2 ) == TBVH_SUCCESS)
					{
						tbvh_load( b2, path, &geo );
						tbvh_destroy( b2 );
					}
				}
				unlink( path );
			}
		}
	}
	free( idx );
	free( v );
	tbvh_destroy( bvh );
	return 0;
}
