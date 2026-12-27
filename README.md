<img width="1024" height="600" alt="calorieeditor" src="https://github.com/user-attachments/assets/6ecfac46-efd4-4eac-bdc3-2ff6eb7f92a0" />

# CaloriesEditor

A [VISE](https://github.com/letilav0/VISE) plugin.

It sets the calories of the character you are playing to the lowest or the highest value, so that the game itself takes off or adds weight when the character sleeps.

## Install

Needs VISE 0.5.0 or newer, with VISE Menu.

1. Back up your saves: the calories are part of the save. Close the game.
2. Extract `CaloriesEditor.zip` into the VISE folder, so that `CaloriesEditor.asi` ends up in `plugins/`.

To uninstall, delete `CaloriesEditor.asi`.

## Use

Open **VISE Menu > Extensions & Custom Menus > CaloriesEditor**.

| Row | What it does |
| :--- | :--- |
| **Status** | Character, current calories and weight level (1 to 4) |
| **Set Low Calories** | Lose weight |
| **Set High Calories** | Gain weight |
| **Last Change** | Result of the last change |

1. Eat or work out that day, so that the game counts the day.
2. Set the calories just before going to sleep.
3. Sleep. The weight should move one level a night; repeat until it is where you want it.

Nothing is changed when the character is already at the lowest or highest weight, or while the story or a mission locks it.

## Build

On Linux, or WSL on Windows, with MinGW-w64 and a copy of the VISE source:

```bash
sudo apt install g++-mingw-w64-x86-64 zip wine64
git clone https://github.com/letilav0/VISE ../VISE
./build.sh ../VISE       # build/CaloriesEditor.zip
tests/run.sh ../VISE     # optional: runs the plugin against a fake game under Wine
```

## How it works

| File | What it does |
| :--- | :--- |
| `src/plugin.cpp` | Game memory access, the VISE Menu page and the messages |
| `src/calories.hpp` | Reads and changes the calories |
| `src/training_levels.hpp` | Finds the fitness record in the game's script memory, from VISE Menu |
| `src/ped_attributes.hpp` | Attribute numbers used by the file above, from VISE Menu |
| `src/menu_ext.hpp` | VISE Menu extension table, from the VISE SDK |
| `tests/` | A fake game and menu for the tests |

The game keeps a fitness record for each character. The plugin finds it again for every change, checks it, and writes only these fields:

| Offset | Field | Change |
| :--- | :--- | :--- |
| `+0x10` | Calorie balance, -50 to 125 | Set to -50 or 125 |
| `+0x0C` | Weight change pending for the night | Cleared if it goes the other way |

When the day ends, a balance below about -5 takes one weight level off, and one of about 76 or more adds one. The plugin hooks no game functions, does nothing on another game version, and reads the record only while the menu is open or a change is waiting.

## Troubleshooting

Look for the lines with `CaloriesEditor` in `vise.log`.

## Credits and license

MIT, see [LICENSE](LICENSE). The record search and the menu table come from [VISE](https://github.com/letilav0/VISE), and the record layout from [Kerosene](https://github.com/ACDevkit/Kerosene), both MIT: see [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt), which must stay with the code. The calorie thresholds were documented by [Heavy Weight](https://github.com/sweetbellly/heavy-weight-kerosene); none of its code is used.

portwatch-verify-ygxegh1rmbh0
