# pico-system16

**v0.2.1** adds support for the PicoPocket and PicoPocket Royale handhelds.

An emulator of six arcade games of Sega's System 16B board, Golden Axe, Aurail, Altered Beast, Wonder Boy III: Monster Lair, Dynamite Dux and SDI (Sega, 1987-1990), for RP2350 boards with HDMI output. Besides HDMI, LCD screens are supported, starting with the Fruit Jam Touch Deck and the PicoPocket handhelds.

# General Info

[Binaries for each configuration are at the end of this page](#downloads___).

[See the readme for the supported boards, the game data and the controls](https://github.com/PicoPlus-devel/pico-system16#readme)

> [!IMPORTANT]
> An **RP2350** board with HSTX video output or an LCD is required: the Adafruit Fruit Jam, a Pimoroni Pico Plus 2 or Raspberry Pi Pico 2, the Murmulator M2, the Adafruit Feather RP2350 with HSTX port, the Olimex RP2040-PICO-PC with a Pico Plus 2 or Pico 2, the Pico Computer 3, the PCB for the Waveshare RP2350-PiZero or the PicoPocket handhelds with a Pico 2. PSRAM is optional: without it, the games run from the board's flash. The original RP2040 (Pico 1) is not supported.

# Changelog

## v0.2.1

- **PicoPocket and PicoPocket Royale.** SDI, Wonder Boy III, Dynamite Dux and Altered Beast now run on these handhelds with a Raspberry Pi Pico 2, with their own display, buttons and speaker, standalone or started from pico-bootLoader. A game is copied into the handheld's flash the first time it starts. Golden Axe and Aurail need 8 MB of flash, more than the 4 MB of the Raspberry Pi Pico 2, so they are offered only on a handheld whose board has more. As on a NES controller, the magic of Golden Axe and the kick of Altered Beast are not available. See [PicoPocket and PicoPocket Royale](https://github.com/PicoPlus-devel/pico-system16#picopocket-and-picopocket-royale) in the readme.

## v0.2

- **Adafruit Fruit Jam Touch Deck.** The games now run on an Adafruit Fruit Jam with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) display instead of a monitor, with sound from the speaker or the headphone jack of the Fruit Jam. See [Fruit Jam Touch Deck](https://github.com/PicoPlus-devel/pico-system16#fruit-jam-touch-deck) in the readme.
- **Altered Beast.** Lines flickered across the picture, which also stuttered, when the boss of the first round disappeared in smoke. This is fixed.
- **USB controllers.** A USB controller that briefly stopped responding stayed unresponsive until it was plugged in again. It now recovers by itself.
- **Button layout.** A NES controller now uses B for button 1 and A for button 2. Controllers with four face buttons follow the new *Button Layout* setting, as in pico-infonesPlus. NES, the default, uses the bottom button for button 1 and the right one for button 2. SNES uses Y for button 1, B for button 2 and A for button 3 (Golden Axe: attack, jump and magic). Altered Beast jumps with the same button as the other games. Rapid fire follows button 1 and is now called *Rapid Fire on B*.
- **Game list.** Holding UP or DOWN for 1.5 seconds scrolls fast through the games until the button is released; LEFT and RIGHT do the same three games at a time. The game played last no longer starts by itself after ten seconds: the list waits until you choose a game.
- **Volume.** *Fruit Jam Volume Control* in the settings menu is now called *Volume* and also sets the level of the Feather RP2350 with the TLV320DAC3100 and the audio jack of the Olimex RP2040-PICO-PC. A short tune plays while it is selected, so you can hear the level.

## previous changes

See [HISTORY.md](https://github.com/PicoPlus-devel/pico-system16/blob/main/HISTORY.md)

<a name="downloads___"></a>
## Downloads by configuration

The ROM set installer for Windows: [updateAll.exe](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/updateAll.exe)

Binaries for each configuration are listed below. Only RP2350-based boards with HSTX video output or an LCD are supported.

Wiring and assembly are the same as for the NES emulator; see the [pico-infonesPlus documentation](https://github.com/PicoPlus-devel/pico-infonesPlus#setup) for the RP2350 boards listed below.

### Standalone boards

| Board | Binary |
|:--|:--|
| Adafruit Fruit Jam | [picoSystem16_AdafruitFruitJam_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_AdafruitFruitJam_arm_piousb.uf2) |
| Adafruit Fruit Jam with the Fruit Jam Touch Deck | [picoSystem16_AdafruitFruitJamTouchDeck_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_AdafruitFruitJamTouchDeck_arm_piousb.uf2) |
| PicoPocket and PicoPocket Royale with a Pico 2 | [picoSystem16_PicoPocket_arm.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_PicoPocket_arm.uf2) |
| Adafruit Feather RP2350 with TLV320DAC3100 | [picoSystem16_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2) |

### Breadboard

| Board | Binary |
|:--|:--|
| Pimoroni Pico Plus 2 or Raspberry Pi Pico 2 | [picoSystem16_AdafruitDVISD_pico2_arm.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_AdafruitDVISD_pico2_arm.uf2) |

### PicoNES PCB (PCB required)

| Board | Binary |
|:--|:--|
| Pimoroni Pico Plus 2 or Raspberry Pi Pico 2 | [picoSystem16_AdafruitDVISD_pico2_arm.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_AdafruitDVISD_pico2_arm.uf2) |

PCB: [pico_nesPCB_v2.6.zip](https://github.com/PicoPlus-devel/pico-infonesPlus/releases/latest/download/pico_nesPCB_v2.6.zip). [Readme](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-raspberry-pi-pico-or-pico-2-and-pimoroni-pico-plus-2)

3D-printed case: [thingiverse.com/thing:6689537](https://www.thingiverse.com/thing:6689537). When the board is fitted on male headers, use the latest top cover; the older covers assume a Pico soldered flat and leave no room for the USB cable.

### Murmulator M2

| Board | Binary |
|:--|:--|
| Murmulator M2 | [picoSystem16_MurmulatorM2_arm.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_MurmulatorM2_arm.uf2) |

### Olimex RP2040-PICO-PC

| Board | Binary |
|:--|:--|
| Olimex RP2040-PICO-PC with a Pimoroni Pico Plus 2 or Raspberry Pi Pico 2 | [picoSystem16_OlimexPicoPC_arm.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_OlimexPicoPC_arm.uf2) |

### Pico Computer 3

For more info about the Pico Computer 3 see https://github.com/UKTailwind/Pico-Computer-3

| Board | Binary |
|:--|:--|
| Pico Computer 3 (PC3) | [picoSystem16_PicoComputer3_arm.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_PicoComputer3_arm.uf2) |

### PCB Waveshare RP2350-PiZero

For more info about this PCB, designed by Liu Szuping, see [PCB with Waveshare RP2350-PiZero](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-waveshare-rp2350-pizero). The PCB design is not yet available.

| Board | Binary |
|:--|:--|
| Waveshare RP2350-PiZero (*) | [picoSystem16_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-system16/releases/latest/download/picoSystem16_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2) |

This binary is only for the RP2350-PiZero on this PCB.

(*) If you fitted this board with PSRAM and it has a non-Winbond flash chip, apply the [flash_config fix](https://github.com/PicoPlus-devel/pico-infonesPlus#psram-with-a-non-winbond-flash-chip) before flashing the emulator.
