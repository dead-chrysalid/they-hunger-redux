# Pickup animation notes

Successful world pickups send the one-byte `PickupFx` user message. The client
shows up to three category animations concurrently. Each message starts an
animation immediately in a stable vertical stack row; a fourth overlapping
pickup replaces the oldest active row.

Categories are assigned as follows:

- newly acquired weapon entities: weapon
- duplicate weapon entities that transfer into an existing weapon: ammo
- dynamite (`WEAPON_HANDGRENADE`) and rats (`WEAPON_SNARK`): consumable
- successful `CBasePlayerAmmo` touches: ammo
- health kits, including the first kit that grants the syringe weapon: healing

Each icon grows into a single overshoot pulse near screen center, settles, then
flies along a shallow arc to the lower-left corner while shrinking and fading.
The F9 Cvar Editor exposes enable, a one-to-three simultaneous-icon limit,
opacity, start/target placement, base size, vertical stack spacing, flight arc,
scale stages, and all three timing stages. Three remains the hard upper limit.
