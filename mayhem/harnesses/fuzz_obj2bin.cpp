// tools/obj2bin.cpp: the repo's streaming OBJ parser / triangulator / .bin writer.
// The tool is compiled into this TU with its main() renamed, and run on the input
// written to a temp .obj, with --no-textures and the output in the same temp dir.
#define main obj2bin_main
#include "../../tools/obj2bin.cpp"
#undef main
#include <unistd.h>

extern "C" int LLVMFuzzerTestOneInput( const uint8_t* data, size_t size )
{
	// obj2bin keeps its material/texture tables in file-scope globals; reset them so
	// each input starts from the state a fresh process would have.
	materials.clear(), textures.clear(), texPaths.clear(), texMissing = texFailed = 0;
	const char* t = getenv( "TMPDIR" );
	std::string dir = std::string( t && *t ? t : "/tmp" ) + "/obj2bin_XXXXXX";
	if (!mkdtemp( &dir[0] )) return 0;
	const std::string in = dir + "/input.obj", out = dir + "/out.bin";
	FILE* f = fopen( in.c_str(), "wb" );
	if (!f) { rmdir( dir.c_str() ); return 0; }
	if (size) fwrite( data, 1, size, f );
	fclose( f );
	char a0[] = "obj2bin", a3[] = "--no-textures";
	char* argv[] = { a0, (char*)in.c_str(), (char*)out.c_str(), a3, nullptr };
	obj2bin_main( 4, argv );
	unlink( in.c_str() ), unlink( out.c_str() ), rmdir( dir.c_str() );
	return 0;
}
