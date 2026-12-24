/*
mesh_export.c - writes the map that is in memory as a world.glb, which needs no source any more. See mesh_edit.c
*/
#include "common.h"
#include "mod_local.h"
#include "xash3d_mathlib.h"
#include "mesh_map.h"
#include "mesh_edit.h"
#include "gltf.h"

typedef struct
{
	byte	*data;
	size_t	size, room;
} grow_t;

typedef struct
{
	const model_t	*world;
	grow_t		json, bin;
	grow_t		views, accessors, meshes, nodes, materials, images;
	int		numviews, numaccessors, nummeshes, numnodes, nummaterials, numimages;
	int		*material;	// of each texture, or -1
	const byte	*bsp;
	const int		*list;	// of faces, instead of all that follow each other
	vec3_t		origin;
	int		quarters;	// turned to the left by these
} export_t;

static void Grow( grow_t *g, const void *data, size_t size )
{
	if( g->size + size + 1 > g->room )
	{
		g->room = Q_max( g->room * 2, g->size + size + 65536 );
		g->data = Z_Realloc( g->data, g->room );
	}
	memcpy( g->data + g->size, data, size );
	g->size += size;
	g->data[g->size] = 0;
}

static void Say( grow_t *g, const char *format, ... )
{
	char	line[4096];
	va_list	args;

	va_start( args, format );
	Q_vsnprintf( line, sizeof( line ), format, args );
	va_end( args );
	Grow( g, line, Q_strlen( line ));
}

// a text as JSON has it
static void SayText( grow_t *g, const char *text )
{
	Grow( g, "\"", 1 );
	for( ; *text; text++ )
	{
		if( *text == '"' || *text == '\\' ) Grow( g, "\\", 1 );
		if( (byte)*text < 32 ) Say( g, "\\u%04x", (byte)*text );
		else Grow( g, text, 1 );
	}
	Grow( g, "\"", 1 );
}

static int Export_View( export_t *e, const void *data, size_t size )
{
	const size_t	offset = e->bin.size;

	Grow( &e->bin, data, size );
	while( e->bin.size & 3 ) Grow( &e->bin, "", 1 );
	Say( &e->views, "%s{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u}", e->numviews ? "," : "", (uint)offset, (uint)size );
	return e->numviews++;
}

static int Export_Accessor( export_t *e, const float *data, int count, int parts )
{
	const int	view = Export_View( e, data, count * parts * sizeof( float ));
	float	low[3] = { 1e30f, 1e30f, 1e30f }, high[3] = { -1e30f, -1e30f, -1e30f };
	int	i;

	for( i = 0; i < count * parts; i++ )
	{
		low[i % parts] = Q_min( low[i % parts], data[i] );
		high[i % parts] = Q_max( high[i % parts], data[i] );
	}
	Say( &e->accessors, "%s{\"bufferView\":%i,\"componentType\":5126,\"count\":%i,\"type\":\"VEC%i\"", e->numaccessors ? "," : "", view, count, parts );
	if( parts == 3 )
		Say( &e->accessors, ",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]", low[0], low[1], low[2], high[0], high[1], high[2] );
	Say( &e->accessors, "}" );
	return e->numaccessors++;
}

static float Export_Linear( byte value )
{
	const float	c = value / 255.0f;

	return c <= 0.04045f ? c / 12.92f : powf(( c + 0.055f ) / 1.055f, 2.4f );
}

