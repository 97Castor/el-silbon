# El Silbón

![El Silbón under the moon](pictures/banner.jpg)

A ghost from the plains of Venezuela hunts you at night in GTA VI. He is two and a half metres tall, wears a wide straw
hat and carries a sack of bones. You hear him long before you see him. A story mode mod that needs
[ViceHook](https://github.com/0x000NULL/vicehook) 0.32 or newer.

**The quieter he whistles, the closer he is.**

> This is a trial version. It works in a small test world of its own, but it has not been proven in the game yet: save into a
> separate slot first.

## How he hunts

- He comes every night from 21:00 to 04:00, in the city and in the swamp, whether you are alone or not.
- He walks. Straight at you, always a little faster than you go, and where there is no way for him he comes through the wall.
- His whistle is the one of the legend: do re mi fa, higher and higher, then down to one long, trembling note. It is deep
  for Jason and thin for Lucia. Loud and close means that he is far. It never comes from where he stands, but the bones in
  his sack do.
- When the whistling stops, he runs.
- Shoot him, and he clutches his wounds and can hardly walk. More bullets, more time: eight seconds at the most. Then he
  screams, and comes after you much faster than before. Be far away by then.
- A car does not save you. He lifts it over his head with you in it, and throws it. The third time he pulls you out.
- Nothing kills him. A dog keeps him away, and dawn sends him home.
- If he catches you, you go into the sack. You wake up at dawn, somewhere in the swamp, with less money.

| | |
|---|---|
| ![Your car, in his hands](pictures/car.jpg) | ![Shot, he clutches his wounds](pictures/wounded.jpg) |
| ![He waits on the path](pictures/path.jpg) | ![He comes](pictures/run.jpg) |
| ![His face](pictures/face.jpg) | ![The sack](pictures/sack.jpg) |

![From all sides](pictures/turnaround.jpg)

The pictures are renders of the model, not screenshots.

## Install

1. Install ViceHook 0.32 or newer, from your launcher's mod list or from
   [its releases](https://github.com/0x000NULL/vicehook/releases).
2. Download the zip from this page's releases. Copy everything in it (`ElSilbon.asi`, `ElSilbon.dll` and the `ElSilbon`
   folder) into the mods folder, next to `ViceHook.dll`.
3. Start the game and wait for the night.

The first start takes a few seconds longer. That is when his figure is put together from your own copy of the game: this
mod has no game files in it, and changes none in the game's folder. To remove the mod, delete the two files and the folder.

## Try him at once

Press **Delete**, day or night, and he comes. Press it again, and he runs at you. **Shift+Delete** sends him away.

The key, the hours, his loudness and the light on him are in `ElSilbon\settings.ini`.

## If something is wrong

Open an issue with these two files from the mods folder: `ElSilbon\log.txt` and `ViceHook.log`.

- *He is a stranger in ordinary clothes.* His own figure could not be put into the game, so somebody stands in for him.
  The log says why.
- *He stands in the ground or over it.* Change `height` in the settings.

Made for build 1.0.2.1 of the game.

## Build it

- `figure/` makes `ElSilbon.dll`, which puts his figure into the game: `cargo build --release` (Rust, 64-bit MSVC).
- `hunt/` makes `ElSilbon.asi`, the hunt itself: `cmake -B build -A x64`, then `cmake --build build --config Release`.
- `python tools/pack.py <ElSilbon.asi> <ElSilbon.dll>` puts them into a zip with the files in `package/`.
- A version tag does all of this on GitHub (`.github/workflows/release.yml`): the zips on the releases page are made there.
- `tools/sounds.py` makes all of his sounds (Python with NumPy and SciPy, and ffmpeg). `tools/figure.py` made `figure.bin` and the two pictures next to it from the
  Blender model, which is not in this repository.

`hunt/test/` is a small world with trees, streets, a car and a dog, where the finished plugin hunts a make-believe player
without the game. `python hunt/test/nights.py <folder> 20` runs twenty nights of each scene and looks at every frame of
them: he must never appear, jump or vanish in plain view, never hang in the air, a car he throws must come down again, and
the player must always get everything back.

## Licence

The code is under the [MIT licence](LICENSE). The figure, the sounds and the pictures may be shared only as part of this
mod. [NOTICE.md](NOTICE.md) names the work of others in it.

Not made or endorsed by Rockstar Games or Take-Two.
