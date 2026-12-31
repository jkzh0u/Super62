##
## OpenRTX - Modular Open Source Radio Firmware
##
project('OpenRTX', ['c', 'cpp'],
  version : '0.4.5',
  default_options : ['warning_level=3', 'b_staticpic=false'])

##
## Optional defines, common to all souces (e.g. to enable debugging)
##

openrtx_def = {}

##
## UI font configuration, only one uncommented at a time
##

openrtx_def += {'FONT_UBUNTU_REGULAR': ''}
# openrtx_def += {'FONT_FREE_SANS': ''}

##
## Firmware configuration parameters
##

#openrtx_def += {}


##
## ----------------- Platform-independent source files -------------------------
##

##
## OpenRTX core sources
##

openrtx_src = ['openrtx/src/core/state.c',
               'openrtx/src/core/threads.c',
               'openrtx/src/core/scan_skip.c',
               'openrtx/src/core/battery.c',
               'openrtx/src/core/graphics.c',
               'openrtx/src/core/input.c',
               'openrtx/src/core/utils.c',
               'openrtx/src/core/roger_beep.c',
               'openrtx/src/core/queue.c',
               'openrtx/src/core/chan.c',
               'openrtx/src/core/gps.c',
               'openrtx/src/core/dsp.cpp',
               'openrtx/src/core/mic_agc.c',
               'openrtx/src/core/cps.c',
               'openrtx/src/core/crc.c',
               'openrtx/src/core/datetime.c',
               'openrtx/src/core/openrtx.c',
               'openrtx/src/core/audio_codec.c',
               'openrtx/src/core/codec2_pool.c',
               'openrtx/src/core/audio_stream.c',
               'openrtx/src/core/audio_path.cpp',
               'openrtx/src/core/data_conversion.c',
               'openrtx/src/core/memory_profiling.cpp',
               'openrtx/src/core/voicePrompts.c',
               'openrtx/src/core/voicePromptUtils.c',
               'openrtx/src/core/voicePromptData.S',
               'openrtx/src/core/nvmem_access.c',
               'openrtx/src/rtx/rtx.cpp',
               'openrtx/src/rtx/OpMode_FM.cpp',
               'openrtx/src/rtx/OpMode_M17.cpp',
               'openrtx/src/protocols/M17/DSP.cpp',
               'openrtx/src/protocols/M17/Golay.cpp',
               'openrtx/src/protocols/M17/MetaText.cpp',
               'openrtx/src/protocols/M17/Callsign.cpp',
               'openrtx/src/protocols/M17/Modulator.cpp',
               'openrtx/src/protocols/M17/Demodulator.cpp',
               'openrtx/src/protocols/M17/FrameEncoder.cpp',
               'openrtx/src/protocols/M17/FrameDecoder.cpp',
               'openrtx/src/protocols/M17/LinkSetupFrame.cpp']

openrtx_inc = ['openrtx/include', 'platform']

##
## OpenRTX UI sources
##

ui_src_default = ['openrtx/src/ui/default/ui.c',
                  'openrtx/src/ui/default/ui_main.c',
                  'openrtx/src/ui/default/ui_menu.c',
                  'openrtx/src/ui/default/ui_modes.c',
                  'openrtx/src/ui/default/ui_strings.c']

##
## Selection of main entrypoint
##
if get_option('test') != ''
  main_src     = 'tests/platform/'+get_option('test')+'.c'
  openrtx_def += {'RUNNING_TESTSUITE' : ''}
else
  main_src     = 'openrtx/src/main.c'
endif

##
## External libraries
##

# minmea, a lightweight GPS NMEA 0183 parser library
openrtx_src += ['lib/minmea/minmea.c']
openrtx_inc += ['lib/minmea/include']

# QRCode, QR Code generation library
openrtx_src += ['lib/QRCode/qrcode.c']
openrtx_inc += ['lib/QRCode/include']

# QDEC, a very simple, header only, quadrature decoding library
openrtx_inc += ['lib/qdec/include']

# CODEC2, open source speech codec, compile from source on embedded
# Always download the subproject — the Zephyr/CMake build needs the source
# files at subprojects/codec2/src/*.c regardless of which library is used
# for linking. For native builds, prefer system libraries (pkg-config or
# find_library) so homebrew, Nix, and distro packages work. For cross
# builds (embedded), use the subproject build.
codec2_proj = subproject('codec2')
if not meson.is_cross_build()
  # Try pkg-config first (homebrew, Nix, and other pkg-config-based installs)
  codec2_dep = dependency('codec2', method: 'pkg-config', required: false)
  if not codec2_dep.found()
    # Fall back to compiler's built-in library search (libcodec2-dev on Debian/Ubuntu)
    cpp        = meson.get_compiler('cpp')
    codec2_dep = cpp.find_library('codec2', required: false)
  endif
  if not codec2_dep.found()
    codec2_dep = codec2_proj.get_variable('codec2_dep')
  endif
else
  codec2_dep = codec2_proj.get_variable('codec2_dep')
endif

# Catch2, C++ testing framework (only for native/linux builds)
if not meson.is_cross_build()
  catch2_dep = dependency('catch2-with-main', fallback: ['catch2', 'catch2_with_main_dep'])
else
  catch2_dep = disabler()
endif

##
## Current git commit or tag
##
r = run_command('git', 'describe', '--tags', '--dirty', '--always')
if r.returncode() != 0
  # it failed
endif
git_version  = '"'+r.stdout().strip()+'"'
openrtx_def += {'GIT_VERSION': git_version}

##
## ----------------------- Platform specializations ----------------------------
##

##
## Linux
##
linux_src = ['platform/targets/linux/emulator/emulator.c',
             'platform/targets/linux/emulator/sdl_engine.c',
             'platform/drivers/display/display_libSDL.c',
             'platform/drivers/keyboard/keyboard_linux.c',
             'platform/drivers/NVM/nvmem_linux.c',
             'platform/drivers/GPS/gps_linux.c',
             'platform/mcu/x86_64/drivers/delays.c',
             'platform/mcu/x86_64/drivers/rng.cpp',
             'platform/drivers/baseband/radio_linux.cpp',
             'platform/drivers/audio/audio_linux.c',
             'platform/drivers/audio/file_source.c',
             'platform/drivers/audio/audio_sdl.cpp',
             'platform/targets/linux/platform.c',
             'platform/drivers/tones/toneGenerator_sdl.cpp',
             'platform/drivers/CPS/cps_io_libc.c',
             'platform/drivers/NVM/posix_file.c']

linux_inc = ['platform/targets/linux',
             'platform/targets/linux/emulator',
             'platform/drivers/audio',
             'platform/drivers/tones']

linux_def = {'PLATFORM_LINUX': '', 'VP_USE_FILESYSTEM':''}

sdl_dep     = dependency('SDL2',     required: false)
threads_dep = dependency('threads',  required: false)
linux_src  += openrtx_src
linux_inc  += openrtx_inc
linux_def  += openrtx_def
linux_def  += {'sniprintf':'snprintf', 'vsniprintf':'vsnprintf'}

#
# Standard UI
#
linux_default_src = linux_src + ui_src_default
linux_default_def = linux_def + {'CONFIG_SCREEN_WIDTH': '160', 'CONFIG_SCREEN_HEIGHT': '128', 'CONFIG_PIX_FMT_RGB565': '',
                                 'CONFIG_GPS': '', 'CONFIG_RTC': ''}
linux_small_def   = linux_def + {'CONFIG_SCREEN_WIDTH': '128', 'CONFIG_SCREEN_HEIGHT': '64', 'CONFIG_PIX_FMT_BW': '',
                                 'CONFIG_GPS': '', 'CONFIG_RTC': ''}

