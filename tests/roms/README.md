# Test ROMs

| Files | Source |
|---|---|
| `01-special.gb` to `11-op_a_hl.gb` | Blargg's cpu_instrs |
| `instr_timing.gb` | Blargg's instr_timing |
| `mem_01-read_timing.gb` to `mem_03-modify_timing.gb` | Blargg's mem_timing |
| `halt_bug.gb` | Blargg's halt_bug |
| `sound_01-registers.gb` to `sound_12-wave_write_while_on.gb` | Blargg's dmg_sound |
| `dmg-acid2.gb` | dmg-acid2 by Matt Currie, MIT license in `LICENSE-dmg-acid2` |
| `ei_halt.gb` | Mine, tests EI right before HALT with an interrupt already pending |
| `dmg-acid2.pgm` | Reference image from the dmg-acid2 repo, converted to shades 0-3 |
| `halt_bug.pgm` | Screen of halt_bug showing "Passed", it only reports on screen |

Blargg's ROMs come from his gb-test-roms collection. Some files were renamed to drop spaces and commas so CTest can use them as test names.