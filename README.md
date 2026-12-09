<div align=center>

<img src="misc/NFSPS.png" alt="Need For Street: Pro Street" width="70%">

</div>
<h1 align=center>Need For Speed: Pro Street - Native NX Port</h1>

Native port of the 2007's installment on the Need For Speed series: **Need For Speed: Pro Street from Xbox 360**.

There is no emulation here. None, zilch, nada. It is pure PowerPC code translated to C++ using [ReXGlue](https://github.com/rexglue/rexglue-sdk), and recompiled by me. Not running the PC port cause it was easier to port from the Xbox 360. 
The game the runs directly with shaders compiled specifically for the Switch, using DXVK as the renderer.

> [!NOTE]
> You need your own Xbox 360 copy of the game (`.iso`) to be able to play this port. This port does not come with copyrighted material. I don't want John Electronic Arts to force microtransations in my life.

## How to install

> [!NOTE]
> The only version supported is the Need For Speed Pro Street USA and EUR in .iso format.

1: Open the [installer page](https://wivi2013.github.io/prostreet-nx/) made specifically for this port.

2: Press `Browse` and navigate to where your legal dump of Need For Speed Pro Street is located.

3: Press `Save as ZIP` then let the the browser do its thing. It will then download the recompiled game with everything you need for the port to run on your Switch.
  
  3.1: You can alternatively plug your console's SD card or console itself (in Hekate UMS mode), select `Write to SD` and then select your SD card's root folder. You can step next step if you done that.

4: Extract the contents of the .zip and move them to the root of your Switch's SD card.

```text
/switch/nfsps-ns/
  game_root/                    (the game itself)
      Movies/                   (in-game cutscenes)
      NFS/                      (Game assets)
      default.xex               (360 executable)
  shaders/
      nfsps_shaders.nfsp        (pre-decompiled shading data)
  nfsps.nro                     (the executable)
  nfsps.toml                    (game settings/debug options)
```

## Performance

This port is design around stock Dev OC, which is `1244/460/1331`. You don't need to change any settings in sys-clk or Horizon OC since it already asks for those frequencies when it boots up.
For now, race FPS reaches dips from 23 in the start but averages 29 FPS in general with such clocks.

## Overclocking

You WILL need to overclock your console to be able to play the game on a dock. The following content will help you get that configured.
Why overclocking is needed? that's because docked resolution is 1080p, assuming you are using a TV that is not from the cretaceous period.
1080p renders around 4 times as many pixels compared to 720p. I wouldn't call that using it while docked is stupid cause not everyone has an old 360 around.

</div>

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

<div align="center">

| Mode | CPU | GPU | Memory |
| --- | --- | --- | --- |
| Handheld | 1224 MHz | 460 MHz | 1331 MHz |
| Handheld (Mariko Only*) | 1581 MHz | 460 MHz | 1600 MHz |
| Docked** (Safe for all) | 1785 MHz | 768 MHz | 1600 MHz |
| Docked** (Mariko Only) | 1921 MHz | 921 MHz | 2133 MHz |

<div align="left">

`Erista = V1. Mariko = V2/Lite/OLED`

*Erista can work with these settings but you need to properly undervolt the console.

## Progress

Here you will learn about the relative progress of the game.
<div align="center">

| Component | Status | Note |
| --- | --- | --- |
| Renderer | Complete | Completed in v0.0.8 |
| Audio | Complete | Completed in v0.9.2 | 
| Controls | Complete | Completed in v0.0.9 |
| Graphics | Complete | Completed in v0.9.1 |
| Gameplay | 65% | Needs more tests |
| Performance | 95% | CPU time needs cutting |
| Extras | 0% | FSR and keybind configurator |

<div align="left">

## Credits:
The entire [Horizon OC dev team and discord server](https://github.com/Horizon-OC/Horizon-OC) for helping me through the whole process.

[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest) for his amazing ports which I was able to learn a lot from to optimize ports.

[StevensND](https://github.com/StevensND) for his amazing Most Wanted port, which served as the first base and inspired me to continue this project.

## Legal

No affiliation with Electronic Arts, EA Black Box or Nintendo. "Need For Speed" and "Need For Speed: Pro Street" are trademarks of Electronic Arts.
This repository contains no assets or program code from the original game. Users must provide their own legally obtained copy. 
Running homebrew requires custom firmware, which is against Nintendo's TOS. Doing so risks a ban on your console. You have been warned.

Source code will be released when I get the time to get everything sorted. You don't wanna see how much of a mess this thing is right now.