linux_c_args   = ['-ffunction-sections', '-fdata-sections', '-std=gnu17']
linux_cpp_args = ['-ffunction-sections', '-fdata-sections', '-std=c++14']
linux_l_args   = ['-lm', '-lreadline']

# MacOS Clang linker uses -deadstrip instead of --gc-sections
if build_machine.system() == 'darwin'
  linux_l_args += '-Wl,-dead_strip'
else
  linux_l_args += '-Wl,--gc-sections'
endif

# Add AddressSanitizer if required
if get_option('asan')
  linux_c_args   += '-fsanitize=address'
  linux_cpp_args += '-fsanitize=address'
  linux_l_args   += '-fsanitize=address'
endif

# Add Undefined Behaviour Sanitizer if required
if get_option('ubsan')
  linux_c_args   += '-fsanitize=undefined'
  linux_cpp_args += '-fsanitize=undefined'
  linux_l_args   += '-fsanitize=undefined'
endif

##
## -------------------------- Compilation arguments ----------------------------
##

linux_c_args         = linux_c_args
linux_cpp_args       = linux_cpp_args
linux_small_c_args   = linux_c_args
linux_small_cpp_args = linux_cpp_args

foreach k, v : linux_default_def
  if v == ''
    linux_c_args   += '-D@0@'.format(k)
    linux_cpp_args += '-D@0@'.format(k)
  else
    linux_c_args   += '-D@0@=@1@'.format(k, v)
    linux_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

foreach k, v : linux_small_def
  if v == ''
    linux_small_c_args   += '-D@0@'.format(k)
    linux_small_cpp_args += '-D@0@'.format(k)
  else
    linux_small_c_args   += '-D@0@=@1@'.format(k, v)
    linux_small_cpp_args += '-D@0@=@1@'.format(k, v)
  endif
endforeach

linux_opts = {
  'sources'            : linux_default_src,
  'include_directories': linux_inc,
  'dependencies'       : [sdl_dep, threads_dep, codec2_dep],
  'c_args'             : linux_c_args,
  'cpp_args'           : linux_cpp_args,
  'link_args'          : linux_l_args
}

linux_small_opts = {
    'sources'            : linux_default_src,
    'include_directories': linux_inc,
    'dependencies'       : [sdl_dep, threads_dep, codec2_dep],
    'c_args'             : linux_small_c_args,
    'cpp_args'           : linux_small_cpp_args,
    'link_args'          : linux_l_args
}

##
## ---------------------------- Compilation targets ----------------------------
##
## Only the Linux emulator: the C62 builds with west (CMakeLists.txt,
## platform/targets/c62).
##

targets = [
  {'name': 'linux',             'opts': linux_opts},
  {'name': 'linux_smallscreen', 'opts': linux_small_opts},
]

linux_targets = []
foreach t : targets
  target_opts = t['opts']
  linux_targets += executable('openrtx_'+t['name'],
                              sources             : target_opts['sources'] + main_src,
                              include_directories : target_opts['include_directories'],
                              dependencies        : target_opts['dependencies'],
                              c_args              : target_opts['c_args'],
                              cpp_args            : target_opts['cpp_args'],
                              link_args           : target_opts['link_args'])
endforeach

linux = alias_target('linux', linux_targets)

##
## ----------------------------------- Unit Tests ------------------------------
##

unit_test_opts = {'c_args'             : linux_c_args,
                  'cpp_args'           : linux_cpp_args,
                  'include_directories': linux_inc,
                  'dependencies'       : [sdl_dep, threads_dep, codec2_dep, catch2_dep],
                  'link_args'          : linux_l_args}

unit_test_src = linux_src + ui_src_default

m17_golay_test = executable('m17_golay_test',
                            sources : unit_test_src + ['tests/unit/M17_golay.cpp'],
                            kwargs  : unit_test_opts)

m17_viterbi_test = executable('m17_viterbi_test',
                               sources : unit_test_src + ['tests/unit/M17_viterbi.cpp'],
                               kwargs  : unit_test_opts)

m17_callsign_test = executable('m17_callsign_test',
                      sources : unit_test_src + ['tests/unit/M17_callsign.cpp'],
                      kwargs  : unit_test_opts)

m17_metatext_test = executable('m17_metatext_test',
                      sources : unit_test_src + ['tests/unit/M17_metatext.cpp'],
                      kwargs  : unit_test_opts)
                 
# Test signals shared by the M17 tests (tests/platform/M17Signal.hpp)
m17_signal_src = ['tests/platform/NoisyChannel.cpp', 'tests/platform/M17Signal.cpp']
m17_signal_inc = linux_inc + ['tests/platform']

m17_demodulator_test = executable('m17_demodulator_test',
                            sources: unit_test_src + m17_signal_src + ['tests/unit/M17_demodulator.cpp'],
                            kwargs: unit_test_opts + {'include_directories' : m17_signal_inc})

m17_rrc_test = executable('m17_rrc_test',
                          sources: unit_test_src + ['tests/unit/M17_rrc.cpp'],
                          kwargs: unit_test_opts)

cps_test = executable('cps_test',
                      sources : unit_test_src + ['tests/unit/cps.cpp'],
                      kwargs  : unit_test_opts)

linux_inputStream_test = executable('linux_inputStream_test',
                                    sources : unit_test_src + ['tests/unit/linux_inputStream_test.cpp'],
                                    kwargs  : unit_test_opts)

minmea_conversion_test = executable('minmea_conversion_test',
                                     sources : unit_test_src + ['tests/unit/convert_minmea_coord.cpp'],
                                     kwargs  : unit_test_opts)

ui_check_standby_test = executable('ui_check_standby_test',
                                    sources : unit_test_src + ['tests/unit/ui_check_standby.cpp'],
                                    kwargs  : unit_test_opts)

m17_packet_test = executable('m17_packet_test',
                              sources : unit_test_src + ['tests/unit/M17_packet.cpp'],
                              kwargs  : unit_test_opts)

dsp_oversampling_test = executable('dsp_oversampling_test',
                                    sources : unit_test_src + ['tests/unit/dsp_oversampling.cpp'],
                                    kwargs  : unit_test_opts)

dsp_fir_test = executable('dsp_fir_test',
                          sources : unit_test_src + ['tests/unit/dsp_fir.cpp'],
                          kwargs  : unit_test_opts)

mic_agc_test = executable('mic_agc_test',
                          sources : ['openrtx/src/core/mic_agc.c',
                                     'tests/unit/mic_agc.cpp'],
                          kwargs  : unit_test_opts)

gfx_text_test = executable('gfx_text_test',
                            sources : unit_test_src + ['tests/unit/gfx_text.cpp'],
                            kwargs  : unit_test_opts)

# TETRA call following: hardware and libtetra independent, built on its own
tetra_follow_test = executable('tetra_follow_test',
                               sources : ['openrtx/src/protocols/TETRA/TetraFollow.c',
                                          'tests/unit/tetra_follow.cpp'],
                               kwargs  : unit_test_opts)

# Built-in codeplug, with a test channel list
cps_builtin_list = meson.current_source_dir() / 'tests/unit/cps_builtin_list.h'
cps_builtin_test = executable('cps_builtin_test',
                              sources : ['platform/drivers/CPS/cps_io_builtin.c',
                                         'tests/unit/cps_builtin.cpp'],
                              kwargs  : unit_test_opts + {
                                  'c_args' : linux_c_args +
                                      ['-DCPS_BUILTIN_LIST="' + cps_builtin_list + '"']})

# TETRA identities, with a test list
tetra_ids_list = meson.current_source_dir() / 'tests/unit/tetra_ids_list.h'
tetra_ids_test = executable('tetra_ids_test',
                            sources : ['openrtx/src/protocols/TETRA/TetraIds.c',
                                       'tests/unit/tetra_ids.cpp'],
                            kwargs  : unit_test_opts + {
                                'c_args' : linux_c_args +
                                    ['-DTETRA_ID_LIST="' + tetra_ids_list + '"']})

