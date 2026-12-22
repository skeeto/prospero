# ProsperoPlugin.cmake: build Prospero plugins, WebAssembly modules, with
# a clang that targets wasm32. See ../README.md.
#
#   prospero_add_plugin(NAME SOURCES src.c... [MANIFEST file.json]
#                       [FLAGS flag...] [NO_INSTALL])
#
# builds NAME.wasm in the current binary directory, as part of "all",
# and installs it into PROSPERO_PLUGINS_DIR unless NO_INSTALL. With
# CMAKE_BUILD_TYPE Debug or RelWithDebInfo it keeps its debug info.
#
# Cache variables:
#   PROSPERO_WASM_CC      clang that targets wasm32 (env PROSPERO_WASM_CC)
#   PROSPERO_WASM_LD      wasm-ld for it, if found (else clang's own search)
#   PROSPERO_PLUGINS_DIR  where install puts modules: by default the
#                         plugins folder beside the user's prospero.ini
include_guard(GLOBAL)
cmake_minimum_required(VERSION 3.21)

cmake_path(GET CMAKE_CURRENT_LIST_DIR PARENT_PATH _prospero_inc)
set(PROSPERO_PLUGIN_INCLUDE_DIR "${_prospero_inc}"
    CACHE INTERNAL "Directory of prospero.h")
unset(_prospero_inc)

if(NOT TARGET prospero_plugin_headers)
    add_library(prospero_plugin_headers INTERFACE)
    target_include_directories(prospero_plugin_headers
        INTERFACE "${PROSPERO_PLUGIN_INCLUDE_DIR}")
    add_library(prospero::plugin_headers ALIAS prospero_plugin_headers)
endif()


# The compiler: env PROSPERO_WASM_CC, else Homebrew's llvm (older Apple
# clangs have no wasm32 target), else LLVM's Windows installer, else PATH.
if(NOT PROSPERO_WASM_CC AND NOT "$ENV{PROSPERO_WASM_CC}" STREQUAL "")
    set(PROSPERO_WASM_CC "$ENV{PROSPERO_WASM_CC}" CACHE FILEPATH
        "clang that targets wasm32, for Prospero plugins")
endif()
find_program(PROSPERO_WASM_CC NAMES clang
    PATHS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin
          "$ENV{ProgramFiles}/LLVM/bin"
    NO_DEFAULT_PATH)
find_program(PROSPERO_WASM_CC
    NAMES clang clang-23 clang-22 clang-21 clang-20 clang-19 clang-18
    DOC "clang that targets wasm32, for Prospero plugins")

# wasm-ld, which clang runs to link: beside clang if it's there, else
# Homebrew's lld (not part of its llvm), else PATH. Passed as -fuse-ld,
# so the build needn't have it on PATH.
if(PROSPERO_WASM_CC)
    get_filename_component(_prospero_ccdir "${PROSPERO_WASM_CC}" DIRECTORY)
endif()
find_program(PROSPERO_WASM_LD NAMES wasm-ld
    HINTS ${_prospero_ccdir}
          /opt/homebrew/opt/lld/bin /usr/local/opt/lld/bin
    DOC "wasm-ld, for Prospero plugins (empty: clang finds its own)")
unset(_prospero_ccdir)


# The default PROSPERO_PLUGINS_DIR, as Prospero finds prospero.ini
# (config.cpp, cfgdefault): $XDG_CONFIG_HOME/prospero, else
# HOME/.config/prospero, where HOME on Windows falls back to USERPROFILE.
# On Windows, %APPDATA%\prospero is used instead while only it has a
# prospero.ini, or with no home at all. Empty if none is known.
function(_prospero_default_plugins_dir out)
    set(dir "")
    if(NOT "$ENV{XDG_CONFIG_HOME}" STREQUAL "")
        file(TO_CMAKE_PATH "$ENV{XDG_CONFIG_HOME}" base)
        set(dir "${base}/prospero")
    else()
        set(home "$ENV{HOME}")
        if(home STREQUAL "" AND CMAKE_HOST_WIN32)
            set(home "$ENV{USERPROFILE}")
        endif()
        set(old "")
        if(CMAKE_HOST_WIN32 AND NOT "$ENV{APPDATA}" STREQUAL "")
            file(TO_CMAKE_PATH "$ENV{APPDATA}" old)
            set(old "${old}/prospero")
        endif()
        if(home STREQUAL "")
            set(dir "${old}")
        else()
            file(TO_CMAKE_PATH "${home}" home)
            set(dir "${home}/.config/prospero")
            if(old AND NOT EXISTS "${dir}/prospero.ini"
                   AND EXISTS "${old}/prospero.ini"
                   AND NOT IS_DIRECTORY "${old}/prospero.ini")
                set(dir "${old}")
            endif()
        endif()
    endif()
    if(dir)
        set(dir "${dir}/plugins")
    endif()
    set(${out} "${dir}" PARENT_SCOPE)