static int Export_Material( export_t *e, int texture )
{
	const dextrahdr_t	*extra = (const dextrahdr_t *)( e->bsp + sizeof( dheader_t ));
	const byte	*lump = e->bsp + extra->lumps[LUMP_MAPPICTURES].fileofs, *bytes;
	const dmappicture_t	*picture = MapEdit_Picture( texture, &bytes );
	const char	*name = e->world->textures[texture]->name;
	int		i, same = 0;

	if( e->material[texture] >= 0 ) return e->material[texture];
	if( !picture )
	{
		picture = (const dmappicture_t *)lump + texture;
		bytes = lump + picture->offset;
	}
	for( i = 0; i < e->world->numtextures; i++ )
		if( e->material[i] >= 0 && !Q_strcmp( e->world->textures[i]->name, name )) same++;
	Say( &e->materials, "%s{\"name\":", e->nummaterials ? "," : "" );
	SayText( &e->materials, picture->label[0] ? va( "%s@%s", name, picture->label ) : same ? va( "%s.%03i", name, same ) : name );
	if( picture->size )
	{
		const int	view = Export_View( e, bytes, picture->size );

		Say( &e->images, "%s{\"bufferView\":%i,\"mimeType\":\"image/%s\",\"name\":", e->numimages ? "," : "", view, Q_strstr( picture->extension, "png" ) ? "png" : "jpeg" );
		SayText( &e->images, name );
		Say( &e->images, "}" );
		Say( &e->materials, ",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":%i},\"metallicFactor\":0", e->numimages++ );
	}
	else Say( &e->materials, ",\"pbrMetallicRoughness\":{\"metallicFactor\":0" );
	Say( &e->materials, ",\"baseColorFactor\":[%.6g,%.6g,%.6g,%.6g]}}", Export_Linear( picture->color[0] ), Export_Linear( picture->color[1] ),
		Export_Linear( picture->color[2] ), picture->color[3] / 255.0f );
	return e->material[texture] = e->nummaterials++;
}

// solid: only the faces that stop something, 0: only the others, -1: all. Returns the mesh, or -1 if there are no faces
static int Export_Mesh( export_t *e, int first, int count, int solid )
{
	static const int	order[3] = { 0, 2, 1 };	// as in Map_AddFace
	const model_t	*world = e->world;
	int		*next = Z_Malloc( Q_max( count, 1 ) * sizeof( int ));
	int		*heads = Z_Malloc( world->numtextures * sizeof( int ));
	float		*points = Z_Malloc( Q_max( count, 1 ) * 9 * sizeof( float )), *uvs = Z_Malloc( Q_max( count, 1 ) * 6 * sizeof( float ));
	int		i, j, t, parts = 0;

	for( t = 0; t < world->numtextures; t++ ) heads[t] = -1;
	for( i = count - 1; i >= 0; i-- )
	{
		const msurface_t	*surf = &world->surfaces[e->list ? e->list[i] : first + i];
		const int		flags = surf->texinfo->flags;

		if(( flags & ( TEX_NODRAW|TEX_NOTSOLID )) == ( TEX_NODRAW|TEX_NOTSOLID )) continue;	// hidden by the editor
		if( solid >= 0 && solid == ( FBitSet( flags, TEX_NOTSOLID ) != 0 )) continue;
		for( t = 0; t < world->numtextures && world->textures[t] != surf->texinfo->texture; t++ );
		if( t == world->numtextures ) continue;
		next[i] = heads[t];
		heads[t] = i;
	}
	for( t = 0; t < world->numtextures; t++ )
	{
		int	n = 0, material, position, uv;

		for( i = heads[t]; i >= 0; i = next[i] )
		{
			const msurface_t	*surf = &world->surfaces[e->list ? e->list[i] : first + i];

			for( j = 0; j < 3; j++, n++ )
			{
				const int		edge = world->surfedges[surf->firstedge + order[j]];
				const float	*v = world->vertexes[edge >= 0 ? world->edges[edge].v[0] : world->edges[-edge].v[1]].position;

				vec3_t		p;
				int		k;

				VectorSubtract( v, e->origin, p );
				for( k = 0; k < e->quarters; k++ )
				{
					const float	x = p[0];

					p[0] = -p[1];
					p[1] = x;
				}
				points[n * 3] = p[1] / GLTF_UNITS;
				points[n * 3 + 1] = p[2] / GLTF_UNITS;
				points[n * 3 + 2] = p[0] / GLTF_UNITS;
				uvs[n * 2] = ( DotProduct( v, surf->texinfo->vecs[0] ) + surf->texinfo->vecs[0][3] ) / surf->texinfo->texture->width;
				uvs[n * 2 + 1] = ( DotProduct( v, surf->texinfo->vecs[1] ) + surf->texinfo->vecs[1][3] ) / surf->texinfo->texture->height;
			}
		}
		if( !n ) continue;
		material = Export_Material( e, t );
		position = Export_Accessor( e, points, n, 3 );
		uv = Export_Accessor( e, uvs, n, 2 );
		if( !parts ) Say( &e->meshes, "%s{\"primitives\":[", e->nummeshes ? "," : "" );
		Say( &e->meshes, "%s{\"attributes\":{\"POSITION\":%i,\"TEXCOORD_0\":%i},\"material\":%i}", parts++ ? "," : "", position, uv, material );
	}
	if( parts ) Say( &e->meshes, "]}" );
	Z_Free( next );
	Z_Free( heads );
	Z_Free( points );
	Z_Free( uvs );
	return parts ? e->nummeshes++ : -1;
}

