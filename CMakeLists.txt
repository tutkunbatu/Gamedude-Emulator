cmake_minimum_required(VERSION 3.16)
project(GamedudeEmulator VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(GAMEDUDE_BUILD_FRONTEND "Build the SDL frontend (off = core, headless runner and tests only)" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Lets the compiler inline the per-cycle tick calls across files
include(CheckIPOSupported)
check_ipo_supported(RESULT HAS_LTO OUTPUT LTO_ERROR)
if(HAS_LTO)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endif()

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra)
endif()

# Put the MinGW C++ runtime inside the exe. Otherwise Windows can pick up some
# other program's libstdc++-6.dll from PATH and the emulator crashes on start.
if(MINGW)
    add_link_options(-static-libgcc -static-libstdc++
                     -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic)
endif()

# Emulator core, doesn't depend on SDL so it can run headless
add_library(gamedude_core STATIC
    src/gamedude.cpp
    src/fileutil.cpp
    src/cpu/cpu.cpp
    src/memory/mmu.cpp
    src/ppu/ppu.cpp
    src/apu/apu.cpp
    src/timer/timer.cpp
    src/joypad/joypad.cpp
    src/cartridge/cartridge.cpp
)
target_include_directories(gamedude_core PUBLIC src)

# SDL frontend
if(GAMEDUDE_BUILD_FRONTEND)
    find_package(SDL2 REQUIRED)

    add_executable(gamedude
        src/main.cpp
        src/ui/skin.cpp
        src/audio/audio_output.cpp
    )
    target_include_directories(gamedude PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(gamedude PRIVATE gamedude_core ${SDL2_LIBRARIES})

    add_custom_command(TARGET gamedude POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:gamedude>/assets)

    # On Windows put SDL2.dll next to the exe so it runs straight from the build folder
    if(WIN32)
        find_file(SDL2_DLL SDL2.dll HINTS ${SDL2_DIR}/../../../bin ${SDL2_DIR}/../bin NO_DEFAULT_PATH)
        if(SDL2_DLL)
            add_custom_command(TARGET gamedude POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SDL2_DLL} $<TARGET_FILE_DIR:gamedude>)
        else()
            message(STATUS "SDL2.dll not found, copy it next to gamedude.exe yourself")
        endif()
    endif()
endif()

# Headless runner for tests and benchmarks
add_executable(gamedude_headless tools/headless.cpp)
target_link_libraries(gamedude_headless PRIVATE gamedude_core)

# Test ROMs, run with ctest. Tests that don't pass yet are still registered but
# labeled known_failing, run "ctest -LE known_failing" to leave them out.
enable_testing()
set(ROMS ${CMAKE_SOURCE_DIR}/tests/roms)
set(MOONEYE ${CMAKE_SOURCE_DIR}/tests/mooneye)

function(add_rom_test name)
    add_test(NAME ${name} COMMAND gamedude_headless ${ARGN})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

# Blargg
foreach(name 01-special 02-interrupts 03-op_sp_hl 04-op_r_imm 05-op_rp 06-ld_r_r
             07-jr_jp_call_ret_rst 08-misc_instrs 09-op_r_r 10-bit_ops 11-op_a_hl)
    add_rom_test(cpu_${name} test ${ROMS}/${name}.gb)
endforeach()

foreach(name instr_timing mem_01-read_timing mem_02-write_timing mem_03-modify_timing ei_halt)
    add_rom_test(${name} test ${ROMS}/${name}.gb)
endforeach()

foreach(name 01-registers 02-len_ctr 03-trigger 04-sweep 05-sweep_details 06-overflow_on_trigger
             07-len_sweep_period_sync 08-len_ctr_during_power 09-wave_read_while_on
             10-wave_trigger_while_on 11-regs_after_power 12-wave_write_while_on)
    add_rom_test(sound_${name} test ${ROMS}/sound_${name}.gb)
endforeach()

# Wave RAM access while channel 3 is playing isn't emulated
set_tests_properties(sound_09-wave_read_while_on sound_10-wave_trigger_while_on sound_12-wave_write_while_on
    PROPERTIES LABELS known_failing)

# These only show their result on screen
add_rom_test(dmg-acid2 compare ${ROMS}/dmg-acid2.gb 60 ${ROMS}/dmg-acid2.pgm)
add_rom_test(halt_bug compare ${ROMS}/halt_bug.gb 600 ${ROMS}/halt_bug.pgm)

# Save state round trip, the second ROM runs OAM DMA so its state gets saved too
add_rom_test(save_state state ${ROMS}/02-interrupts.gb)
add_rom_test(save_state_dma state ${MOONEYE}/acceptance/oam_dma/basic.gb)

# Mooneye, DMG versions only
file(GLOB_RECURSE MOONEYE_ROMS RELATIVE ${MOONEYE} ${MOONEYE}/*.gb)
foreach(rom ${MOONEYE_ROMS})
    string(REGEX REPLACE "\\.gb$" "" name ${rom})
    string(REPLACE "/" "_" name ${name})
    add_rom_test(mooneye_${name} test ${MOONEYE}/${rom} 20)
endforeach()

# Need a pixel accurate PPU (variable mode 3 length), or other things not done yet
set_tests_properties(
    mooneye_acceptance_ppu_hblank_ly_scx_timing-GS
    mooneye_acceptance_ppu_intr_2_mode0_timing
    mooneye_acceptance_ppu_intr_2_mode0_timing_sprites
    mooneye_acceptance_ppu_intr_2_mode3_timing
    mooneye_acceptance_ppu_intr_2_oam_ok_timing
    mooneye_acceptance_ppu_lcdon_timing-GS
    mooneye_acceptance_ppu_lcdon_write_timing-GS
    mooneye_acceptance_ppu_stat_lyc_onoff
    mooneye_acceptance_ppu_vblank_stat_intr-GS
    mooneye_acceptance_timer_rapid_toggle
    mooneye_emulator-only_mbc1_multicart_rom_8Mb
    PROPERTIES LABELS known_failing)