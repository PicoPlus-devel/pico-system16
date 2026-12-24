# History of changes

## v0.1

- First release: *Golden Axe*, *Aurail*, *Altered Beast*, *Wonder Boy III: Monster Lair*, *Dynamite Dux* and *SDI*, from MAME's ROM sets, with sound and voices.
- Two players, each with a controller. In *SDI* the d-pad moves the ship, and with B held it moves the aim.
- With more than one game on the SD card, a carousel at start-up shows them, with the title screen of each game. In pico-bootLoader's attract mode it runs on to the game that is about to start.
- The DIP switches can be changed in the settings menu. Saving a change restarts the game.
- Boards without PSRAM, such as the Raspberry Pi Pico 2, run the games from flash. The first time a game starts, its data is copied into the board's flash, with a progress screen, and the board restarts into the game. Later starts take a fraction of a second. The flash holds one game at a time.
- A game that needs more flash than the board has is not offered. On a Raspberry Pi Pico 2 (4 MB of flash) these are Golden Axe and Aurail. See [Boards without PSRAM](https://github.com/PicoPlus-devel/pico-system16#boards-without-psram) in the readme.
- The games also run from [pico-bootLoader](https://github.com/PicoPlus-devel/pico-bootLoader), including its attract mode.