static void Export_Walls( export_t *e, const char *name, int first, int count, grow_t *children )
{
	int	solid;

	for( solid = 1; solid >= 0; solid-- )
	{
		const int	mesh = Export_Mesh( e, first, count, solid );

		if( mesh < 0 ) continue;
		Say( &e->nodes, "%s{\"name\":\"%s %s\",\"mesh\":%i%s}", e->numnodes ? "," : "", name, solid ? "walls" : "details", mesh, solid ? "" : ",\"extras\":{\"solid\":0}" );
		Say( children, "%s%i", children->size ? "," : "", e->numnodes++ );
	}
}

// one block of the text of the entities becomes an object. Returns its zone, or -1
static char *Export_Entity( export_t *e, char *text, const map_layout_t *layout, int *zone )
{
	char	key[MAX_TOKEN], value[MAX_TOKEN];
	string	classname = "entity";
	grow_t	extras = { NULL };
	vec3_t	origin = { 0.0f };
	int	model = 0, mesh = -1, i;

	*zone = -1;
	while(( text = COM_ParseFile( text, key, sizeof( key ))) != NULL && key[0] != '}' )
	{
		if( key[0] == '{' ) continue;
		if(( text = COM_ParseFile( text, value, sizeof( value ))) == NULL ) break;
		if( !Q_strcmp( key, "_zone" ))
		{
			for( i = 0; i < layout->numzones; i++ )
				if( !Q_strcmp( layout->zones[i].name, value )) *zone = i;
			continue;
		}
		if( !Q_strcmp( key, "_prop" )) continue;
		if( !Q_strcmp( key, "origin" )) { Q_atov( origin, value, 3 ); continue; }
		if( !Q_strcmp( key, "model" ) && value[0] == '*' ) { model = Q_atoi( value + 1 ); continue; }
		if( !Q_strcmp( key, "classname" )) Q_strncpy( classname, value, sizeof( classname ));
		if( extras.size ) Say( &extras, "," );
		SayText( &extras, key );
		Say( &extras, ":" );
		SayText( &extras, value );
	}
	if( !extras.size ) SayText( &extras, "was" ), Say( &extras, ":\"empty\"" );
	if( model > 0 && model < e->world->numsubmodels )
		mesh = Export_Mesh( e, e->world->submodels[model].firstface, e->world->submodels[model].numfaces, -1 );
	Say( &e->nodes, "%s{\"name\":", e->numnodes ? "," : "" );
	SayText( &e->nodes, classname );
	Say( &e->nodes, ",\"translation\":[%.9g,%.9g,%.9g]", origin[1] / GLTF_UNITS, origin[2] / GLTF_UNITS, origin[0] / GLTF_UNITS );
	if( mesh >= 0 ) Say( &e->nodes, ",\"mesh\":%i", mesh );
	Say( &e->nodes, ",\"extras\":{" );
	Grow( &e->nodes, extras.data, extras.size );
	Say( &e->nodes, "}}" );
	Z_Free( extras.data );
	return text;
}

