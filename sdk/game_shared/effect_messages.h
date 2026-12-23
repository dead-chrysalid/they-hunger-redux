// Sizes in bytes of the user messages that carry positions. The server registers them with these, and the client
// checks them, so both have to change together: use these names on both sides.
#ifndef EFFECT_MESSAGES_H
#define EFFECT_MESSAGES_H

#define COORD_SIZE			4	// WRITE_COORD and READ_COORD: a float

#define DAMAGE_MESSAGE_SIZE		( 2 + 4 + 3 * COORD_SIZE )		// armor, health, type, where from
#define TRAIL_MESSAGE_SIZE		( 1 + 6 * COORD_SIZE + 1 )		// shooter, start, end, bullet type
#define TESLA_MESSAGE_SIZE		( 1 + 6 * COORD_SIZE )			// shooter, start, end
#define SPLASH_MESSAGE_SIZE		( 3 * COORD_SIZE + 1 )			// surface, strength x 40
#define IMPACT_MESSAGE_SIZE		( 2 + 3 * COORD_SIZE + 3 + 3 )		// entity, point, direction, damage, kind, blood

#endif//EFFECT_MESSAGES_H
