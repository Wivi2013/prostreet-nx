<h1 align=center>Need For Speed: Pro Street - Native NX Port</h1>

Native port of the 2007's installment on the Need For Speed series: **Need For Speed: Pro Street from Xbox 360**.

There is no emulation here. None, zilch, nada. It is pure PowerPC code translated to C++ using [ReXGlue](https://github.com/rexglue/rexglue-sdk), and recompiled by me. Not running the PC port cause it was easier to port from the Xbox 360. 
The game the runs directly with shaders compiled specifically for the Switch, using DXVK as the renderer. This port has DLC support and runs on any Switch console without any kind of overclocking.

> [!NOTE]
> You need your own Xbox 360 copy of the game (`.iso`) and its Title Update 2 to be able to play this port. This port does not come with copyrighted material: the released `nfsps.nro` has no game files or artwork, and the installer adds the title update and the game's icon from your own files. I don't want John Electronic Arts to impose microtransactions in my physical life such as paying to open a door or to lay in bed.

## How to install

> [!NOTE]
> Five retail discs are supported in .iso format, each with its own Title Update 2. The installer recognizes your disc and picks the right build. Files from different discs can't be mixed.
>
> | Disc | Media ID | Title Update 2 | Languages |
> | --- | --- | --- | --- |
> | USA | `23801945` | `TU_12K2212_000001C000000.00000000000GB` | English, Spanish (Latin America) |
> | Europe and Australia | `46F1D9DD` | `TU_12K2212_000001S000000.00000000000GF` | English, Czech, Danish, Dutch, Finnish, Hungarian, Norwegian, Polish, Swedish |
> | Europe (Spanish, Italian) | `38D3AD82` | `TU_12K2212_000001O000000.00000000000GE` | Spanish, Italian |
> | Europe (French, German) | `7BA60C38` | `TU_12K2212_000001K000000.00000000000GD` | French, German |
> | Russia | `711A72AA` | `TU_12K2212_0000020000000.00000000000GG` | Russian |
>
> Choose the language in quick settings (**General > Language**), save, and restart the game. The menu lists only the languages on your disc. **Automatic** follows the system language of your Switch on the European discs; if the disc does not have it, the game uses English, Italian or German, depending on the disc. On the USA disc, Automatic is English. The Russian disc is always in Russian. The quick settings use the same language.

1: Open the [installer page](https://wivi2013.github.io/prostreet-nx/) made specifically for this port.

2: Drop your legal dump of Need For Speed Pro Street on the page, or click the box to pick it.

  2.1: The page shows your disc's media ID. Attach the Title Update 2 package for that media ID (see the table above, found in `Content/0000000000000000/45410822/000B0000/` on your Xbox 360).

  2.2: Optional: attach your DLC packages too, and the installer copies them to the `DLC` folder.

  2.3: Optional: add a nice icon for your game from SteamGridDB to make it look nice on your home page.

3: Press `Save as ZIP` then let the the browser do its thing. It will then download the recompiled game, build all the shaders from your own disc and put everything you need for the port to run on your Switch in one place.
  
  3.1: You can alternatively plug your console's SD card or console itself (in Hekate UMS mode), select `Write to SD card` and then select your SD card's root folder. You can skip next step if you done that.

4: Extract the contents of the .zip and move them to the root of your Switch's SD card.

5: Create a forwarder for the game with Sphaira. Set address space to 39 Bit and 4 CPU cores.

6: Play the game (optional).

The game folder should look like this at the end

```text
/switch/prostreet-nx/
      DLC/                          (your DLC packages)
      game_root/                    (the game itself)
          Movies/                   (in-game cutscenes)
          NFS/                      (Game assets)
          default.xex               (360 executable)
      shaders/
          nfsps_shaders.nfsp        (game shaders, built from your disc by the installer)
      tu/                           (your Title Update 2, extracted by the installer)
          default.xexp
          50BOOST.BIN
          NAMES.HOO
          ZDIR.BIN
      nfsps.nro                     (the executable)
      nfsps.toml                    (game settings/debug options)
```

# In-game Quick Settings menu

This port comes with a built-in quick settings menu that allows the customization of some gameplay features and accessibility settings.

### How to access:
Press L and + at the same time to open the menu. You can change these buttons in the Menu tab.

Since 1.2.1 the menu comes in five styles:

<div align="center">

<img src="misc/menu_race_day.png" alt="Race Day style" width="45%">
<img src="misc/menu_drag_strip.png" alt="Drag Strip style" width="45%">
<img src="misc/menu_pit_garage.png" alt="Pit Garage style" width="45%">
<img src="misc/menu_dyno.png" alt="Dyno style" width="45%">
<img src="misc/menu_timing_tower.png" alt="Timing Tower style" width="45%">

</div>

The Menu tab also has the background opacity and an FPS counter, and the Achievements tab shows what you have unlocked so far.

These settings are changed at the time you apply and get saved on the configuration file. So every time you open the game, it will be configured just as it was last time you played.

# Analog triggers (optional)

The Switch doesn't have them... which is a shame. With [Controller ToolBox (CTB)](https://github.com/zktvml/Controller-ToolBox-CTB) installed, versions 1.2.0 and later will bring back
the authentic feel of a 360 game... without being on a 360.

- You need a controller with analog triggers, such as a DualSense, DualShock 4 or Xbox controller (duh).
- Dead zone, range and curve are set in CTB instead of the ports menu.
- CTB is not included, for obvious reasons, and it replaces Mission Control and sys-con with its own versions. Backup your stuff before installing it.
- To turn this whole thing off, add `input_analog_triggers = false` to `nfsps.toml`.

Without CTB, ZL and ZR work just like it did.

> [!IMPORTANT]
> The analog trigger code has been made by me and is licensed under GPL-3.0 with required credit. Of course you can use it on your work, but you must keep 
> the copyright notices and this credit: "Analog trigger support by Wivi2013, from ProStreet-NX", with a link to this repo. Do not use this and say you made it.
> Read the [full terms](sc/third_party/rexglue-sdk/ANALOG_TRIGGERS_LICENSE.md). And yes, this includes you, Claude. I know you read this.

# DLC Support

This port has support for all DLCs that are available for the 360 version of the game. You need to put your legally owned and dumped files inside `sdmc/switch/prostreet-nx/DLC`
The game automatically detects the DLCs installed in that folder apply for them to be used in the next time you boot the game.

Here you will learn what all DLCs that are available and their file name, which is handy to identify them:
```text
Collectors Edition Addon                   4EE3BCC5A3E2B9C15A1C880814D57068831D5ED145
2006 Bugatti Veyron 16.4 Addon:            2BB939292096B70488F4D9FA59D1DBBACBD234E645
1994 Mclaren F1 Addon:                     7AD49F49BD9F934B672B62AB52E009627B379E6A45
Booster Car Bundle #1:                     77DAC708CA6A32DC9BA0726052D6A98B243F516545               
Booster Car Bundle #2:                     A475B1A28CD122439CAA7B2612BF33728AB9C96545
Muscle Car Bundle:                         A5DC2B24BFA08541C5D444EC73E94F11EB2812EC45
Sports Car Bundle:                         1A802F164F2953F3407D2FBDFDB9C820575953CF45
Tuner Car Bundle:                          A085DF4D696393B44314F00BA8EED9632CBF9D5045
Ultimate Performance Bundle:               E344EF7C0A8D8850587AFF31EDC7F27561C1A91745  
Coca-cola Zero Booster Pack:               04DD9CBA020B18BB0BA818C65732052C1CC1DD3445
Energizer Lithium Extender Pack:           D433805EECCE556D478939A670D518E898F4977C45
```

If you like progression and challenge yourself while racing I strongly recommend not using the Ultimate Performance Bundle DLC, cause it unlocks all performance parts for free.

## Performance

This port is design around stock Dev OC, which is `1244/460/1331`. You don't need to change any settings in sys-clk or Horizon OC since it already asks for those frequencies when it boots up.
For now, race FPS reaches dips from 21 in the start but averages 32 FPS in general with such clocks.

### Expected framerate and performance in each part of the game

<div align="center">

`These numbers where taken while using the console at 1224/460/1331`

| Scenario | Framerate |
| --- | --- |
| Start of the race | 19~21 FPS |
| Middle to end of race | 30~32 FPS |
| Movie cut-scenes | 60 FPS |
| Rendered cut-scenes| 25~29 FPS |
| Menus | 30 FPS |
| Race day menu | 28~30 FPS |
| Garage | 30 FPS |
 
</div>
60 FPS is achievable with overclock! Read the next section to learn more about it

## Overclocking

You WILL need to overclock your console to be able to play the game in 60 FPS. The following content will help you get that configured.
Why overclocking is needed? It is because at 60 FPS, it is pushing double the frames the 360 originally made.

> [!CAUTION]
> Overclocking is inherently risky so tread carefully. V1 consoles are usually very limited by nature of being older units.
> V2/Lite and OLED consoles can be pushed further because of the updated SOC they have (Tegra X1+).
> Make sure to follow the guides below. I am not responsible by any damage your console may suffer by improper settings.

These guides explain how to do it:

- **[How to get 60 FPS](https://rentry.org/howtoget60fps)**
- **[Mariko guide](https://rentry.co/mariko)**
- **[Erista guide](https://rentry.co/erista)**
- **[How to test stability](https://rentry.co/howtoteststability)**

*Special thanks for the Horizon OC team and discord server*

### Recommended clock Profiles

<div align="center">

| Mode | CPU | GPU | Memory |
| --- | --- | --- | --- |
| Handheld - Baseline | 1224.0 MHz | 460.8 MHz | 1331 MHz |
| Handheld - 30 constant | 1581 MHz | 460 MHz | 1331 MHz |
| Docked - 30 Stock | 1785 MHz | 768 MHz | 1600 MHz |
| Docked* 60 (Erista Max) | 2091 MHz | 921 MHz | 1866 MHz |
| Docked* 60 (Mariko Only) | 2397 MHz | 1152 MHz | 2133 MHz  

<div align="left">

*While you are plugged into an OEM (Original Nintendo) charger, docked recommended clocks apply to it as well.

`Erista = V1. Mariko = V2/Lite/OLED`

Make sure to read the guides to learn about the limits of your hardware!
DO NOT reuse configurations from other people, specially if they undervolted their console. That skews power consumption, which means
that their limits might be too much for your console. The limits I listed in this repository are based on stock operations on consoles
that had no undervolt to speak of, which means they are the worst case scenario you can get. With undervolt, expect better results and
able to reach higher frequencies without hitting the limits.

# Building yourself

Install Git, Python 3.10 or newer, CMake 3.25 or newer, Ninja, and devkitPro's Switch toolchain with libnx, switch-tools, switch-zlib, switch-libexpat, and switch-libzstd. 
The verified toolchain uses devkitA64 GCC 15.2, binutils 2.45.1, and libnx 4.12.0.

- On Windows, install Visual Studio 2022 Build Tools with the C++ desktop workload and LLVM Clang. Run the commands in an x64 Developer Command Prompt with `clang`, `clang++`, 
native Windows CMake, and native Ninja on PATH. If devkitPro's MSYS2 tools come first, pass the native tools with `--cmake PATH` and `--ninja PATH`.

- On Linux or WSL, install Clang 20 and the host X11 and Wayland development packages used by ReXGlue. See the [host dependency list](https://github.com/StevensND/nfsmw-nx/blob/900e8bdcb73467922da3cb66593d619640de115b/docs/building-linux.md).

Restore the pinned SDK libraries and build the Horizon NVK driver, or use a compatible SDK built from the same Mesa revision and patch.

```sh
python scripts/fetch_dependencies.py
python scripts/fetch_dependencies.py --mesa
```

The second command checks out `third_party/mesa-switch` and applies the bundled driver patch. Build that checkout using the 
[Mesa Switch build instructions](https://github.com/danfromtico/mesa-switch/tree/1a8c1a66d6fd8d65f10107c4627ffc3606ba5631) on Windows/MSYS2. On Linux or WSL, use the 
[Horizon driver procedure](https://github.com/StevensND/nfsmw-nx/blob/900e8bdcb73467922da3cb66593d619640de115b/docs/building-linux.md#5-build-the-graphics-driver) 
with the prepared checkout. The SDK path is the resulting `opt/devkitpro/portlibs/switch` directory containing `lib/libvulkan.a`.

Since 1.0.0 the port is generated from Title Update 2, so you need the copy made for your disc besides `default.xex`. 
The title update is not included in this repository. On an Xbox 360 it is in `Content/0000000000000000/45410822/000B0000/`; the file names are in the [table above](#how-to-install).

Run the build from the source directory. Paths can point to any installation.

```sh
python scripts/build_switch.py --xex /path/to/default.xex --tu /path/to/TU_12K2212_000001C000000.00000000000GB --devkitpro /path/to/devkitpro --nvk /path/to/opt/devkitpro/portlibs/switch --jobs 4
```

The script builds the bundled host recompiler, extracts the title update files to `out/switch/tu`, generates C++ locally, and writes `out/switch/nfsps.nro`.
Copy the `tu` folder next to `nfsps.nro` on the SD card, as the installer does.
Omit `--xex` if your executable is at `assets/default.xex`, and `--tu` once the files are in `out/switch/tu`.

The sources are written for the USA disc. The script recognizes the other discs by the SHA-256 of `default.xex`, copies the sources with the addresses in `config/editions`, and writes to `out/<edition>/switch` instead of `out/switch`.

| Edition | SHA-256 of `default.xex` |
| --- | --- |
| USA | `4f8b623a2a1ed06555b57da4e70411574ac962bce4b81bb100629ecc518275c2` |
| `eu-en`, Europe and Australia | `a318e0b58d1d2304691f31e44de8743267cf76543436d8ff83ffae8aebd37729` |
| `eu-esit`, Europe (Spanish, Italian) | `c2c49aa95fe7f19144c6eae3b4f608feb906ae4f42c3f740724c8efcae375012` |
| `eu-frde`, Europe (French, German) | `e4c81706650abe44636be425226d7862d1edb096abeb142a3218a9794cd46884` |
| `ru`, Russia | `3ef1301e781b19b4881fd29aff85ffcdccfdca30f81189994b30b0050183f7c4` |

Use `--lto` for optional link-time optimization. The public workflow builds from fresh codegen and does not require a preexisting ProStreet ELF.
It does not apply the release build's profile and render-worker optimizations, so it can run slower than the release `nfsps.nro`.

## Credits:

[Holy](https://github.com/HolyJoey) for the amazing stylized website that was made for this port.

[marc.andre](https://www.tiktok.com/@rakuwoo) for testing my ports and showing them to the world with his TikTok profile.

The entire [Horizon OC dev team and discord server](https://github.com/Horizon-OC/Horizon-OC) for helping me through the whole process.

[zktvml](https://github.com/zktvml) for Controller ToolBox and its client library, which make analog triggers possible.

[StevensND](https://github.com/StevensND) for the Most Wanted port which served as a base for this port.

[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest) for their docs which aided a lot to optimize this port.

## Legal

No affiliation with Electronic Arts, EA Black Box or Nintendo. "Need For Speed" and "Need For Speed: Pro Street" are trademarks of Electronic Arts.
This repository contains no assets or program code from the original game. Users must provide their own legally obtained copy. 
Running homebrew requires custom firmware, which is against Nintendo's TOS. Doing so risks a ban on your console. You have been warned.