static void Export_File( export_t *e, const grow_t *roots, grow_t *file )
{
	uint	head[5];
	int	i;

	Say( &e->json, "{\"asset\":{\"version\":\"2.0\",\"generator\":\"They Hunger Redux map editor\"},\"scene\":0,\"scenes\":[{\"nodes\":[" );
	Grow( &e->json, roots->data, roots->size );
	Say( &e->json, "]}],\"nodes\":[" );
	Grow( &e->json, e->nodes.data, e->nodes.size );
	Say( &e->json, "],\"meshes\":[" );
	Grow( &e->json, e->meshes.data, e->meshes.size );
	Say( &e->json, "],\"materials\":[" );
	Grow( &e->json, e->materials.data, e->materials.size );
	if( e->numimages )
	{
		Say( &e->json, "],\"textures\":[" );
		for( i = 0; i < e->numimages; i++ ) Say( &e->json, "%s{\"source\":%i}", i ? "," : "", i );
		Say( &e->json, "],\"images\":[" );
		Grow( &e->json, e->images.data, e->images.size );
	}
	Say( &e->json, "],\"accessors\":[" );
	Grow( &e->json, e->accessors.data, e->accessors.size );
	Say( &e->json, "],\"bufferViews\":[" );
	Grow( &e->json, e->views.data, e->views.size );
	Say( &e->json, "],\"buffers\":[{\"byteLength\":%u}]}", (uint)e->bin.size );
	while( e->json.size & 3 ) Grow( &e->json, " ", 1 );

	head[0] = 0x46546C67;	// glTF
	head[1] = 2;
	head[2] = 12 + 8 + e->json.size + 8 + e->bin.size;
	head[3] = e->json.size;
	head[4] = 0x4E4F534A;
	Grow( file, head, sizeof( head ));
	Grow( file, e->json.data, e->json.size );
	head[0] = e->bin.size;
	head[1] = 0x004E4942;
	Grow( file, head, 8 );
	Grow( file, e->bin.data, e->bin.size );
}

static void Export_Free( export_t *e )
{
	grow_t	*all[] = { &e->json, &e->bin, &e->views, &e->accessors, &e->meshes, &e->nodes, &e->materials, &e->images };
	int	i;

	for( i = 0; i < (int)ARRAYSIZE( all ); i++ )
		if( all[i]->data ) Z_Free( all[i]->data );
	Z_Free( e->material );
}

byte *Map_MakeGlb( const model_t *world, const map_layout_t *layout, const int *faces, int count, const vec3_t origin, int quarters, size_t *size )
{
	export_t	e = { world };
	grow_t	roots = { NULL }, file = { NULL };
	int	i;

	e.bsp = layout->bsp;
	e.list = faces;
	e.quarters = quarters;
	VectorCopy( origin, e.origin );
	e.material = Z_Malloc( world->numtextures * sizeof( int ));
	for( i = 0; i < world->numtextures; i++ ) e.material[i] = -1;
	i = Export_Mesh( &e, 0, count, -1 );
	if( i >= 0 )
	{
		Say( &e.nodes, "{\"name\":\"asset\",\"mesh\":%i}", i );
		Say( &roots, "0" );
		Export_File( &e, &roots, &file );
		Z_Free( roots.data );
	}
	Export_Free( &e );
	*size = file.size;
	return file.data;
}

