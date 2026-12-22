#ifndef TH_ENEMIES_H
#define TH_ENEMIES_H
// Enemies on modern skeletal models: monster_th_fatty, monster_th_executioner,
// monster_th_dog and monster_th_mosquito. See docs/new_enemies.md.
class CBasePlayer;
// mob_* debug commands (sv_cheats, single player). TRUE when the command was one of them.
BOOL MobCommand( CBasePlayer *player, const char *command );
#endif
