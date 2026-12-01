// Shared helpers for the tinybvh fuzz harnesses (mayhem integration).
// The library implementation lives in tinybvh_impl.cpp (compiled once, sanitized);
// the harnesses include the interface only.
#pragma once
#include "tiny_bvh.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

namespace fz {

// Byte reader over the fuzz input.
struct Reader
{
	const uint8_t* p; size_t n;
	Reader( const uint8_t* d, size_t s ) : p( d ), n( s ) {}
	uint8_t u8() { if (!n) return 0; n--; return *p++; }
	uint32_t u32() { uint32_t v = 0; for (int i = 0; i < 4; i++) v |= (uint32_t)u8() << (8 * i); return v; }
	float f32() { uint32_t v = u32(); float f; memcpy( &f, &v, 4 ); return f; }
	double f64() { uint64_t v = u32(); v |= (uint64_t)u32() << 32; double d; memcpy( &d, &v, 8 ); return d; }
};

// tinybvh reports API misuse / internal inconsistencies via tinybvh_fatal_error, which
// by default prints and exit(1)s. Lift it to abort() so Mayhem sees a real crash
// (docs/rules/c.md: lift exit() on error to abort()).
inline void FatalToAbort( const char* msg ) { fprintf( stderr, "tinybvh fatal: %s\n", msg ); abort(); }
inline void Init() { tinybvh::tinybvh_set_fatal_error_handler( FatalToAbort ); }

// Triangle soup: 'tris' triangles of 3 bvhvec4 (16-byte aligned, as the API requires).
// Each vertex is 3 floats from the input (12 bytes); w = 0.
inline tinybvh::bvhvec4* ReadTris( Reader& r, uint32_t tris )
{
	auto* v = (tinybvh::bvhvec4*)tinybvh::malloc64( sizeof( tinybvh::bvhvec4 ) * 3 * (size_t)tris );
	for (uint32_t i = 0; i < tris * 3; i++)
	{
		const float x = r.f32(), y = r.f32(), z = r.f32();
		v[i] = tinybvh::bvhvec4( x, y, z, 0 );
	}
	return v;
}

// A ray: either from the input (origin + direction) or a fixed probe.
// Returns false for a ray the API rejects by contract: Intersect/IsOccluded start with
// VALIDATE_RAY (tiny_bvh_base.h), a fatal error when O + D + t sums to NaN.
inline bool ReadRay( Reader& r, int k, tinybvh::Ray& ray )
{
	if (r.n >= 24)
	{
		const float ox = r.f32(), oy = r.f32(), oz = r.f32(), dx = r.f32(), dy = r.f32(), dz = r.f32();
		ray = tinybvh::Ray( tinybvh::bvhvec3( ox, oy, oz ), tinybvh::bvhvec3( dx, dy, dz ) );
	}
	else
	{
		const float s = (float)(k + 1);
		ray = tinybvh::Ray( tinybvh::bvhvec3( -10 * s, 0.1f * s, 0.2f ), tinybvh::bvhvec3( 1, 0.01f * k, 0.02f ) );
	}
	const float test = ray.D.x + ray.D.y + ray.D.z + ray.hit.t + ray.O.x + ray.O.y + ray.O.z;
	return test == test;
}

// Scratch file for the file-based Load() entry points, in $TMPDIR (per process).
struct TempFile
{
	std::string path;
	TempFile( const uint8_t* d, size_t s )
	{
		const char* t = getenv( "TMPDIR" );
		path = std::string( t && *t ? t : "/tmp" ) + "/tinybvh_fuzz_XXXXXX";
		int fd = mkstemp( &path[0] );
		if (fd < 0) { path.clear(); return; }
		size_t off = 0;
		while (off < s) { ssize_t w = write( fd, d + off, s - off ); if (w <= 0) break; off += (size_t)w; }
		close( fd );
	}
	~TempFile() { if (!path.empty()) unlink( path.c_str() ); }
	bool ok() const { return !path.empty(); }
};

} // namespace fz
