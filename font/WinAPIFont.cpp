/*
WinAPIFont.cpp - Win32 Font backend
Copyright (C) 2017 a1batross

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#if defined _WIN32 && defined(MAINUI_USE_CUSTOM_FONT_RENDER)
#include <stdarg.h>
#include <malloc.h>

#include "FontManager.h"
#include "WinAPIFont.h"
#include "Utils.h"

static unsigned short UIReadBE16( const byte *data )
{
	return (unsigned short)(( data[0] << 8 ) | data[1] );
}

static unsigned int UIReadBE32( const byte *data )
{
	return (unsigned int)(( data[0] << 24 ) | ( data[1] << 16 ) | ( data[2] << 8 ) | data[3] );
}

static bool UIConvertUtf16BEToAnsi( const byte *src, int srcLen, char *dst, size_t dstSize )
{
	if( !src || srcLen <= 0 || !dst || !dstSize )
		return false;

	int wideLen = srcLen / 2;
	if( wideLen <= 0 )
		return false;

	wchar_t *wide = (wchar_t *)_alloca( ( wideLen + 1 ) * sizeof( wchar_t ));
	for( int i = 0; i < wideLen; ++i )
	{
		const unsigned char hi = (unsigned char)src[i * 2 + 0];
		const unsigned char lo = (unsigned char)src[i * 2 + 1];
		wide[i] = (wchar_t)(( hi << 8 ) | lo );
	}
	wide[wideLen] = 0;

	const int written = WideCharToMultiByte( CP_ACP, 0, wide, wideLen, dst, (int)dstSize - 1, NULL, NULL );
	if( written <= 0 )
		return false;

	dst[written] = '\0';
	return true;
}

static bool UICopyMacRomanToAnsi( const byte *src, int srcLen, char *dst, size_t dstSize )
{
	if( !src || srcLen <= 0 || !dst || !dstSize )
		return false;

	size_t out = 0;
	for( int i = 0; i < srcLen && out + 1 < dstSize; ++i )
	{
		unsigned char ch = src[i];
		dst[out++] = ( ch < 0x80 ) ? ch : '?';
	}
	dst[out] = '\0';
	return out > 0;
}

static bool UIAppendFontCandidate( char candidates[][LF_FACESIZE], int &count, int maxCandidates, const char *candidate )
{
	if( !candidate || !candidate[0] || count >= maxCandidates )
		return false;

	for( int i = 0; i < count; ++i )
	{
		if( !stricmp( candidates[i], candidate ) )
			return false;
	}

	Q_strncpy( candidates[count], candidate, LF_FACESIZE );
	count++;
	return true;
}

static void UINormalizeFontFaceName( const char *src, char *dst, size_t dstSize )
{
	size_t out = 0;

	if( !dst || !dstSize )
		return;

	dst[0] = '\0';
	if( !src )
		return;

	while( *src && out + 1 < dstSize )
	{
		unsigned char ch = (unsigned char)*src++;

		if(( ch >= 'A' && ch <= 'Z' ) || ( ch >= 'a' && ch <= 'z' ) || ( ch >= '0' && ch <= '9' ))
		{
			if( ch >= 'A' && ch <= 'Z' )
				ch = ch - 'A' + 'a';
			dst[out++] = (char)ch;
		}
	}
	dst[out] = '\0';
}

static bool UIFontFaceNamesMatch( const char *a, const char *b )
{
	char normA[LF_FACESIZE];
	char normB[LF_FACESIZE];

	UINormalizeFontFaceName( a, normA, sizeof( normA ));
	UINormalizeFontFaceName( b, normB, sizeof( normB ));

	return normA[0] && normB[0] && !strcmp( normA, normB );
}

static int UICollectFontFaceNamesFromMemory( const byte *data, int dataLen, char candidates[][LF_FACESIZE], int maxCandidates )
{
	if( !data || dataLen < 12 || !candidates || maxCandidates <= 0 )
		return 0;

	const byte *tableDir = data;
	const unsigned short numTables = UIReadBE16( tableDir + 4 );
	const byte *nameTable = NULL;
	unsigned int nameTableLength = 0;

	for( unsigned short i = 0; i < numTables; ++i )
	{
		const byte *entry = tableDir + 12 + i * 16;
		const unsigned int offset = UIReadBE32( entry + 8 );
		const unsigned int length = UIReadBE32( entry + 12 );

		if( offset + length > (unsigned int)dataLen )
			continue;

		if( entry[0] == 'n' && entry[1] == 'a' && entry[2] == 'm' && entry[3] == 'e' )
		{
			nameTable = data + offset;
			nameTableLength = length;
			break;
		}
	}

	if( !nameTable || nameTableLength < 6 )
		return 0;

	const unsigned short recordCount = UIReadBE16( nameTable + 2 );
	const unsigned short stringOffset = UIReadBE16( nameTable + 4 );
	const byte *records = nameTable + 6;
	const byte *storage = nameTable + stringOffset;
	int count = 0;

	struct name_filter_t
	{
		unsigned short platformID;
		unsigned short encodingID;
		unsigned short languageID;
		unsigned short nameID;
		bool wildcardEncoding;
		bool wildcardLanguage;
	};

	const name_filter_t filters[] =
	{
		{ 3, 1, 0x0409, 16, false, false }, // Windows Unicode BMP, English, preferred family
		{ 3, 1, 0x0409, 1,  false, false }, // Windows Unicode BMP, English, family
		{ 3, 10, 0x0409, 16, false, false }, // Windows Unicode full, English, preferred family
		{ 3, 10, 0x0409, 1,  false, false }, // Windows Unicode full, English, family
		{ 0, 3, 0, 16, false, true }, // Unicode platform, BMP, any language, preferred family
		{ 0, 3, 0, 1,  false, true }, // Unicode platform, BMP, any language, family
		{ 3, 0, 0, 16, true, true }, // Any Windows encoding/lang, preferred family
		{ 3, 0, 0, 1,  true, true }, // Any Windows encoding/lang, family
		{ 1, 0, 0, 16, false, true }, // Mac Roman, any language, preferred family
		{ 1, 0, 0, 1,  false, true }, // Mac Roman, any language, family
	};

	for( size_t filterIndex = 0; filterIndex < sizeof( filters ) / sizeof( filters[0] ); ++filterIndex )
	{
		for( unsigned short i = 0; i < recordCount && count < maxCandidates; ++i )
		{
			const byte *record = records + i * 12;
			const unsigned short platformID = UIReadBE16( record + 0 );
			const unsigned short encodingID = UIReadBE16( record + 2 );
			const unsigned short languageID = UIReadBE16( record + 4 );
			const unsigned short nameID = UIReadBE16( record + 6 );
			const unsigned short length = UIReadBE16( record + 8 );
			const unsigned short offset = UIReadBE16( record + 10 );
			char converted[LF_FACESIZE];

			if( platformID != filters[filterIndex].platformID )
				continue;
			if( !filters[filterIndex].wildcardEncoding && encodingID != filters[filterIndex].encodingID )
				continue;
			if( !filters[filterIndex].wildcardLanguage && languageID != filters[filterIndex].languageID )
				continue;
			if( nameID != filters[filterIndex].nameID )
				continue;
			if( stringOffset + offset + length > nameTableLength )
				continue;

			if( platformID == 1 )
			{
				if( UICopyMacRomanToAnsi( storage + offset, length, converted, sizeof( converted )))
					UIAppendFontCandidate( candidates, count, maxCandidates, converted );
			}
			else
			{
				if( UIConvertUtf16BEToAnsi( storage + offset, length, converted, sizeof( converted )))
					UIAppendFontCandidate( candidates, count, maxCandidates, converted );
			}
		}
	}

	return count;
}

static HFONT UICreateVerifiedFont( HDC hDC, const char *faceName, int tall, int weight, int flags, int charset )
{
	if( !hDC || !faceName || !faceName[0] )
		return NULL;

	HFONT hFont = ::CreateFontA( tall, 0, 0, 0, weight,
		flags & FONT_ITALIC,
		flags & FONT_UNDERLINE,
		flags & FONT_STRIKEOUT,
		charset, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		PROOF_QUALITY, DEFAULT_PITCH | FF_DONTCARE, faceName );

	if( !hFont )
		return NULL;

	HGDIOBJ previous = ::SelectObject( hDC, hFont );
	char actualFace[LF_FACESIZE] = "";
	const int actualLen = ::GetTextFaceA( hDC, sizeof( actualFace ), actualFace );
	if( previous )
		::SelectObject( hDC, previous );

	if( actualLen <= 0 || !UIFontFaceNamesMatch( actualFace, faceName ) )
	{
		::DeleteObject( hFont );
		return NULL;
	}

	return hFont;
}

CWinAPIFont::CWinAPIFont( ) : CBaseFont( ),
	m_hFont( NULL ), m_hDC( NULL ), m_hDIB( NULL ),
	m_hPrevFont( NULL ), m_hPrevBitmap( NULL ),
	m_hFontResource( NULL ), m_pPrivateFontData( NULL )
{
}

CWinAPIFont::~CWinAPIFont( )
{
	if( m_hDC )
	{
		if( m_hPrevFont )
			::SelectObject( m_hDC, m_hPrevFont );
		if( m_hPrevBitmap )
			::SelectObject( m_hDC, m_hPrevBitmap );
	}

	if( m_hFont )
		::DeleteObject( m_hFont );
	if( m_hDIB )
		::DeleteObject( m_hDIB );
	if( m_hDC )
		::DeleteDC( m_hDC );
	if( m_hFontResource )
		::RemoveFontMemResourceEx( m_hFontResource );
	if( m_pPrivateFontData )
		EngFuncs::COM_FreeFile( m_pPrivateFontData );
}

int CALLBACK FontEnumProc( const LOGFONTA *, const TEXTMETRICA *, DWORD, LPARAM lpParam )
{
	CWinAPIFont *font = ( CWinAPIFont * )lpParam;
	font->m_bFound = true;

	return 0;
}

bool CWinAPIFont::Create( const char *name, int tall, int weight, int blur, float brighten, int outlineSize, int scanlineOffset, float scanlineScale, int flags )
{
	char candidateNames[16][LF_FACESIZE] = {{ 0 }};
	int candidateCount = 0;
	const char *sourceName = name;

	Q_strncpy( m_szName, sourceName, sizeof( m_szName ) );

	if( UIFontLooksLikeGamePath( name ))
	{
		DWORD numFonts = 0;
		int fontDataLen = 0;

		m_pPrivateFontData = EngFuncs::COM_LoadFile( name, &fontDataLen );
		if( !m_pPrivateFontData || fontDataLen <= 0 )
		{
			Con_DPrintf( "Couldn't create windows font %s: failed to load file\n", name );
			return false;
		}

		m_hFontResource = ::AddFontMemResourceEx( m_pPrivateFontData, fontDataLen, 0, &numFonts );
		if( !m_hFontResource )
		{
			Con_DPrintf( "Couldn't create windows font %s: AddFontMemResourceEx failed\n", name );
			return false;
		}

		candidateCount = UICollectFontFaceNamesFromMemory( m_pPrivateFontData, fontDataLen, candidateNames, 16 );

		char fileBase[LF_FACESIZE] = "";
		COM_FileBase( name, fileBase );
		UIAppendFontCandidate( candidateNames, candidateCount, 16, fileBase );
	}
	else
	{
		UIAppendFontCandidate( candidateNames, candidateCount, 16, name );
	}

	m_iTall = tall + 6;
	m_iWeight = weight;
	m_iFlags = flags;

	m_iBlur = blur;
	m_fBrighten = brighten;

	m_iOutlineSize = outlineSize;

	m_iScanlineOffset = scanlineOffset;
	m_fScanlineScale = scanlineScale;

	// create device context
	m_hDC = ::CreateCompatibleDC( NULL );
	if( !m_hDC )
		return false;

	int charset = DEFAULT_CHARSET;

	for( int i = 0; i < candidateCount && !m_hFont; ++i )
	{
		m_hFont = UICreateVerifiedFont( m_hDC, candidateNames[i], m_iTall, m_iWeight, m_iFlags, charset );
		if( m_hFont )
		{
			Con_DPrintf( "UI font %s resolved to \"%s\"\n", sourceName, candidateNames[i] );
			break;
		}
	}

	if( !m_hFont )
	{
		Con_DPrintf( "Couldn't create windows font %s: no matching face found\n", sourceName );
		return false;
	}

	// set as active font
	::SetMapMode( m_hDC, MM_TEXT );
	m_hPrevFont = ::SelectObject( m_hDC, m_hFont );
	::SetTextAlign( m_hDC, TA_LEFT | TA_TOP | TA_UPDATECP );

	::TEXTMETRIC tm = { 0 };
	if( !GetTextMetrics( m_hDC, &tm ) )
	{
		Con_DPrintf( "Couldn't create windows font %s: GetTextMetrics failed\n", name );
		return false;
	}

	m_iHeight = tm.tmHeight + 2 * m_iOutlineSize;
	m_iMaxCharWidth = tm.tmMaxCharWidth;
	m_iAscent = tm.tmAscent;

	m_rgiBitmapSize[0] = tm.tmMaxCharWidth + m_iOutlineSize * 2;
	m_rgiBitmapSize[1] = tm.tmHeight + m_iOutlineSize * 2;

	::BITMAPINFOHEADER header = { 0 };
	header.biSize = sizeof( header );
	header.biWidth = m_rgiBitmapSize[0];
	header.biHeight = -m_rgiBitmapSize[1];
	header.biPlanes = 1;
	header.biBitCount = 32;
	header.biCompression = BI_RGB;

	m_hDIB = ::CreateDIBSection( m_hDC, ( BITMAPINFO* )&header, DIB_RGB_COLORS, ( void** )&m_pBuf, NULL, 0 );
	m_hPrevBitmap = ::SelectObject( m_hDC, m_hDIB );

	return true;
}

void CWinAPIFont::GetCharRGBA( int ch, Point pt, Size sz, unsigned char *rgba, Size &drawSize )
{
	// set us up to render into our dib
	::SelectObject( m_hDC, m_hFont );

	int a, b, c;
	GetCharABCWidths( ch, a, b, c );
	
	int wide = b;
	if( m_iFlags & FONT_UNDERLINE )
	{
		wide += ( a + c );
	}
	
	int tall = m_iHeight;
	GLYPHMETRICS glyphMetrics;
	MAT2 mat2 = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
	int bytesNeeded = 0;
	
	// try and get the glyph directly

	::SelectObject( m_hDC, m_hFont );
	bytesNeeded = ::GetGlyphOutline( m_hDC, ch, GGO_GRAY8_BITMAP, &glyphMetrics, 0, NULL, &mat2 );
	
	if( bytesNeeded > 0 )
	{
		// take it
		unsigned char *lpbuf = ( unsigned char * )_alloca( bytesNeeded );
		::GetGlyphOutline( m_hDC, ch, GGO_GRAY8_BITMAP, &glyphMetrics, bytesNeeded, lpbuf, &mat2 );
		
		// rows are on DWORD boundaries
		wide = glyphMetrics.gmBlackBoxX;
		while( wide % 4 != 0 )
		{
			wide++;
		}

		// see where we should start rendering
		int pushDown = m_iAscent - glyphMetrics.gmptGlyphOrigin.y;
		
		// set where we start copying from
		int xstart = 0;
		
		// don't copy the first set of pixels if the antialiased bmp is bigger than the char width
		if( ( int )glyphMetrics.gmBlackBoxX >= b + 2 )
		{
			xstart = ( glyphMetrics.gmBlackBoxX - b ) / 2;
		}

		// iterate through copying the generated dib into the texture
		for( unsigned int j = 0; j < glyphMetrics.gmBlackBoxY; j++ )
		{
			for( unsigned int i = xstart; i < glyphMetrics.gmBlackBoxX; i++ )
			{
				int x = i - xstart + m_iBlur + m_iOutlineSize;
				int y = j + pushDown;
				if( ( x >= 0 ) && ( y >= 0 ) && ( x < sz.w ) && ( y < sz.h ) )
				{
					unsigned char grayscale = lpbuf[( j*wide + i )];

					float r, g, b, a;
					if( grayscale )
					{
						r = g = b = 1.0f;
						a = ( grayscale + 0 ) / 64.0f;
						if( a > 1.0f ) a = 1.0f;
					}
					else
					{
						r = g = b = 0.0f;
						a = 0.0f;
					}

					unsigned char *dst = &rgba[( y*sz.w + x ) * 4];
					dst[0] = ( unsigned char )( r * 255.0f );
					dst[1] = ( unsigned char )( g * 255.0f );
					dst[2] = ( unsigned char )( b * 255.0f );
					dst[3] = ( unsigned char )( a * 255.0f );
				}
			}
		}

		drawSize.w = glyphMetrics.gmBlackBoxX - xstart + m_iOutlineSize * 2 + m_iBlur * 2;
		drawSize.h = glyphMetrics.gmBlackBoxY;
	}
	else
	{
		// use render-to-bitmap to get our font texture
		::SetBkColor( m_hDC, RGB( 0, 0, 0 ) );
		::SetTextColor( m_hDC, RGB( 255, 255, 255 ) );
		::SetBkMode( m_hDC, OPAQUE );
		if( m_iFlags & FONT_UNDERLINE )
		{
			::MoveToEx( m_hDC, 0, 0, NULL );
		}
		else
		{
			::MoveToEx( m_hDC, -a, 0, NULL );
		}

		// render the character
		wchar_t wch = ( wchar_t )ch;

		// just use the unicode renderer
		::ExtTextOutW( m_hDC, 0, 0, 0, NULL, &wch, 1, NULL );

		::SetBkMode( m_hDC, TRANSPARENT );
		if( wide > m_rgiBitmapSize[0] )
		{
			wide = m_rgiBitmapSize[0];
		}
		if( tall > m_rgiBitmapSize[1] )
		{
			tall = m_rgiBitmapSize[1];
		}

		// iterate through copying the generated dib into the texture
		for( int j = ( int )m_iOutlineSize; j < tall - ( int )m_iOutlineSize; j++ )
		{
			// only copy from within the dib, ignore the outline border we are artificially adding
			for( int i = ( int )m_iOutlineSize; i < wide - ( int )m_iOutlineSize; i++ )
			{
				if( ( i < sz.w ) && ( j < sz.h ) )
				{
					unsigned char *src = &m_pBuf[( i + j*m_rgiBitmapSize[0] ) * 4];
					unsigned char *dst = &rgba[( i + j*sz.w ) * 4];

					// Don't want anything drawn for tab characters.
					unsigned char r, g, b;
					if( ch == '\t' )
					{
						r = g = b = 0;
					}
					else
					{
						r = src[0];
						g = src[1];
						b = src[2];
					}

					// generate alpha based on luminance conversion
					dst[0] = r;
					dst[1] = g;
					dst[2] = b;
					dst[3] = ( unsigned char )( ( float )r * 0.34f + ( float )g * 0.55f + ( float )b * 0.11f );
				}
			}
		}

		drawSize.w = wide + m_iOutlineSize + m_iBlur * 2;
		drawSize.h = tall;
	}

	if( drawSize.w < 0 )
		drawSize.w = 0;
	else if( drawSize.w > sz.w )
		drawSize.w = sz.w;

	if( drawSize.h < 0 )
		drawSize.h = 0;
	else if( drawSize.h > sz.h )
		drawSize.h = sz.h;

	ApplyBlur( sz, rgba );
	ApplyOutline( Point( 0, 0 ), sz, rgba );
	ApplyScanline( sz, rgba );
	ApplyStrikeout( sz, rgba );
}

void CWinAPIFont::GetCharABCWidthsNoCache( int ch, int &a, int &b, int &c )
{
	// not in the cache, get from windows (this call is a little slow)
	::SelectObject( m_hDC, m_hFont );
	ABC abc;
	if( ::GetCharABCWidthsW( m_hDC, ch, ch, &abc ) || ::GetCharABCWidthsA( m_hDC, ch, ch, &abc ) )
	{
		a = abc.abcA;
		b = abc.abcB;
		c = abc.abcC;
	}
	else
	{
		// failed to get width, just use the max width
		a = 0;
		b = m_iMaxCharWidth;
		c = 0;
	}
}

bool CWinAPIFont::HasChar( int ch ) const
{
	return true;
}

#endif // WIN32
