#ifndef TAGPU_PEEK_H
#define TAGPU_PEEK_H

/* tagpu_peek — read game memory on demand, from inside the process.

   The cheapest way to answer "did that command-line switch write the global I
   think it writes?": name the address, launch with and without the switch, read
   the value. No debugger, no guessing, and the answer is a line in tagpu.log.

   OFF BY DEFAULT and one-shot: nothing happens until `tagpu_peek.trigger` shows
   up next to the exe. It is read, evaluated and deleted, so a peek is a
   measurement rather than a running cost. Probed at every visit of the trigger
   family in a test launch (tagpu_regstore_active), every 15th otherwise.

   Trigger file: one spec per line, blank lines and `#` comments ignored.

       <spec> := ['*'] <hex> ('+' <hex>)* [':' <size>] | '@flips' | '@shown'
   `@flips` is the engine's flip count (tagpu_gui_flips), `@shown` the newest
   flip known to be on the window (tagpu_shown.h); a harness reads the first
   with what it set and waits for the second to pass it before a picture.
       <size> := 1 | 2 | 4        (unsigned, logged decimal + hex; default 4)
               | s<N>             (N bytes as text, N <= 256)
               | x<N>             (N bytes as hex, N <= 256)
   N is read as HEXADECIMAL, like the address: `x20` is 32 bytes, `x100` the most, and a
   larger N is cut to 256 bytes.

   A leading `*` dereferences the first term as a dword before the offsets are
   added, which is how every TAdynmemStruct field is reached:

       *0x511DE8+0x2C74:2     the battleroom rule word
       0x511DE0               the -f flag
       *0x511DE8+0x37F31      the -t timeout

   Every read is VirtualQuery-guarded; an unmapped address logs `<unreadable>`
   rather than taking the game down. */

void tagpu_peek_frame(unsigned int frame_counter);

#endif
