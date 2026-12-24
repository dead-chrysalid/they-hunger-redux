/*
sv_savewrite.h - files of saved games are written by a thread of their own
*/
#pragma once
#ifndef SV_SAVEWRITE_H
#define SV_SAVEWRITE_H

typedef struct savefile_s savefile_t;

// Everything happens later, in this order. Names as for FS_Open, in the game folder
savefile_t *SaveFile_Open( const char *name );
void SaveFile_Write( savefile_t *f, const void *data, int size );
void SaveFile_Close( savefile_t *f );
void SaveFile_Rename( const char *oldname, const char *newname );
void SaveFile_Delete( const char *name );
// The files of all levels: how many there will be, and put them into another file, each with its name and size
int SaveFile_CountLevels( const char *pattern );
void SaveFile_AddLevels( savefile_t *f );
// Waits until all of it is on the disk. Before anything is read, deleted or listed there
void SaveFile_Finish( void );

#endif
