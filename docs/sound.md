# Sound

## Settings (OPTIONS, SOUND)

| Menu | Console | |
| --- | --- | --- |
| LISTENING WITH | `s_headphones` 1/0 | Headphones: every direction, also behind and above. Speakers: left and right as before |
| ROOM SOUND | `s_room` 1/0 | Walls and doors muffle, rooms echo |
| SOUND SYSTEM | `s_mixer` 1/0 | NEW, or HALF-LIFE: the old mixer, in case something is broken. Works while the game runs |
| | `s_roomvolume` 1 | Loudness of the echo |
| | `s_smooth` 0/1 | 1 smooths sounds with a low sample rate, they lose some edge |

## sound/sound.json

Changes are loaded while the game runs (with `-dev`, or `s_reload 2`).

```json
{
	"sounds": {
		"weapons/357_shot1.wav": { "files": ["weapons/357_a.wav", "weapons/357_b.wav"], "pitch": [97, 103], "loudness": [0.9, 1], "range": 3000 },
		"house/creak": { "files": ["house/creak1.ogg", "house/creak2.ogg"] }
	},
	"rooms": { "25": { "seconds": 3.5, "loudness": 0.3, "treble": 0.4 } }
}
```

- Left: what the game, a map or a script asks for. It can be a file, or only a name.
- `files`: one of them is taken, never the same twice in a row. Without it the file itself is played.
- `pitch` in percent and `loudness` (1: unchanged), a number or from - to. `range`: nobody hears it from so many units on.
- `rooms`: the number of an `env_sound`. Without an entry the map decides how a place echoes, and the number changes it a little. With one, only this counts.

## Files

`.wav`, `.mp3` and `.ogg` (Vorbis), one or two channels. When a `.wav` that is asked for is not there, a `.ogg` with the same name is taken. The comment `LOOPSTART=<sample>` makes an `.ogg` repeat:
`ffmpeg -i wind.wav -metadata LOOPSTART=0 -c:a libvorbis wind.ogg`. A changed file is loaded within seconds.

## Looking for a mistake

`s_channels`: everything that plays, how loud and how muffled. `s_room_info 1`: size, walls, sky, echoes of the place. `s_path x y z`: how a sound from there would get here, and what is in the way.
`s_play_near <file> <forward> <right> <up>`. `s_times`: time of the mixer. `s_record <name>`, `s_record`: everything that is heard into a `.wav`.

How it works: `s_space.c`, `s_room.c`, `s_mixer.c` say it at their beginning.
