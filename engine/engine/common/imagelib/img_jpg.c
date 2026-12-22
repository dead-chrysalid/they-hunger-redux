/*
img_jpg.c - jpeg format load, for the images inside .glb files
*/
#include "imagelib.h"

// the renderer has its own copy of the decoder
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4244 4505 4996 )
#endif
#include "../../../../rtgl1/Source/Stb/stb_image.h"
#ifdef _MSC_VER
#pragma warning( pop )
#endif

/*
=============
Image_LoadJPG
=============
*/
qboolean Image_LoadJPG( const char *name, const byte *buffer, fs_offset_t filesize )
{
	int	width, height, channels;
	stbi_uc	*pixels = stbi_load_from_memory( buffer, (int)filesize, &width, &height, &channels, 4 );

	if( !pixels )
	{
		Con_DPrintf( S_ERROR "Image_LoadJPG: %s (%s)\n", stbi_failure_reason(), name );
		return false;
	}

	image.width = width;
	image.height = height;
	if( !Image_ValidSize( name ))
	{
		stbi_image_free( pixels );
		return false;
	}
	image.type = PF_RGBA_32;
	image.flags |= IMAGE_HAS_COLOR;
	image.size = image.width * image.height * 4;
	image.rgba = Mem_Malloc( host.imagepool, image.size );
	memcpy( image.rgba, pixels, image.size );
	stbi_image_free( pixels );
	return true;
}
