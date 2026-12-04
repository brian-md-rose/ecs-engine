# Tangle Run

An original maze-chase game: eat every pellet, dodge four enemies with their own personalities, grab power pellets to turn the tables. Names, characters, mazes, art and sound are all original. It is a thin layer over the engine.

Run it: `build/msvc/game/<Config>/game.exe`.

## Controls

| Keyboard | Gamepad | Action |
|---|---|---|
| Arrows / WASD | D-pad or left stick | Move, menu, change option |
| Enter / Space | South button | Choose, confirm |
| P / Esc | Start or Back | Pause, go back |
| F1 | | Stress test (editor overlay in `tangle_run_editor --overlay`) |
| F3 | | Debug panel |
| F9 | | Screenshot ([docs](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/screenshots.md)) |

The mouse works in every menu.

## How it is built

- Mazes and menus are scene files in `game/assets/scenes/`, editable in the editor; walls draw as one `TileLayer`.
- Screens are engine states: Title, Help, Options, NameEntry, Playing, LevelTransition, GameOver ([screens](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/screens.md)).
- Enemies steer toward a target tile each their own way and cycle patrol, chase, frightened, returning ([enemies](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/enemies.md)); eaten enemies follow the shortest path home.
- Difficulty comes from `game/assets/levels.txt`, no rebuild needed ([difficulty](https://github.com/brian-md-rose/ecs-engine/blob/main/docs/difficulty.md)).
- Options (sound, music, volume, lives, display) save with the high score. Screens fade between each other.
- Gameplay logic is SDL-free and covered by `game_tests`.
