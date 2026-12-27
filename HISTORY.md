# History of changes

## v0.2

- **Adafruit Fruit Jam Touch Deck.** The games now run on an Adafruit Fruit Jam with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) display instead of a monitor, with sound from the speaker or the headphone jack of the Fruit Jam. See [Fruit Jam Touch Deck](https://github.com/PicoPlus-devel/pico-system16#fruit-jam-touch-deck) in the readme.
- **Altered Beast.** Lines flickered across the picture, which also stuttered, when the boss of the first round disappeared in smoke. This is fixed.
- **USB controllers.** A USB controller that briefly stopped responding stayed unresponsive until it was plugged in again. It now recovers by itself.
- **Button layout.** A NES controller now uses B for button 1 and A for button 2. Controllers with four face buttons follow the new *Button Layout* setting, as in pico-infonesPlus. NES, the default, uses the bottom button for button 1 and the right one for button 2. SNES uses Y for button 1, B for button 2 and A for button 3 (Golden Axe: attack, jump and magic). Altered Beast jumps with the same button as the other games. Rapid fire follows button 1 and is now called *Rapid Fire on B*.
- **Game list.** Holding UP or DOWN for 1.5 seconds scrolls fast through the games until the button is released; LEFT and RIGHT do the same three games at a time. The game played last no longer starts by itself after ten seconds: the list waits until you choose a game.
- **Volume.** *Fruit Jam Volume Control* in the settings menu is now called *Volume* and also sets the level of the Feather RP2350 with the TLV320DAC3100 and the audio jack of the Olimex RP2040-PICO-PC. A short tune plays while it is selected, so you can hear the level.

## v0.1

- First release: *Golden Axe*, *Aurail*, *Altered Beast*, *Wonder Boy III: Monster Lair*, *Dynamite Dux* and *SDI*, from MAME's ROM sets, with sound and voices.
- Two players, each with a controller. In *SDI* the d-pad moves the ship, and with B held it moves the aim.
- With more than one game on the SD card, a carousel at start-up shows them, with the title screen of each game. In pico-bootLoader's attract mode it runs on to the game that is about to start.
- The DIP switches can be changed in the settings menu. Saving a change restarts the game.
- Boards without PSRAM, such as the Raspberry Pi Pico 2, run the games from flash. The first time a game starts, its data is copied into the board's flash, with a progress screen, and the board restarts into the game. Later starts take a fraction of a second. The flash holds one game at a time.
- A game that needs more flash than the board has is not offered. On a Raspberry Pi Pico 2 (4 MB of flash) these are Golden Axe and Aurail. See [Boards without PSRAM](https://github.com/PicoPlus-devel/pico-system16#boards-without-psram) in the readme.
- The games also run from [pico-bootLoader](https://github.com/PicoPlus-devel/pico-bootLoader), including its attract mode.