endfunction()

if(NOT DEFINED PROSPERO_PLUGINS_DIR)
    _prospero_default_plugins_dir(_prospero_dir)
    set(PROSPERO_PLUGINS_DIR "${_prospero_dir}" CACHE PATH
        "Where install puts Prospero plugins (absolute: ignores the prefix)")
    unset(_prospero_dir)
endif()


# The flags, by build type, set in the caller's scope: the functions run
# in the scope of whoever calls them, which needn't see this file's
# variables. With debug info, linking ends with -O0: with any other -O,
# clang runs wasm-opt afterwards, if it finds it, which drops the line
# info. It changes nothing else, as what's linked is compiled already.
macro(_prospero_flags)
    string(TOUPPER "${CMAKE_BUILD_TYPE}" _PROSPERO_TYPE)
    set(_PROSPERO_CFLAGS  --target=wasm32 -O2 -Wall -Wextra)
    set(_PROSPERO_LDFLAGS --target=wasm32 -nostdlib -Wl,--no-entry)
    set(_PROSPERO_LDLAST  -O0)
    if(_PROSPERO_TYPE STREQUAL "DEBUG")
        set(_PROSPERO_CFLAGS --target=wasm32 -O0 -g -Wall -Wextra)
    elseif(_PROSPERO_TYPE STREQUAL "RELWITHDEBINFO")
        set(_PROSPERO_CFLAGS --target=wasm32 -O2 -g -Wall -Wextra)
    else()
        list(APPEND _PROSPERO_LDFLAGS -O2 -Wl,--strip-debug)
        set(_PROSPERO_LDLAST "")
    endif()
endmacro()

# Check once per compiler that it builds a module, or stop with a hint.
function(_prospero_check_cc)
    set(key "${PROSPERO_WASM_CC}|${PROSPERO_WASM_LD}")
    if(_PROSPERO_WASM_CC_OK STREQUAL key)
        return()
    endif()
    if(CMAKE_HOST_APPLE)
        set(hint "On macOS, Apple's clang comes without wasm-ld, and older "
                 "ones without the target: \"brew install llvm lld\", "
                 "which this finds by itself.")
    elseif(CMAKE_HOST_WIN32)
        set(hint "Install LLVM's own release, which includes wasm-ld.")
    else()
        set(hint "Install clang and lld (Debian and Ubuntu: "
                 "\"apt install clang lld\").")
    endif()
    string(JOIN "" hint ${hint})
    if(NOT PROSPERO_WASM_CC)
        message(FATAL_ERROR
            "Prospero plugins need a clang that targets wasm32, and none "
            "was found. ${hint} Or name one: -DPROSPERO_WASM_CC=PATH.")
    endif()

    _prospero_flags()
    set(dir "${CMAKE_BINARY_DIR}/CMakeFiles/ProsperoWasmCheck")
    file(MAKE_DIRECTORY "${dir}")
    file(WRITE "${dir}/check.c"
        "__attribute((export_name(\"f\"))) int f(int x) { return x + 1; }\n")
    set(ld "")
    if(PROSPERO_WASM_LD)
        set(ld "-fuse-ld=${PROSPERO_WASM_LD}")
    endif()
    file(REMOVE "${dir}/check.wasm")
    execute_process(
        COMMAND "${PROSPERO_WASM_CC}" ${_PROSPERO_CFLAGS} ${_PROSPERO_LDFLAGS}
                ${ld} ${_PROSPERO_LDLAST} -o "${dir}/check.wasm" "${dir}/check.c"
        WORKING_DIRECTORY "${dir}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE log
        ERROR_VARIABLE  log)
    if(NOT rc EQUAL 0 OR NOT EXISTS "${dir}/check.wasm")
        string(STRIP "${log}" log)
        message(FATAL_ERROR
            "PROSPERO_WASM_CC (${PROSPERO_WASM_CC}) cannot build a wasm32 "
            "module: it needs a clang with the WebAssembly target, and "
            "wasm-ld. ${hint} Then name it with -DPROSPERO_WASM_CC=PATH, "
            "or delete the cache to search again. It said:\n${log}")
    endif()
    message(STATUS "Prospero plugins: ${PROSPERO_WASM_CC}")
    set(_PROSPERO_WASM_CC_OK "${key}" CACHE INTERNAL "")
