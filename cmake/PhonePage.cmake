# The page for phones: the transcript with its asks as a WebAssembly
# program (src/main_web.cpp) and the files around it (assets/phone),
# packed as prospero-phone-VERSION.zip, which a native build then has
# inside (PROSPERO_PHONE and PROSPERO_PHONE_ZIP in CMakeLists.txt).
# Emscripten's build of this tree is this and nothing else:
#
#   $ emcmake cmake -B build-phone && cmake --build build-phone
#
# The libraries are those of the window, at the same versions, but for
# SDL3, and come from the same places.

# Not -O3 either way: it gains the page nothing that shows, and -Os, a
# fourteenth smaller to load, may cost it frames
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

set(PROSPERO_DEPS FETCH)
include(FetchGui)
# Of these only the headers: the page reaches nothing of what they do
include(FetchWuffs)
include(FetchSwashm)
include(FetchAriel)
set_target_properties(wuffs swashm ariel PROPERTIES EXCLUDE_FROM_ALL ON)
# The same page wherever it is built: imgui's asserts name their files
target_compile_options(imgui PUBLIC
  -ffile-prefix-map=${imgui_SOURCE_DIR}=imgui -ffile-prefix-map=${CMAKE_BINARY_DIR}=.)

add_executable(prospero_phone src/main_web.cpp)
set_target_properties(prospero_phone PROPERTIES OUTPUT_NAME prospero)
target_compile_definitions(prospero_phone PRIVATE PROSPERO_GUI=1 PROSPERO_PHONEPAGE=1)
target_include_directories(prospero_phone SYSTEM PRIVATE
  $<TARGET_PROPERTY:ariel,INTERFACE_INCLUDE_DIRECTORIES>
  $<TARGET_PROPERTY:swashm,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(prospero_phone PRIVATE prospero_core_flags imgui md4c)
target_link_options(prospero_phone PRIVATE
  # A function that makes the program, given the canvas and the memory,
  # which core.js makes, with as high a maximum as the phone will promise
  -sMODULARIZE=1 -sEXPORT_NAME=Prospero --no-entry
  -sENVIRONMENT=web,worker -sEXPORTED_RUNTIME_METHODS=HEAPU8
  -sIMPORTED_MEMORY=1 -sALLOW_MEMORY_GROWTH=1
  -sINITIAL_MEMORY=64MB -sMAXIMUM_MEMORY=512MB
  # The stack below everything else, so that running out of it traps
  -sSTACK_SIZE=2MB -Wl,--stack-first
  -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2
  # No files, no end, and nothing the page's content policy forbids
  -sFILESYSTEM=0 -sEXIT_RUNTIME=0 -sDYNAMIC_EXECUTION=0)

# The licenses of what Emscripten links into it go along
set(prospero_phone_licenses
  LICENSES/emscripten.txt=${EMSCRIPTEN_ROOT_PATH}/LICENSE
  LICENSES/emscripten-musl.txt=${EMSCRIPTEN_ROOT_PATH}/system/lib/libc/musl/COPYRIGHT
  LICENSES/emscripten-compiler-rt.txt=${EMSCRIPTEN_ROOT_PATH}/system/lib/compiler-rt/LICENSE.TXT)

# Emscripten itself needs a Python, so there is one
find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB prospero_phone_files CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/assets/phone/*)
set(prospero_phone_zip ${CMAKE_BINARY_DIR}/prospero-phone-${PROJECT_VERSION}.zip)
add_custom_command(OUTPUT ${prospero_phone_zip}
  COMMAND Python3::Interpreter -I ${PROJECT_SOURCE_DIR}/tools/phonezip.py ${prospero_phone_zip}
          ${prospero_phone_files} icon.png=${PROJECT_SOURCE_DIR}/assets/prospero.png
          $<TARGET_FILE:prospero_phone> $<TARGET_FILE_DIR:prospero_phone>/prospero.wasm
          ${prospero_phone_licenses}
  DEPENDS prospero_phone ${prospero_phone_files} ${PROJECT_SOURCE_DIR}/assets/prospero.png
          ${PROJECT_SOURCE_DIR}/tools/phonezip.py
  VERBATIM)
add_custom_target(prospero_phone_zip ALL DEPENDS ${prospero_phone_zip})
