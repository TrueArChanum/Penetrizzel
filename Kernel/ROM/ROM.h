
// ROM.h

/*
 * Part of Penetrizzel
 * Copyright (c) 2026 ArChanum
 */

#ifndef ROM_H
#define ROM_H

#include "emulator/clownmdemu-core/source/clownmdemu.h"

//BEGIN HACK to silence Clang; gives the editor a valid default, while the build's -DROM_FILE_SIZE_BYTES uses the correct ROM size instead.
#ifndef ROM_FILE_SIZE_BYTES
#define ROM_FILE_SIZE_BYTES (2u * 1024u * 1024u)
#endif
//END HACK

#define ROM_FILE_SIZE ROM_FILE_SIZE_BYTES

extern const cc_u16l *ROM_BASE_PTR;

#endif


/*
TODO BUG
Shining Force Alternate (a 6 MiB ROM HACK) (SFA) seems to have trouble to safe any GameState beyond the first
(first slots works; second slot seems to safe too; but the safegame is corrupted; game hangs up when i try to load it;
and it shows not the Hero-Name and it shows Chapter 0; instead of the correct Chapter 1 in its ingame-description)

This BUG does NOT occure with the original Shining Force 1. (2 MiB ROM) I can safe up to 3x savegames without problem.

BUG TEST description; seems to happen only with Shining Force Alternate (6 MiB ROM HACK of Shining Force 1).

When i try to "save" a GameState via SRAM in Penetrizzel (clownmdemu, loaded 6 MiB SFA)


Save Slot 1 -> Ch. 1 "Hero1" //Ch. = for Chapter; Hero name
Save Slot 2 -> empty
Save Slot 3 -> empty


Save Slot 1 -> Ch. 1 "Hero1"
Save Slot 2 -> Ch. 0,  " " // instead of Ch. 1; and the Hero name is missing. Should be Hero2   //BUG!
Save Slot 3 -> empty



When i "try" to use/access the "bugged/corrupted" Slot 2; the game freezes/hangs.
Program Counter: 00000E7C or 00000E76 (alternating fast; endless loop?); SR: 2700


Funny: As soon as i "leave the corrupted Slot 2" be; and start a thrid game, and safe this i get this:

Save Slot 1 -> Ch. 1 "Maxine" //Ch. = for Chapter; Hero name
Save Slot 2 -> Ch. 1, "Hero3"
Save Slot 3 -> Ch. 1, "Hero3"

both "Hero3" slots work fine! But the "corrupted Slot" is gone (and with it the entire Hero2 -> DEAD)


NOTE: just CONFIRMED;
this BUG also happens when i TEST Shining Force Alternate on the "real" clownMDemu Frontend inside the browser (https://sonicresearch.org/clownacy/clownmdemu.html).
So it is either the Emulator (less likly imho) or the 6 MiB ROM HACK ?
...incorrect game data or execution affecting a particular save operation?



NOTE:
"
The Shining Force modding community has a resource titled Save game restoration for SF1Edit 6MB expanded ROM .
Its description says that expanding Shining Force to 6 MiB with SF1Edit can prevent saving, apparently because many emulators do not implement both the official Save RAM and ROM mappers simultaneously.
It provides an Extended SSF mapper patch for that particular problem.
source: Shining Force Mods
"
*/
