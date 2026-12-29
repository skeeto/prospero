# Prospero plugins: the ABI header and prospero_add_plugin, for building
# WebAssembly plugins with CMake (see README.md). This project stands
# alone: it never configures Prospero itself, so a plugin's project can
# fetch it with FetchContent and SOURCE_SUBDIR plugins.
#
# It compiles no C of its own (LANGUAGES NONE): plugins are built by a
# clang that targets wasm32 (PROSPERO_WASM_CC), never by the project's
# own compiler.
cmake_minimum_required(VERSION 3.21)
project(prospero_plugins LANGUAGES NONE)

include("${CMAKE_CURRENT_LIST_DIR}/cmake/ProsperoPlugin.cmake")

option(PROSPERO_PLUGIN_EXAMPLES
       "Build the example plugins (nogrep, audit, brave, github, outline, ntfy, watch, checkpoint, inbox, mail)"
       ${PROJECT_IS_TOP_LEVEL})

if(PROSPERO_PLUGIN_EXAMPLES)
    foreach(name IN ITEMS nogrep audit brave github outline ntfy watch checkpoint inbox mail)
        prospero_add_plugin(${name}
            SOURCES  examples/${name}.c
            MANIFEST examples/${name}.json)
    endforeach()
endif()
