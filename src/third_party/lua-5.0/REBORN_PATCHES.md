# Local changes to Lua 5.0 (Tecgraf/PUC-Rio, MIT license — see lua.h)

Source: https://github.com/lua/lua tag `v5.0`. Removed: ltests.c/h, .git.

1. `lundump.c`: chunks may declare a 4-byte `size_t` even on 64-bit builds.
   Gangland's compiled scripts (`.luac`) come from a 32-bit Lua 5.0 build; without
   this patch a 64-bit engine rejects them with "virtual machine mismatch in size_t".
2. Removed obsolete linit.c (dev-tree leftover, not part of Lua 5.0).
3. llimits.h: Instruction is 'unsigned int' (32 bit) so 64-bit builds load the original 32-bit bytecode.