qboolean Map_WriteGlb( const char *path, const model_t *world, const map_layout_t *layout, int numfaces, int numvolumes )
{
	export_t	e = { world };
	grow_t	children[MAP_MAX_ZONES + 1] = {{ NULL }}, roots = { NULL }, file = { NULL };
	char	*text = world->entities, *next;
	int	i, zone;
	qboolean	good;

	e.bsp = layout->bsp;
	e.material = Z_Malloc( world->numtextures * sizeof( int ));
	for( i = 0; i < world->numtextures; i++ ) e.material[i] = -1;

	for( i = 0; i < layout->numzones; i++ )
		Export_Walls( &e, layout->zones[i].name, layout->zones[i].firstface, layout->zones[i].numfaces, &children[i] );
	if( numfaces ) Export_Walls( &e, "added", layout->firstspare, numfaces, &children[MAP_MAX_ZONES] );
	while( text && ( next = Q_strchr( text, '{' )) != NULL )
	{
		const int	before = e.numnodes;
		const char	*model = Q_strstr( next, "\"model\" \"*" ), *prop = Q_strstr( next, "\"_prop\"" ), *end = Q_strchr( next, '}' );

		// water and things that the editor made are written below, as they are now
		if( end && layout->nummodels && (( model && model < end && Q_atoi( model + 10 ) >= layout->firstmodel ) || ( prop && prop < end )))
		{
			text = (char *)end + 1;
			continue;
		}
		text = Export_Entity( &e, next, layout, &zone );
		e.numnodes++;
		Say( &children[zone >= 0 ? zone : MAP_MAX_ZONES], "%s%i", children[zone >= 0 ? zone : MAP_MAX_ZONES].size ? "," : "", before );
	}
	for( i = 0; i < numvolumes; i++ )
	{
		Export_Entity( &e, (char *)MapEdit_VolumeEntity( i, layout->firstmodel + i ), layout, &zone );
		Say( &children[MAP_MAX_ZONES], "%s%i", children[MAP_MAX_ZONES].size ? "," : "", e.numnodes++ );
	}
	for( i = 0; i < MapEdit_NumProps(); i++ )
	{
		const char	*name, *entity = MapEdit_PropEntity( i, layout->firstslot );
		int		first, count = MapEdit_PropFaces( i, &first, &zone, &name );

		if( zone < 0 ) zone = MAP_MAX_ZONES;
		if( count ) Export_Walls( &e, name, first, count, &children[zone] );
		if( !entity ) continue;
		Export_Entity( &e, (char *)entity, layout, &first );
		Say( &children[zone], "%s%i", children[zone].size ? "," : "", e.numnodes++ );
	}
	text = (char *)MapEdit_PropLights( false );
	while( text && ( text = Q_strchr( text, '{' )) != NULL )
	{
		text = Export_Entity( &e, text, layout, &zone );
		if( zone < 0 ) zone = MAP_MAX_ZONES;
		Say( &children[zone], "%s%i", children[zone].size ? "," : "", e.numnodes++ );
	}
	for( i = 0; i < layout->numzones; i++ )
	{
		if( !children[i].size ) continue;
		Say( &e.nodes, ",{\"name\":" );
		SayText( &e.nodes, layout->zones[i].name );
		Say( &e.nodes, ",\"children\":[" );
		Grow( &e.nodes, children[i].data, children[i].size );
		Say( &e.nodes, "]}" );
		Say( &roots, "%s%i", roots.size ? "," : "", e.numnodes++ );
	}
	if( children[MAP_MAX_ZONES].size )
	{
		if( roots.size ) Say( &roots, "," );
		Grow( &roots, children[MAP_MAX_ZONES].data, children[MAP_MAX_ZONES].size );
	}

	Export_File( &e, &roots, &file );
	good = FS_WriteFile( path, file.data, file.size );

	for( i = 0; i <= MAP_MAX_ZONES; i++ )
		if( children[i].data ) Z_Free( children[i].data );
	if( roots.data ) Z_Free( roots.data );
	Z_Free( file.data );
	Export_Free( &e );
	return good;
}