tetra_ids_modes_list = meson.current_source_dir() / 'tests/unit/tetra_ids_modes_list.h'
tetra_ids_modes_test = executable('tetra_ids_modes_test',
                                  sources : ['openrtx/src/protocols/TETRA/TetraIds.c',
                                             'tests/unit/tetra_ids_modes.cpp'],
                                  kwargs  : unit_test_opts + {
                                      'c_args' : linux_c_args +
                                          ['-DTETRA_ID_LIST="' + tetra_ids_modes_list + '"']})

tetra_filter_test = executable('tetra_filter_test',
                               sources : ['openrtx/src/protocols/TETRA/TetraFilter.c',
                                          'openrtx/src/protocols/TETRA/TetraIds.c',
                                          'tests/unit/tetra_filter.cpp'],
                               kwargs  : unit_test_opts + {
                                   'c_args' : linux_c_args +
                                       ['-DTETRA_ID_LIST="' + tetra_ids_list + '"']})

# The same tests again on channel list images (core/chlist.h) built by
# scripts/chlist.py from the same lists: the image must give the same
# channels, names and filters as the list built in
chlist_py = find_program('scripts/chlist.py')
tetra_ids_image = custom_target('tetra_ids_image',
                                input   : tetra_ids_list,
                                output  : 'tetra_ids_list.bin',
                                command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
cps_builtin_image = custom_target('cps_builtin_image',
                                  input   : cps_builtin_list,
                                  output  : 'cps_builtin_list.bin',
                                  command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_c_args = linux_c_args + ['-DCONFIG_CHLIST']
ids_image_args = linux_cpp_args + ['-DCONFIG_CHLIST',
                 '-DCHLIST_IMAGE="' + tetra_ids_image.full_path() + '"']
cps_image_args = linux_cpp_args + ['-DCONFIG_CHLIST',
                 '-DCHLIST_IMAGE="' + cps_builtin_image.full_path() + '"']

chlist_test = executable('chlist_test',
                         sources : ['openrtx/src/core/chlist.c',
                                    'tests/unit/chlist.cpp'],
                         kwargs  : unit_test_opts + {
                             'cpp_args' : ids_image_args})

tetra_ids_image_test = executable('tetra_ids_image_test',
                                  sources : ['openrtx/src/protocols/TETRA/TetraIds.c',
                                             'openrtx/src/core/chlist.c',
                                             'tests/unit/tetra_ids.cpp'],
                                  kwargs  : unit_test_opts + {
                                      'c_args'   : chlist_c_args,
                                      'cpp_args' : ids_image_args})

# TETRA network names (TETRA_MNC), with their own list: a list with one
# would make chlist_test's hand-built extensions, appended right after this
# fixture's own image, land past a chain of (then forced) empty extensions
tetra_mnc_list = meson.current_source_dir() / 'tests/unit/tetra_mnc_list.h'
tetra_mnc_test = executable('tetra_mnc_test',
                            sources : ['openrtx/src/protocols/TETRA/TetraIds.c',
                                       'tests/unit/tetra_mnc.cpp'],
                            kwargs  : unit_test_opts + {
                                'c_args' : linux_c_args +
                                    ['-DTETRA_ID_LIST="' + tetra_mnc_list + '"']})
tetra_mnc_image = custom_target('tetra_mnc_image',
                                input   : tetra_mnc_list,
                                output  : 'tetra_mnc_list.bin',
                                command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
tetra_mnc_image_test = executable('tetra_mnc_image_test',
                                  sources : ['openrtx/src/protocols/TETRA/TetraIds.c',
                                             'openrtx/src/core/chlist.c',
                                             'tests/unit/tetra_mnc.cpp'],
                                  kwargs  : unit_test_opts + {
                                      'c_args'   : chlist_c_args,
                                      'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                          '-DCHLIST_IMAGE="' + tetra_mnc_image.full_path() + '"']})

tetra_filter_image_test = executable('tetra_filter_image_test',
                                     sources : ['openrtx/src/protocols/TETRA/TetraFilter.c',
                                                'openrtx/src/protocols/TETRA/TetraIds.c',
                                                'openrtx/src/core/chlist.c',
                                                'tests/unit/tetra_filter.cpp'],
                                     kwargs  : unit_test_opts + {
                                         'c_args'   : chlist_c_args,
                                         'cpp_args' : ids_image_args})

cps_builtin_image_test = executable('cps_builtin_image_test',
                                    sources : ['platform/drivers/CPS/cps_io_builtin.c',
                                               'openrtx/src/core/chlist.c',
                                               'tests/unit/cps_builtin.cpp'],
                                    kwargs  : unit_test_opts + {
                                        'c_args'   : chlist_c_args,
                                        'cpp_args' : cps_image_args})

# TETRA demodulators on flat audio: no hang, and locked afterwards
tetra_demod_test = executable('tetra_demod_test',
                              sources : ['openrtx/src/protocols/TETRA/TetraDemod.c',
                                         'openrtx/src/protocols/TETRA/TetraBurst.c',
                                         'tests/unit/tetra_demod.cpp'],
                              kwargs  : unit_test_opts)

tetra_calls_test = executable('tetra_calls_test',
                              sources : ['openrtx/src/protocols/TETRA/TetraCalls.c',
                                         'tests/unit/tetra_calls.cpp'],
                              kwargs  : unit_test_opts)

tetra_activity_test = executable('tetra_activity_test',
                                 sources : ['openrtx/src/protocols/TETRA/TetraActivity.c',
                                            'tests/unit/tetra_activity.cpp'],
                                 kwargs  : unit_test_opts)

startup_sound_test = executable('startup_sound_test',
                                sources : ['openrtx/src/core/startup_sound.c',
                                           'tests/unit/startup_sound.cpp'],
                                kwargs  : unit_test_opts)

tetra_roam_test = executable('tetra_roam_test',
                             sources : ['openrtx/src/protocols/TETRA/TetraRoam.c',
                                        'tests/unit/tetra_roam.cpp'],
                             kwargs  : unit_test_opts)

# Log kept in flash: sector ring logic, hardware independent
logstore_test = executable('logstore_test',
                           sources : ['openrtx/src/core/logstore.c',
                                      'tests/unit/logstore.cpp'],
                           kwargs  : unit_test_opts)

tetra_hunt_test = executable('tetra_hunt_test',
                             sources : ['openrtx/src/protocols/TETRA/TetraHunt.c',
                                        'tests/unit/tetra_hunt.cpp'],
                             kwargs  : unit_test_opts)

tetra_log_test = executable('tetra_log_test',
                            sources : ['openrtx/src/protocols/TETRA/TetraLog.c',
                                       'tests/unit/tetra_log.cpp'],
                            kwargs  : unit_test_opts)

# DMR receiver: physical and link layers, with a simulated transmitter
dmr_rx_test = executable('dmr_rx_test',
                         sources : ['openrtx/src/protocols/DMR/DmrFec.c',
                                    'openrtx/src/protocols/DMR/DmrDemod.c',
                                    'openrtx/src/protocols/DMR/DmrAlias.c',
                                    'openrtx/src/protocols/DMR/DmrLink.c',
                                    'openrtx/src/protocols/DMR/DmrStatus.c',
                                    'openrtx/src/protocols/DMR/DmrVoice.c',
                                    'openrtx/src/protocols/DMR/DmrTx.c',
                                    'openrtx/src/protocols/DMR/DmrMod.c',
                                    'openrtx/src/protocols/DMR/DmrCrypt.c',
                                    'tests/unit/dmr_hold.cpp',
                                    'tests/unit/dmr_rx.cpp'],
                         kwargs  : unit_test_opts)

# DMR Tier III: the CSBKs and the follower
dmr_trunk_test = executable('dmr_trunk_test',
                            sources : ['openrtx/src/protocols/DMR/DmrFec.c',
                                       'openrtx/src/protocols/DMR/DmrTrunk.c',
                                       'tests/unit/dmr_trunk.cpp'],
                            kwargs  : unit_test_opts)

# NXDN receiver: coding, physical and link layers, with a simulated
# transmitter
nxdn_rx_test = executable('nxdn_rx_test',
                          sources : ['openrtx/src/protocols/NXDN/NxdnDemod.c',
                                     'openrtx/src/protocols/NXDN/NxdnCoding.c',
                                     'openrtx/src/protocols/NXDN/NxdnLink.c',
                                     'openrtx/src/protocols/NXDN/NxdnStatus.c',
                                     'openrtx/src/protocols/NXDN/NxdnTrunk.c',
                                     'openrtx/src/protocols/NXDN/NxdnTx.c',
                                     'openrtx/src/protocols/NXDN/NxdnCrypt.c',
                                     'openrtx/src/protocols/DMR/DmrTx.c',
                                     'openrtx/src/protocols/DMR/DmrFec.c',
                                     'openrtx/src/protocols/DMR/DmrDemod.c',
                                     'tests/unit/nxdn_rx.cpp'],
                          kwargs  : unit_test_opts)

# DMR transmit speech hand-off: the buffer between the encoder and the bursts
dmr_tx_speech_test = executable('dmr_tx_speech_test',
                                sources : ['openrtx/src/protocols/DMR/DmrFec.c',
                                           'openrtx/src/protocols/DMR/DmrTx.c',
                                           'tests/unit/dmr_tx_speech.cpp'],
                                kwargs  : unit_test_opts)

# Pulsed DMR transmit: the keying times and the silent filler
dmr_pulse_test = executable('dmr_pulse_test',
                            sources : ['openrtx/src/protocols/DMR/DmrMod.c',
                                       'openrtx/src/protocols/DMR/DmrPulse.c',
                                       'tests/unit/dmr_pulse.cpp'],
                            kwargs  : unit_test_opts)

# P25 transmitter: the frames and the C4FM modulator, into the receiver
p25_tx_test =executable('p25_tx_test',
                         sources : ['openrtx/src/protocols/P25/P25Coding.c',
                                    'openrtx/src/protocols/P25/P25Demod.c',
                                    'openrtx/src/protocols/P25/P25Link.c',
                                    'openrtx/src/protocols/P25/P25Crypt.c',
                                    'openrtx/src/core/aes.c',
                                    'openrtx/src/protocols/P25/P25Mod.c',
                                    'openrtx/src/protocols/P25/P25Tx.c',
                                    'tests/unit/p25_tx.cpp'],
                         kwargs  : unit_test_opts)

# P25 AES on coded voice frames, with the vocoder library the C62 builds
mbelib_host = static_library('mbelib_host',
    sources : [
        'lib/mbelib-neo/pffft/src/pffft.c',
        'lib/mbelib-neo/pffft/src/pffft_common.c',
        'lib/mbelib-neo/src/ambe/ambe3600x2400.c',
        'lib/mbelib-neo/src/ambe/ambe3600x2400_enc.c',
        'lib/mbelib-neo/src/ambe/ambe3600x2450.c',
        'lib/mbelib-neo/src/ambe/ambe3600x2450_enc.c',
        'lib/mbelib-neo/src/ambe/ambe_common.c',
        'lib/mbelib-neo/src/ambe/ambe_enc_search.c',
        'lib/mbelib-neo/src/ambe/ambe_encoder.c',
        'lib/mbelib-neo/src/core/mbe_adaptive.c',
        'lib/mbelib-neo/src/core/mbe_cpu.c',
        'lib/mbelib-neo/src/core/mbe_encoder.c',
        'lib/mbelib-neo/src/core/mbe_pcm_convert.c',
        'lib/mbelib-neo/src/core/mbe_speech_analysis.c',
        'lib/mbelib-neo/src/core/mbe_subframe.c',
        'lib/mbelib-neo/src/core/mbe_tone_detect.c',
        'lib/mbelib-neo/src/core/mbe_tone_fit.c',
        'lib/mbelib-neo/src/core/mbe_unvoiced_fft.c',
        'lib/mbelib-neo/src/core/mbe_voiced.c',
        'lib/mbelib-neo/src/core/mbelib.c',
        'lib/mbelib-neo/src/ecc/ecc.c',
        'lib/mbelib-neo/src/ecc/ecc_const.c',
        'lib/mbelib-neo/src/ecc/ecc_soft.c',
        'lib/mbelib-neo/src/ecc/ecc_soft_search.c',
        'lib/mbelib-neo/src/imbe/imbe7200x4400.c',
        'lib/mbelib-neo/src/imbe/imbe7200x4400_enc.c',
    ],
    include_directories : include_directories(
        'lib/mbelib-neo/include', 'lib/mbelib-neo/src',
        'lib/mbelib-neo/src/internal', 'lib/mbelib-neo',
        'lib/mbelib-neo/pffft/include/pffft', 'lib/mbelib-neo/pffft/src',
        'lib/mbelib-neo/pffft/src/simd'),
    c_args : ['-w'],
    build_by_default : false)
p25_voice_crypt_test = executable('p25_voice_crypt_test',
    sources : ['openrtx/src/protocols/P25/P25Voice.c',
               'openrtx/src/protocols/P25/P25Crypt.c',
               'openrtx/src/core/aes.c',
               'tests/unit/p25_voice_crypt.cpp'],
    kwargs : unit_test_opts + {
        'include_directories' : [unit_test_opts['include_directories'],
            include_directories('lib/mbelib-neo/include')],
        'link_with' : mbelib_host})

# P25 receiver: coding, C4FM, link layer, trunking, Phase 2, with a
# simulated transmitter
p25_rx_test = executable('p25_rx_test',
                         sources : ['openrtx/src/protocols/P25/P25Coding.c',
                                    'openrtx/src/protocols/P25/P25Demod.c',
                                    'openrtx/src/protocols/P25/P25Link.c',
                                    'openrtx/src/protocols/P25/P25Crypt.c',
                                    'openrtx/src/core/aes.c',
                                    'openrtx/src/protocols/P25/P25P2.c',
                                    'openrtx/src/protocols/P25/P25Status.c',
                                    'openrtx/src/protocols/P25/P25Trunk.c',
                                    'openrtx/src/protocols/P25/P25Tx.c',
                                    'tests/unit/p25_rx.cpp'],
                         kwargs  : unit_test_opts)

# Descrambler cores and the shared keyring (privacy scrambling, not crypto)
# NXDN transmitter against MMDVMHost's frames and the spec's receive filter
nxdn_tx_test = executable('nxdn_tx_test',
                          sources : ['openrtx/src/protocols/NXDN/NxdnCoding.c',
                                     'openrtx/src/protocols/NXDN/NxdnTx.c',
                                     'openrtx/src/protocols/DMR/DmrTx.c',
                                     'openrtx/src/protocols/DMR/DmrFec.c',
                                     'tests/unit/nxdn_tx.cpp'],
                          kwargs  : unit_test_opts)

nxdn_crypt_test = executable('nxdn_crypt_test',
                             sources : ['openrtx/src/protocols/NXDN/NxdnCrypt.c',
                                        'tests/unit/nxdn_crypt.cpp'],
                             kwargs  : unit_test_opts)

dmr_bp_test = executable('dmr_bp_test',
                         sources : ['openrtx/src/protocols/DMR/DmrCrypt.c',
                                    'tests/unit/dmr_bp.cpp'],
                         kwargs  : unit_test_opts)

dmr_hbp_test = executable('dmr_hbp_test',
                          sources : ['openrtx/src/protocols/DMR/DmrCrypt.c',
                                     'tests/unit/dmr_hbp.cpp'],
                          kwargs  : unit_test_opts)

aes_test = executable('aes_test',
                      sources : ['openrtx/src/core/aes.c',
                                 'tests/unit/aes.cpp'],
                      kwargs  : unit_test_opts)

codec2_pool_test = executable('codec2_pool_test',
                              sources : ['platform/mcu/x86_64/drivers/delays.c',
                                         'tests/unit/codec2_pool.cpp'],
                              kwargs  : unit_test_opts)

pa_curve_test = executable('pa_curve_test',
                          sources : ['tests/unit/pa_curve.cpp'],
                          kwargs  : unit_test_opts)

bk4819_ctcss_test = executable('bk4819_ctcss_test',
                               sources : ['openrtx/src/core/cps.c',
                                          'platform/drivers/baseband/BK4819.c',
                                          'tests/unit/bk4819_ctcss.cpp'],
                               kwargs  : unit_test_opts)

# The C62's radio driver, included by its test
radio_c62_args = linux_cpp_args + ['-DCONFIG_DMR_TX', '-DCONFIG_NXDN_TX',
                                   '-DCONFIG_P25_TX', '-DCONFIG_DV_TX',
                                   '-DCONFIG_DPMR_TX', '-DCONFIG_SCAN_LOOK']
radio_c62_test = executable('radio_c62_test',
                            sources : ['openrtx/src/core/cps.c',
                                       'platform/drivers/baseband/BK4819.c',
                                       'tests/unit/radio_c62.cpp'],
                            kwargs  : unit_test_opts + {
                                'include_directories' :
                                    ['tests/unit/c62_stub'] + linux_inc,
                                'cpp_args' : radio_c62_args})

# The C62's store of the edited channel list, on a flash in RAM
chlist_store_c62_test = executable('chlist_store_c62_test',
                                   sources : ['openrtx/src/core/chlist.c',
                                              'platform/drivers/NVM/chlist_store_c62.c',
                                              'tests/unit/chlist_store_c62.cpp'],
                                   kwargs  : unit_test_opts + {
                                       'include_directories' :
                                           ['tests/unit/c62_stub'] + linux_inc,
                                       'c_args' : chlist_c_args})

vsc_test = executable('vsc_test',
                      sources : ['openrtx/src/core/vsc.c',
                                 'tests/unit/vsc.cpp'],
                      kwargs  : unit_test_opts)

crypt_tx_test = executable('crypt_tx_test',
                           sources : ['openrtx/src/core/aes.c',
                                      'openrtx/src/protocols/DMR/DmrCrypt.c',
                                      'openrtx/src/protocols/P25/P25Crypt.c',
                                      'tests/unit/crypt_tx.cpp'],
                           kwargs  : unit_test_opts)

# Privacy keys in a channel list image (KEY), built by scripts/chlist.py
chlist_keys_image = custom_target('chlist_keys_image',
                                  input   : 'tests/unit/chlist_keys_list.h',
                                  output  : 'chlist_keys_list.bin',
                                  command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_keys_test = executable('chlist_keys_test',
                              sources : ['openrtx/src/core/chlist.c',
                                         'openrtx/src/core/keyring.c',
                                         'tests/unit/chlist_keys.cpp'],
                              kwargs  : unit_test_opts + {
                                  'c_args'   : chlist_c_args,
                                  'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                      '-DCHLIST_IMAGE="' + chlist_keys_image.full_path() + '"']})

# Hytera Basic Privacy keys in a channel list (KEY(DMR, HBP, ...))
chlist_hbp_image = custom_target('chlist_hbp_image',
                                 input   : 'tests/unit/chlist_hbp_list.h',
                                 output  : 'chlist_hbp_list.bin',
                                 command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_hbp_test = executable('chlist_hbp_test',
                             sources : ['openrtx/src/core/chlist.c',
                                        'openrtx/src/core/keyring.c',
                                        'tests/unit/chlist_hbp.cpp'],
                             kwargs  : unit_test_opts + {
                                 'c_args'   : chlist_c_args,
                                 'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                     '-DCHLIST_IMAGE="' + chlist_hbp_image.full_path() + '"']})

# YSF and P25 channels with their own TX frequency, TX(hz)
chlist_ysftx_image = custom_target('chlist_ysftx_image',
                                  input   : 'tests/unit/chlist_ysftx_list.h',
                                  output  : 'chlist_ysftx_list.bin',
                                  command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_ysftx_test = executable('chlist_ysftx_test',
                              sources : ['openrtx/src/core/chlist.c',
                                         'tests/unit/chlist_ysftx.cpp'],
                              kwargs  : unit_test_opts + {
                                  'c_args'   : chlist_c_args,
                                  'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                      '-DCHLIST_IMAGE="' + chlist_ysftx_image.full_path() + '"']})

# NXDN channels with their rate, NXDN96
chlist_nxdn96_image = custom_target('chlist_nxdn96_image',
                                   input   : 'tests/unit/chlist_nxdn96_list.h',
                                   output  : 'chlist_nxdn96_list.bin',
                                   command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_nxdn96_test = executable('chlist_nxdn96_test',
                               sources : ['openrtx/src/core/chlist.c',
                                          'openrtx/src/core/chlist_edit.c',
                                          'tests/unit/chlist_nxdn96.cpp'],
                               kwargs  : unit_test_opts + {
                                   'c_args'   : chlist_c_args,
                                   'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                       '-DCHLIST_IMAGE="' + chlist_nxdn96_image.full_path() + '"']})

# dPMR channels and their key in an image (DPMR_CHANNEL, KEY(DPMR...))
chlist_dpmr_image = custom_target('chlist_dpmr_image',
                                  input   : 'tests/unit/chlist_dpmr_list.h',
                                  output  : 'chlist_dpmr_list.bin',
                                  command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_dpmr_test = executable('chlist_dpmr_test',
                              sources : ['openrtx/src/core/chlist.c',
                                         'openrtx/src/core/chlist_edit.c',
                                         'tests/unit/chlist_dpmr.cpp'],
                              kwargs  : unit_test_opts + {
                                  'c_args'   : chlist_c_args,
                                  'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                      '-DCHLIST_IMAGE="' + chlist_dpmr_image.full_path() + '"']})

# The channel list editor (core/chlist_edit.h): lists built by
# scripts/chlist.py come out of it again byte for byte
che_images = {}
foreach nm, src : {'example'   : 'scripts/c62/channels/example.h',
                   'ttc'       : 'scripts/c62/channels/ttc_tetra.h',
                   'gmrs'      : 'scripts/c62/channels/gmrs_example.h',
                   'cps'       : cps_builtin_list,
                   'ids'       : tetra_ids_list,
                   'contacts_a': 'tests/unit/chlist_edit_contacts_a.h',
                   'contacts_b': 'tests/unit/chlist_edit_contacts_b.h',
                   'tetra_a'   : 'tests/unit/chlist_edit_tetra_a.h',
                   'tetra_b'   : 'tests/unit/chlist_edit_tetra_b.h'}
    che_images += {nm : custom_target('che_image_' + nm,
                                      input   : src,
                                      output  : 'che_' + nm + '.bin',
                                      command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])}
endforeach
chlist_edit_test = executable('chlist_edit_test',
                              sources : ['openrtx/src/core/chlist.c',
                                         'openrtx/src/core/chlist_edit.c',
                                         'tests/unit/chlist_edit.cpp'],
                              kwargs  : unit_test_opts + {
                                  'c_args'   : chlist_c_args,
                                  'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                      '-DCHE_EXAMPLE_IMAGE="' + che_images['example'].full_path() + '"',
                                      '-DCHE_TTC_IMAGE="' + che_images['ttc'].full_path() + '"',
                                      '-DCHE_GMRS_IMAGE="' + che_images['gmrs'].full_path() + '"',
                                      '-DCHE_CPS_IMAGE="' + che_images['cps'].full_path() + '"',
                                      '-DCHE_IDS_IMAGE="' + che_images['ids'].full_path() + '"',
                                      '-DCHE_TETRA_A_IMAGE="' + che_images['tetra_a'].full_path() + '"',
                                      '-DCHE_TETRA_B_IMAGE="' + che_images['tetra_b'].full_path() + '"',
                                      '-DCHE_CONTACTS_A_IMAGE="' + che_images['contacts_a'].full_path() + '"',
                                      '-DCHE_CONTACTS_B_IMAGE="' + che_images['contacts_b'].full_path() + '"',
                                      '-DCHE_KEYS_IMAGE="' + chlist_keys_image.full_path() + '"']})

# Scan lists (SL, SKIP): read, scanned, and kept by the editor
chlist_scan_image = custom_target('chlist_scan_image',
                                  input   : 'tests/unit/chlist_scan_list.h',
                                  output  : 'chlist_scan_list.bin',
                                  command : [chlist_py, '@INPUT@', '-o', '@OUTPUT@'])
chlist_scan_test = executable('chlist_scan_test',
                              sources : ['openrtx/src/core/chlist.c',
                                         'openrtx/src/core/chlist_edit.c',
                                         'tests/unit/chlist_scan.cpp'],
                              kwargs  : unit_test_opts + {
                                  'c_args'   : chlist_c_args,
                                  'cpp_args' : linux_cpp_args + ['-DCONFIG_CHLIST',
                                      '-DCHLIST_IMAGE="' + chlist_scan_image.full_path() + '"']})

keyring_test = executable('keyring_test',
                          sources : ['openrtx/src/core/keyring.c',
                                     'tests/unit/keyring.cpp'],
                          kwargs  : unit_test_opts)

# Fast copy in DMR, NXDN and P25: the codes and call read, and kept
fast_copy_ids_test = executable('fast_copy_ids_test',
                                sources : ['openrtx/src/protocols/DMR/DmrStatus.c',
                                           'openrtx/src/protocols/NXDN/NxdnStatus.c',
                                           'openrtx/src/protocols/P25/P25Status.c',
                                           'tests/unit/fast_copy_ids.cpp'],
                                kwargs  : unit_test_opts)

# Fast copy of a DMR radio: the signal strength sweep
fast_copy_cc_test = executable('fast_copy_cc_test',
                               sources : ['openrtx/src/protocols/DMR/DmrFec.c',
                                          'openrtx/src/protocols/DMR/DmrDemod.c',
                                          'openrtx/src/protocols/DMR/DmrAlias.c',
                                          'openrtx/src/protocols/DMR/DmrLink.c',
                                          'openrtx/src/protocols/DMR/DmrStatus.c',
                                          'openrtx/src/protocols/DMR/DmrTx.c',
                                          'openrtx/src/protocols/DMR/DmrMod.c',
                                          'openrtx/src/protocols/DMR/DmrCrypt.c',
                                          'openrtx/src/core/aes.c',
                                          'tests/unit/fast_copy_cc.cpp'],
                               kwargs  : unit_test_opts)

fast_copy_sweep_test = executable('fast_copy_sweep_test',
                                  sources : ['tests/unit/fast_copy_sweep.cpp'],
                                  kwargs  : unit_test_opts)

# FM tone scan: votes, CTCSS snapping, DCS canonical codes
tone_scan_test = executable('tone_scan_test',
                            sources : ['openrtx/src/core/tone_scan.c',
                                       'openrtx/src/core/utils.c',
                                       'openrtx/src/core/cps.c',
                                       'openrtx/src/core/fast_copy.c',
                                       'tests/unit/tone_scan.cpp'],
                            kwargs  : unit_test_opts + {
                              'c_args' : linux_c_args + ['-DCONFIG_FAST_COPY'],
                              'cpp_args' : linux_cpp_args
                                           + ['-DCONFIG_FAST_COPY']})

# DMR talker alias
dmr_alias_test = executable('dmr_alias_test',
                            sources : ['openrtx/src/protocols/DMR/DmrAlias.c',
                                       'tests/unit/dmr_alias.cpp'],
                            kwargs  : unit_test_opts)

# D-STAR receiver: header coding, GMSK bits, frames, slow data, late entry
dstar_rx_test = executable('dstar_rx_test',
                           sources : ['openrtx/src/protocols/conv.c',
                                      'openrtx/src/protocols/DSTAR/DstarRx.c',
                                      'tests/unit/dstar_rx.cpp'],
                           kwargs  : unit_test_opts)

# YSF receiver: FICH and data channels, C4FM from the discriminator
ysf_rx_test = executable('ysf_rx_test',
                         sources : ['openrtx/src/protocols/conv.c',
                                    'openrtx/src/protocols/P25/P25Coding.c',
                                    'openrtx/src/protocols/YSF/YsfDemod.c',
                                    'openrtx/src/protocols/YSF/YsfLink.c',
                                    'tests/unit/ysf_rx.cpp'],
                         kwargs  : unit_test_opts)

# dPMR receiver: coding, NXDN's demodulator with dPMR's sync words, link
# layer, scrambled speech, with a simulated transmitter
dpmr_rx_test = executable('dpmr_rx_test',
                          sources : ['openrtx/src/protocols/DPMR/DpmrCoding.c',
                                     'openrtx/src/protocols/DPMR/DpmrLink.c',
                                     'openrtx/src/protocols/DPMR/DpmrStatus.c',
                                     'openrtx/src/protocols/DPMR/DpmrVoice.c',
                                     'openrtx/src/protocols/DMR/DmrVoice.c',
                                     'openrtx/src/protocols/NXDN/NxdnCoding.c',
                                     'openrtx/src/protocols/NXDN/NxdnCrypt.c',
                                     'openrtx/src/protocols/NXDN/NxdnDemod.c',
                                     'openrtx/src/protocols/NXDN/NxdnLink.c',
                                     'openrtx/src/protocols/P25/P25Coding.c',
                                     'tests/unit/dpmr_rx.cpp'],
                          kwargs  : unit_test_opts)

# dPMR transmit: frames against another encoder's, and through the NXDN48
# modulator into the receiver
dpmr_tx_test = executable('dpmr_tx_test',
                          sources : ['openrtx/src/protocols/DPMR/DpmrCoding.c',
                                     'openrtx/src/protocols/DPMR/DpmrLink.c',
                                     'openrtx/src/protocols/DPMR/DpmrTx.c',
                                     'openrtx/src/protocols/DPMR/DpmrVoice.c',
                                     'openrtx/src/protocols/DMR/DmrFec.c',
                                     'openrtx/src/protocols/DMR/DmrTx.c',
                                     'openrtx/src/protocols/DMR/DmrVoice.c',
                                     'openrtx/src/protocols/NXDN/NxdnCoding.c',
                                     'openrtx/src/protocols/NXDN/NxdnDemod.c',
                                     'openrtx/src/protocols/NXDN/NxdnLink.c',
                                     'openrtx/src/protocols/NXDN/NxdnTx.c',
                                     'openrtx/src/protocols/P25/P25Coding.c',
                                     'tests/unit/dpmr_tx.cpp'],
                          kwargs  : unit_test_opts)

# D-STAR and YSF transmit: through their modulators into the receivers
dv_tx_test = executable('dv_tx_test',
                        sources : ['openrtx/src/protocols/conv.c',
                                   'openrtx/src/protocols/DSTAR/DstarRx.c',
                                   'openrtx/src/protocols/P25/P25Coding.c',
                                   'openrtx/src/protocols/YSF/YsfDemod.c',
                                   'openrtx/src/protocols/YSF/YsfLink.c',
                                   'openrtx/src/protocols/DV/DvTx.c',
                                   'tests/unit/dv_tx.cpp'],
                        kwargs  : unit_test_opts)

# D-STAR transmit against MMDVM, MMDVMHost, ircDDBGateway and JARL vectors
dstar_ref_test = executable('dstar_ref_test',
                            sources : ['openrtx/src/protocols/conv.c',
                                       'openrtx/src/protocols/DSTAR/DstarRx.c',
                                       'openrtx/src/protocols/P25/P25Coding.c',
                                       'openrtx/src/protocols/YSF/YsfLink.c',
                                       'openrtx/src/protocols/DV/DvTx.c',
                                       'tests/unit/dstar_ref.cpp'],
                            kwargs  : unit_test_opts)

# Channels the scan passes over
scan_skip_test = executable('scan_skip_test',
                            sources : ['openrtx/src/core/scan_skip.c',
                                       'tests/unit/scan_skip.cpp'],
                            kwargs  : unit_test_opts)

# The scan's quick look at many channels
scan_look_test = executable('scan_look_test',
                            sources : ['openrtx/src/core/scan_look.c',
                                       'tests/unit/scan_look.cpp'],
                            kwargs  : unit_test_opts + {
                              'c_args' : linux_c_args + ['-DCONFIG_SCAN_LOOK'],
                              'cpp_args' : linux_cpp_args
                                           + ['-DCONFIG_SCAN_LOOK']})

# The VFO scan's range and its sweep, on a simulated band
scan_sweep_test = executable('scan_sweep_test',
                             sources : ['openrtx/src/core/scan_look.c',
                                        'tests/unit/scan_sweep.cpp'],
                             kwargs  : unit_test_opts + {
                               'c_args' : linux_c_args + ['-DCONFIG_SCAN_LOOK'],
                               'cpp_args' : linux_cpp_args
                                            + ['-DCONFIG_SCAN_LOOK']})

# Range scan and Dual-Watch
scan_watch_test = executable('scan_watch_test',
                             sources : ['tests/unit/scan_watch.cpp'],
                             kwargs  : unit_test_opts)

# Tuning steps, the 8.33 kHz raster, AM in the air band
freq_step_test = executable('freq_step_test',
                            sources : ['tests/unit/freq_step.cpp'],
                            kwargs  : unit_test_opts)

# Transmit > Busy lockout
busy_lockout_test = executable('busy_lockout_test',
                               sources : ['tests/unit/busy_lockout.cpp'],
                               kwargs  : unit_test_opts)

# The memory scan across modes, zones
scan_found_test = executable('scan_found_test',
                            sources : ['tests/unit/scan_found.cpp'],
                            kwargs  : unit_test_opts)
scan_zone_test = executable('scan_zone_test',
                            sources : ['tests/unit/scan_zone.cpp'],
                            kwargs  : unit_test_opts)
am_receive_test = executable('am_receive_test',
                             sources : ['tests/unit/am_receive.cpp'],
                             kwargs  : unit_test_opts)
scan_resume_test = executable('scan_resume_test',
                            sources : ['tests/unit/scan_resume.cpp'],
                            kwargs  : unit_test_opts)

# A list channel's edits
chedits_am_test = executable('chedits_am_test',
                             sources : ['openrtx/src/core/chedits.c',
                                        'tests/unit/chedits_am.cpp'],
                             kwargs  : unit_test_opts + {
                                 'c_args' : unit_test_opts['c_args']
                                            + ['-DCONFIG_CHEDITS']})

tetra_focus_test = executable('tetra_focus_test',
                              sources : ['openrtx/src/protocols/TETRA/TetraFocus.c',
                                         'tests/unit/tetra_focus.cpp'],
                              kwargs  : unit_test_opts)

# Encrypted TETRA speech: built with libtetra's channel coder and TEA from
# the west workspace
libtetra_dir = meson.current_source_dir() / '../modules/lib/libtetra'
openacelp_inc = meson.current_source_dir() / '../modules/lib/openacelp/include'
if import('fs').is_file(libtetra_dir / 'src/l2/speech.c')
    tetra_crypt_c_args = ['-DCONFIG_TETRA_SPEECH', '-DCONFIG_TETRA_CALLREC',
                          '-I' + meson.current_source_dir() / 'tests/unit/libtetra_config',
                          '-I' + libtetra_dir / 'include',
                          '-I' + libtetra_dir / 'src',
                          '-I' + openacelp_inc]
    tetra_crypt_src = []
    foreach f : ['l2/speech.c', 'l2/conv.c', 'l2/coding.c', 'l2/lmac.c',
                 'util/bits.c', 'crypto/tea.c', 'crypto/tea1.c',
                 'crypto/tea2.c', 'crypto/tea3.c',
                 'l3/sds.c', 'l3/lip.c']
        tetra_crypt_src += libtetra_dir / 'src' / f
    endforeach
    tetra_crypt_speech_test = executable('tetra_crypt_speech_test',
        sources : tetra_crypt_src
                  + ['openrtx/src/protocols/TETRA/TetraSpeech.c',
                     'openrtx/src/protocols/TETRA/TetraStatus.c',
                     'openrtx/src/protocols/TETRA/TetraActivity.c',
                     'openrtx/src/protocols/TETRA/TetraCalls.c',
                     'openrtx/src/protocols/TETRA/TetraFocus.c',
                     'openrtx/src/protocols/TETRA/TetraIds.c',
                     'openrtx/src/protocols/TETRA/TetraHunt.c',
                     'tests/unit/tetra_crypt_speech.cpp'],
        kwargs  : unit_test_opts + {
            'c_args'   : linux_c_args + tetra_crypt_c_args,
            'cpp_args' : linux_cpp_args + tetra_crypt_c_args})
    test('TETRA encrypted speech', tetra_crypt_speech_test)
endif

# Baseband replay (tests/platform/M17Replay.hpp): a command line tool and a
# unit test replaying a committed recording through the same class. The test
# gets the asset directory as an absolute path so it does not depend on the
# directory it is run from.
m17_replay_src = ['tests/platform/M17Replay.cpp']
m17_replay_inc = linux_inc + ['tests/platform']
m17_replay_tool = executable('m17_replay_tool',
                             sources             : unit_test_src + m17_replay_src + ['tests/platform/m17_replay_tool.cpp'],
                             c_args              : linux_c_args,
                             cpp_args            : linux_cpp_args,
                             include_directories : m17_replay_inc,
                             dependencies        : [sdl_dep, threads_dep, codec2_dep],
                             link_args           : linux_l_args)

m17_replay_test_opts = unit_test_opts + {'include_directories' : m17_replay_inc,
                                         'cpp_args' : linux_cpp_args +
      ['-DREPLAY_ASSET_DIR="' + meson.project_source_root() / 'tests/unit/assets' + '"']}
m17_replay_test = executable('m17_replay_test',
                             sources : unit_test_src + m17_replay_src + m17_signal_src + ['tests/unit/M17_replay.cpp'],
                             kwargs  : m17_replay_test_opts)

test('M17 Golay Unit Test',   m17_golay_test)
test('M17 Viterbi Unit Test', m17_viterbi_test)
test('M17 Demodulator Test',  m17_demodulator_test)
test('M17 RRC Test',          m17_rrc_test)
test('M17 Callsign Unit Test',          m17_callsign_test)
test('M17 Meta Text Unit Test',         m17_metatext_test)
test('Codeplug Test',         cps_test)
## test('Linux InputStream Test', linux_inputStream_test)
test('minmea conversion Test', minmea_conversion_test)
test('UI Check Standby Test', ui_check_standby_test)
test('M17 Packet Frame Test', m17_packet_test)
test('DSP Oversampling Test', dsp_oversampling_test)
test('DSP FIR Decimator Test', dsp_fir_test)
test('Microphone Gain Test', mic_agc_test)
test('GFX Text Test',        gfx_text_test)
test('TETRA Follow Test',    tetra_follow_test)
test('CPS Builtin Test',     cps_builtin_test)
test('TETRA IDs Test',       tetra_ids_test)
test('TETRA IDs Modes Test', tetra_ids_modes_test)
test('TETRA Filter Test',    tetra_filter_test)
test('Channel List Test',    chlist_test, depends : tetra_ids_image)
test('TETRA IDs Image Test', tetra_ids_image_test, depends : tetra_ids_image)
test('TETRA Network Names Test', tetra_mnc_test)
test('TETRA Network Names Image Test', tetra_mnc_image_test,
     depends : tetra_mnc_image)
test('TETRA Filter Image Test', tetra_filter_image_test,
     depends : tetra_ids_image)
test('CPS Builtin Image Test', cps_builtin_image_test,
     depends : cps_builtin_image)
test('TETRA Demodulator Test', tetra_demod_test, timeout : 120)
test('TETRA Calls Test',     tetra_calls_test)
test('TETRA Activity Test',  tetra_activity_test)
test('TETRA Roam Test',      tetra_roam_test)
test('Log Store Test',       logstore_test)
test('TETRA Hunt Test',      tetra_hunt_test)
test('Startup Sound Test',   startup_sound_test)
test('TETRA Log Test',       tetra_log_test)
test('TETRA Focus Test',     tetra_focus_test)
test('DMR Receive Test',     dmr_rx_test)
test('DMR Trunk Test',      dmr_trunk_test)
test('NXDN Receive Test',    nxdn_rx_test)
test('P25 Receive Test',     p25_rx_test)
test('P25 Transmit Test',    p25_tx_test)
test('DMR Transmit Speech Test', dmr_tx_speech_test)
test('DMR Pulsed Transmit Test', dmr_pulse_test)
test('Fast Copy IDs Test',  fast_copy_ids_test)
test('Fast Copy Sweep Test', fast_copy_sweep_test)
test('Fast Copy CC Test',   fast_copy_cc_test)
test('Tone Scan Test',      tone_scan_test)
test('Scan Skip', scan_skip_test)
test('Scan Watch Test', scan_watch_test)
test('Scan Look Test', scan_look_test)
test('Scan Sweep Test', scan_sweep_test)
test('Frequency Step Test', freq_step_test)
test('Busy Lockout Test', busy_lockout_test)
test('Scan Found Test', scan_found_test)
test('Scan Zone Test', scan_zone_test)
test('Scan Resume Test', scan_resume_test)
test('AM Receive Test', am_receive_test)
test('Channel Edits AM Test', chedits_am_test)
test('DMR Talker Alias Test', dmr_alias_test)
test('D-STAR Receiver Test', dstar_rx_test)
test('YSF Receiver Test',    ysf_rx_test)
test('dPMR Receive Test',    dpmr_rx_test, timeout : 120) # ~40 s in Docker
test('dPMR Transmit Test',   dpmr_tx_test)
test('D-STAR and YSF Transmit Test', dv_tx_test)
test('D-STAR Reference Test', dstar_ref_test)
test('NXDN Scrambler Test',  nxdn_crypt_test)
test('NXDN Transmit Test',   nxdn_tx_test)
test('DMR Basic Privacy Test', dmr_bp_test)
test('DMR Hytera Basic Privacy Test', dmr_hbp_test)
test('Keyring Test',         keyring_test)
test('Channel List Keys Test', chlist_keys_test, depends : chlist_keys_image)
test('Channel List Hytera BP Test', chlist_hbp_test, depends : chlist_hbp_image)
test('Channel List YSF TX Test', chlist_ysftx_test, depends : chlist_ysftx_image)
test('Channel List NXDN96 Test', chlist_nxdn96_test, depends : chlist_nxdn96_image)
test('Channel List dPMR Test', chlist_dpmr_test, depends : chlist_dpmr_image)
test('Channel List Scan Test', chlist_scan_test, depends : chlist_scan_image)
test('Channel List Editor Test', chlist_edit_test,
     depends : [che_images['example'], che_images['ttc'], che_images['gmrs'],
                che_images['cps'], che_images['ids'], che_images['contacts_a'],
                che_images['contacts_b'], che_images['tetra_a'],
                che_images['tetra_b'], chlist_keys_image])
test('C62 Channel Store Test', chlist_store_c62_test)
test('AES Test', aes_test)
test('Crypt TX Test', crypt_tx_test)
test('P25 Voice Crypt Test', p25_voice_crypt_test)
test('Voice Squelch Test', vsc_test)
test('Codec2 Pool Test', codec2_pool_test)
test('C62 PA Curve Test', pa_curve_test)
test('BK4819 CTCSS Test', bk4819_ctcss_test)
test('C62 Radio Test',    radio_c62_test)
test('M17 Baseband Replay Test', m17_replay_test, timeout : 120) # ~40 s in CI with coverage

# TETRA receive chain on a synthetic cell: libtetra's signal generator,
# then the C62's demodulator and libtetra decoding it, clean and near the
# sensitivity limit (tests/platform/c62_tetra_host.c -q). Needs libtetra:
# the west workspace's checkout by default, else -Dlibtetra=<folder>.
fs = import('fs')
libtetra_dir = get_option('libtetra')
if libtetra_dir == ''
    libtetra_dir = fs.parent(meson.project_source_root()) / 'modules' / 'lib' / 'libtetra'
endif
if fs.exists(libtetra_dir / 'include' / 'tetra' / 'tetra.h')
    libtetra_src = run_command(find_program('python3'), '-c',
        'import pathlib, sys; print(chr(10).join(sorted(str(p) for p in pathlib.Path(sys.argv[1], "src").rglob("*.c") if "crypto" not in p.relative_to(sys.argv[1]).as_posix())))',
        libtetra_dir, check : true).stdout().strip().split('\n')
    libtetra_inc = include_directories(libtetra_dir / 'include', libtetra_dir / 'src')
    libm = meson.get_compiler('c').find_library('m', required : false)

    tetra_tmo_gen = executable('tetra_tmo_gen',
                               sources : [libtetra_dir / 'tools' / 'tetra_tmo_gen.c'] + libtetra_src,
                               include_directories : libtetra_inc,
                               c_args : ['-w'],
                               dependencies : libm)
    tetra_clip = custom_target('tetra_clip',
                               output  : 'tetra_clip.cs16',
                               command : [tetra_tmo_gen, '-n', '10', '-r', '48000',
                                          '-c', '302:2013:1', '@OUTPUT@'])
    c62_tetra_host = executable('c62_tetra_host',
                                sources : ['tests/platform/c62_tetra_host.c',
                                           'openrtx/src/protocols/TETRA/TetraDemod.c'] + libtetra_src,
                                include_directories : [libtetra_inc, include_directories('openrtx/include')],
                                c_args : ['-w'],
                                dependencies : libm)

    # Text messages and dispatch pings (TetraSds.h): headers only
    tetra_sds_test = executable('tetra_sds_test',
                                sources : ['tests/unit/tetra_sds.cpp'],
                                kwargs  : unit_test_opts + {
                                    'include_directories' : [linux_inc, libtetra_inc]})
    test('TETRA SDS Text Test', tetra_sds_test)

    # Clean: about 97 blocks/s and no bad frames. At 9 dB Es/N0, about
    # -91 dBm on a C62: about 90 blocks/s, no bad frames.
    test('TETRA Receive Chain Test', c62_tetra_host,
         args : ['-e', '-q', '-m', '90', '-M', '0.5', tetra_clip])
    test('TETRA Weak Signal Test', c62_tetra_host,
         args : ['-e', '-q', '-N', '9', '-m', '75', '-M', '2', tetra_clip])
else
    message('libtetra not found in ' + libtetra_dir + ': TETRA receive chain tests skipped (-Dlibtetra=<folder>)')
endif
