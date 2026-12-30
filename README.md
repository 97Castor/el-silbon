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
- You cannot lose him. However far you go, he comes after you. The screen always says how many metres away he is, and a red mark
  on the map goes with him.
- His whistle is the one of the legend: do re mi fa, higher and higher, then down to one long, trembling note. It is deep
  for Jason and thin for Lucia. Loud and close means that he is far. It never comes from where he stands, but the bones in
  his sack do.
- When the whistling stops, he runs.
- Shoot him, and he clutches his wounds and can hardly walk. More bullets, more time: eight seconds at the most. Then he
  screams, and comes after you much faster than before. Be far away by then.
- A car does not save you. He lifts it over his head with you in it, and throws it. The third time he pulls you out.
- Nor does distance, or a roof: he throws cars after you. Sometimes a live alligator.
- If he catches you, you go into the sack, and you have one chance to break out: hammer **E** (**A** on a pad). If you are too
  slow, you look out through a hole in the sack and see where he takes you, and wake up at dawn with less money: in the swamp,
  out at sea, on a golf course, on a dump truck, or on top of a skyscraper.
- Nothing kills him. A dog keeps him away, and dawn sends him home.

## What else he does

**With cars.** He sits on your back seat when you look round. He jumps on your roof and beats the glass, until you swerve him
off. He holds you by the bumper while your wheels spin. He tears off a door and throws it, swings your bike round his head,
groans under a bus, and pulls a helicopter down that is taking off. He juggles with cars when he thinks that nobody looks, and
bowls them into the bins. Car alarms go off wherever he walks.

**After you.** On all fours in his rage, over the roofs in the city, low through the reeds in the swamp. In a stolen car, on a
bicycle with a bell, or in a golf cart at twenty kilometres an hour.

**When you fight.** Hit his head, and his hat flies off: he goes back for it, dusts it down and puts it on. Hit his arm, and he
drops the sack and has to gather the bones. Set him on fire, and he runs on, burning. He catches a grenade and throws it back.
The police shoot at him, so he throws their car. With five stars he comes to see that too.

**The small and the big one.** Both have a figure of their own. The mini Silbón is 67 centimetres tall and kicks your ankles. He
cannot catch you, and three bullets are enough for him. The giant is 25 metres tall and steps over houses. He stoops and takes you
in his hand, but he turns slowly and cannot reach you in a house. He dies too, after about two hundred and fifty bullets.

**And.** He poses when you open the phone's camera with him in front of you. He opens an umbrella in the rain, whispers in
Spanish behind you, wears a Santa hat at Christmas and a pumpkin at Halloween, and sunbathes on the beach by day, where he
does nobody any harm.

## The menu

**F4** opens it (F6, if ViceMenu has F4 already). Call him the way you like, switch every one of his tricks on or off, and set
how far he throws, how often the mini and the giant come, his costume, the hours, the loudness and the light on him.

| | |
|---|---|
| ![Your car, in his hands](pictures/car.jpg) | ![Shot, he clutches his wounds](pictures/wounded.jpg) |
| ![He waits on the path](pictures/path.jpg) | ![He comes](pictures/run.jpg) |
| ![The giant](pictures/giant.jpg) | ![The mini, beside a car](pictures/mini.jpg) |
| ![At Christmas and at Halloween](pictures/costumes.jpg) | ![The sack](pictures/sack.jpg) |

![From all sides](pictures/turnaround.jpg)

The pictures are renders of the model, not screenshots.

## Install

1. Install ViceHook 0.32 or newer from [its releases](https://github.com/0x000NULL/vicehook/releases): the file
   `ViceHook-...-windows-x64.zip`. (Clancy's catalogue cannot install ViceHook at the moment, it takes another file of that release.)
2. If El Silbón is in your launcher's mod list, install him there, after deleting a copy you made by hand. If he is not, download
   the zip from this page's releases and copy everything in it (`ElSilbon.asi`, `ElSilbon.dll` and the `ElSilbon` folder) into
   the mods folder, next to `ViceHook.dll`.
3. Start the game and wait for the night.

The first start takes a few seconds longer. That is when his figure is put together from your own copy of the game: this
mod has no game files in it, and changes none in the game's folder. To remove the mod, delete the two files and the folder.

## Try him at once

Press **Delete**, day or night, and he comes. Press it again, and he runs at you. **Shift+Delete** sends him away.

The keys and everything in the menu are in `ElSilbon\settings.ini` too.

## Performance data

The mod sends nothing until you agree to it in the menu: **F4**, *Performance data*. Then its maker gets, in a Discord channel,
every five minutes:

- the FPS with him and without him, and how many milliseconds of a frame the mod takes
- which of his tricks ran, and where the last run crashed, if it did (the name of the module)
- the processor, the graphics card, the memory and the resolution
- the versions of the game, ViceHook and the mod, the kind of launcher, and how many other mods there are, but not which

Not your name, and nothing of your files. Discord sees your IP address, as every site you visit does; the maker does not. You can
switch it off in the same place at any time. `hunt/src/metrics.h` puts the message together and `figure/src/report.rs` sends
it. The address is only in the finished zip (`ElSilbon\report.txt`): delete that file, or build the mod yourself, and it cannot send
anything at all.

## If something is wrong

Open an issue with these files from the mods folder: `ElSilbon\log.txt`, `ViceHook.log` and, after a crash, `ViceHook-crash.txt`.

- *He is a stranger in ordinary clothes.* His own figure could not be put into the game, so somebody stands in for him.
  The log says why.
- *Your antivirus warns of it.* Microsoft looked at version 0.9.0 on 29 December 2026 and found no malware in it. Update the
  antivirus and download the mod again. If it still warns, leave it on and open an issue with the exact name it shows.
- *He stands in the ground or over it.* Change `height` in the settings.

Made for build 1.0.2.1 of the game.

## Build it

- `figure/` makes `ElSilbon.dll`, which puts his figure into the game: `cargo build --release` (Rust, 64-bit MSVC).
- `hunt/` makes `ElSilbon.asi`, the hunt itself: `cmake -B build -A x64`, then `cmake --build build --config Release`.
- `python tools/pack.py <ElSilbon.asi> <ElSilbon.dll>` puts them into a zip with the files in `package/`.
- The zips on the releases page are made this way on the maker's PC.
- `tools/sounds.py` makes all of his sounds (Python with NumPy and SciPy, and ffmpeg). `tools/figure.py` made `figure.bin` and the two pictures next to it from the
  Blender model, which is not in this repository, and `tools/costumes.py` put the hats on it.

`hunt/src/poses.h` is worked out by a script on the bones of his figure, which are the game's, so it is not in here.

`hunt/test/` is a small world with streets, houses, cars, police, a helicopter and a dog, where the finished plugin hunts a
make-believe player without the game. `python hunt/test/nights.py <folder> 5` runs five nights of each of its 52 scenes and
looks at every frame of them: every trick has its turn, he must never appear, jump or vanish in plain view, never just go, never hang in the
air, what he throws must come down again, and the player must always get everything back.

## Licence

The code is under the [MIT licence](LICENSE). The figure, the sounds and the pictures may be shared only as part of this
mod. [NOTICE.md](NOTICE.md) names the work of others in it.

Not made or endorsed by Rockstar Games or Take-Two.
