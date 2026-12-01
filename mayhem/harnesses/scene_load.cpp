// File-input (AFL) target for tiny_scene.h: Scene::AddScene( file ) — the glTF / GLB / OBJ scene
// loader (tinygltf / tinyobj parse, then tiny_scene's own mesh, material, node, skin and
// animation conversion). tiny_scene reports bad input via SCENE_FATAL_ERROR_IF, which
// exit(1)s, so this is a one-input-per-process target rather than a libFuzzer harness.
//
// AddScene dispatches on the file EXTENSION (.gltf / .glb / .obj; anything else is rejected
// before any parsing). Fuzzers hand the target an input file whose name they choose (AFL's
// .cur_input has no extension), so the harness copies the input into a private scratch dir
// ($TMPDIR, mkdtemp) under the name the loader needs, picked from the content: the GLB magic
// "glTF" → scene.glb, a JSON object ('{' first) → scene.gltf, anything else → scene.obj.
// Relative resources (buffer / image URIs) resolve inside that empty scratch dir, and the dir
// is removed afterwards, so each input's result depends only on that input.
// Usage: scene_load <input file>
#define TINYSCENE_IMPLEMENTATION
#include "tiny_scene.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ftw.h>
#include <unistd.h>
#include <vector>
using namespace tinyscene;

static void FatalToAbort( const char* msg ) { fprintf( stderr, "tinybvh fatal: %s\n", msg ); abort(); }

static char scratchDir[4096];
static int RemoveEntry( const char* p, const struct stat*, int, struct FTW* ) { return remove( p ); }
static void Cleanup() { if (scratchDir[0]) nftw( scratchDir, RemoveEntry, 16, FTW_DEPTH | FTW_PHYS ); }

static const char* PickExtension( const std::vector<unsigned char>& d )
{
	if (d.size() >= 4 && memcmp( d.data(), "glTF", 4 ) == 0) return "glb";
	for (unsigned char c : d)
	{
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
		return c == '{' ? "gltf" : "obj";
	}
	return "obj";
}

int main( int argc, char** argv )
{
	if (argc < 2) { fprintf( stderr, "usage: %s <scene file>\n", argv[0] ); return 2; }
	FILE* in = fopen( argv[1], "rb" );
	if (!in) { perror( argv[1] ); return 2; }
	std::vector<unsigned char> data;
	unsigned char buf[65536];
	for (size_t n; (n = fread( buf, 1, sizeof( buf ), in )) > 0;) data.insert( data.end(), buf, buf + n );
	fclose( in );

	const char* tmp = getenv( "TMPDIR" );
	snprintf( scratchDir, sizeof( scratchDir ), "%s/tinyscene-XXXXXX", (tmp && *tmp) ? tmp : "/tmp" );
	if (!mkdtemp( scratchDir )) { perror( "mkdtemp" ); return 2; }
	atexit( Cleanup ); // tiny_scene exit(1)s on rejected input; still remove the scratch dir
	char path[4200];
	snprintf( path, sizeof( path ), "%s/scene.%s", scratchDir, PickExtension( data ) );
	FILE* out = fopen( path, "wb" );
	if (!out) { perror( path ); return 2; }
	if (!data.empty()) fwrite( data.data(), 1, data.size(), out );
	fclose( out );

	tinybvh::tinybvh_set_fatal_error_handler( FatalToAbort );
	const int id = Scene::AddScene( path );
	printf( "scene root node: %d, meshes: %zu, nodes: %zu, materials: %zu\n", id,
		Scene::meshPool.size(), Scene::nodePool.size(), Scene::materials.size() );
	return 0;
}
