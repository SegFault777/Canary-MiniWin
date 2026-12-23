# SPDX-License-Identifier: GPL-3.0-only
# A CMake front end for MiniWin. build.sh stays the one description of the build (two targets, a Rust half, a packed kernel with a byte budget, disk images):
# these targets run it, so CMake, build.bat and a plain shell can never build different things. The images appear where build.sh puts them, in build*/ in
# the SOURCE folder, not in CMake's binary folder. On a Windows host everything runs inside WSL.
#
#   cmake -S . -B build-cmake
#   cmake --build build-cmake                      # the 32-bit images (= ./build.sh && tools/install_all.sh)
#   cmake --build build-cmake --target x86_64      # also: aarch64, check, host_tests, run, distclean
cmake_minimum_required(VERSION 3.16)
project(MiniWin VERSION 1.1.0 LANGUAGES NONE)       # no compiler is probed: build.sh picks its own

if(CMAKE_HOST_WIN32)
    set(MW_SHELL wsl.exe -e bash -lc)
else()
    set(MW_SHELL bash -c)
endif()

function(mw_target name what command)
    add_custom_target(${name} ${ARGN}
        COMMAND ${MW_SHELL} "${command}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "${what}"
        USES_TERMINAL VERBATIM)
endfunction()

mw_target(miniwin    "MiniWin: kernel and 32-bit images"  "./build.sh && tools/install_all.sh" ALL)
mw_target(x86_64     "MiniWin: x86-64 UEFI disk"          "BUILD=build-x86_64 tools/build_x86_64.sh")
mw_target(aarch64    "MiniWin: AArch64 UEFI disk"         "BUILD=build-aarch64 tools/build_aarch64.sh")
mw_target(check      "MiniWin: static checks"             "bash tools/test/check_headers.sh && python3 tools/test/check_docs.py && bash tools/test/check_version.sh && python3 tools/test/check_rust_abi.py")
mw_target(host_tests "MiniWin: host test suites"          "bash tools/test/run_host_all.sh")
mw_target(run        "MiniWin: boot in QEMU"              "qemu-system-i386 -drive file=build/os-image.img,format=raw")
mw_target(distclean  "MiniWin: delete the build folders"  "rm -rf build build-x86_64 build-aarch64 target")
add_dependencies(x86_64 miniwin)                    # the UEFI disks carry the volume (and icons) of the 32-bit image
add_dependencies(aarch64 miniwin)
add_dependencies(check miniwin)                     # check_headers needs a generated header
add_dependencies(run miniwin)