endfunction()


function(prospero_add_plugin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg
        "NO_INSTALL" "MANIFEST" "SOURCES;FLAGS")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "prospero_add_plugin(${name}): unknown ${arg_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT arg_SOURCES)
        message(FATAL_ERROR "prospero_add_plugin(${name}): no SOURCES")
    endif()
    _prospero_check_cc()
    _prospero_flags()

    # -I the header's directory, this directory, and each source's and
    # the manifest's: prospero_manifest's .incbin searches them.
    set(incs "${PROSPERO_PLUGIN_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    set(deps "")
    if(arg_MANIFEST)
        cmake_path(ABSOLUTE_PATH arg_MANIFEST NORMALIZE)
        cmake_path(GET arg_MANIFEST PARENT_PATH d)
        list(APPEND incs "${d}")
        list(APPEND deps "${arg_MANIFEST}")
    endif()
    set(srcs "")
    foreach(src IN LISTS arg_SOURCES)
        cmake_path(ABSOLUTE_PATH src NORMALIZE)
        cmake_path(GET src PARENT_PATH d)
        list(APPEND incs "${d}")
        list(APPEND srcs "${src}")
    endforeach()
    list(REMOVE_DUPLICATES incs)
    list(TRANSFORM incs PREPEND "-I")

    set(extra ${arg_FLAGS})
    if(extra)
        # FLAGS go to both steps: let each ignore the other's
        list(PREPEND extra -Qunused-arguments)
    endif()
    set(ld "")
    if(PROSPERO_WASM_LD)
        set(ld "-fuse-ld=${PROSPERO_WASM_LD}")
    endif()

    set(objdir "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${name}.wasm.dir")

    # Make goes by files alone, so the flags are in one, written only as
    # they change: another build type builds anew
    set(flags "${objdir}/flags.txt")
    set(now "${PROSPERO_WASM_CC};${_PROSPERO_CFLAGS};${incs};${extra}")
    string(APPEND now ";${_PROSPERO_LDFLAGS};${ld};${_PROSPERO_LDLAST}")
    set(was "")
    if(EXISTS "${flags}")
        file(READ "${flags}" was)
    endif()
    if(NOT "${was}" STREQUAL "${now}")
        file(WRITE "${flags}" "${now}")
    endif()

    set(objs "")
    set(i 0)
    foreach(src IN LISTS srcs)
        cmake_path(GET src FILENAME base)
        set(obj "${objdir}/${i}-${base}.o")
        add_custom_command(
            OUTPUT  "${obj}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${objdir}"
            COMMAND "${PROSPERO_WASM_CC}" ${_PROSPERO_CFLAGS} ${incs} ${extra}
                    -MD -MF "${obj}.d" -c -o "${obj}" "${src}"
            DEPENDS "${src}" ${deps} "${flags}"
            DEPFILE "${obj}.d"
            COMMENT "Compiling ${base} for Prospero plugin ${name}"
            VERBATIM)
        list(APPEND objs "${obj}")
        math(EXPR i "${i} + 1")
    endforeach()

    set(out "${CMAKE_CURRENT_BINARY_DIR}/${name}.wasm")
    add_custom_command(
        OUTPUT  "${out}"
        COMMAND "${PROSPERO_WASM_CC}" ${_PROSPERO_LDFLAGS} ${ld} ${extra}
                ${_PROSPERO_LDLAST} -o "${out}" ${objs}
        DEPENDS ${objs} "${flags}"
        COMMENT "Linking Prospero plugin ${name}.wasm"
        VERBATIM)
    add_custom_target(${name} ALL DEPENDS "${out}" SOURCES ${srcs} ${deps})
    set_target_properties(${name} PROPERTIES PROSPERO_WASM_FILE "${out}")

    if(NOT arg_NO_INSTALL)
        if(NOT PROSPERO_PLUGINS_DIR)
            message(WARNING "prospero_add_plugin(${name}): no "
                "PROSPERO_PLUGINS_DIR (no HOME, XDG_CONFIG_HOME or APPDATA), "
                "so no install rule")
        else()
            install(FILES "${out}" DESTINATION "${PROSPERO_PLUGINS_DIR}"
                    COMPONENT ${name})
        endif()
    endif()
endfunction()
