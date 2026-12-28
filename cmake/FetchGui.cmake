# GUI dependencies, each pinned by URL and SHA256, or taken from a local
# checkout under deps/<dir> when present (FetchContentBundled.cmake).
#
#   imgui     v1.93.0-docking, by commit tarball
#   md4c      v0.6.0
#   freetype  2.15.0
#   SDL3      3.4.18 (macOS and Linux only)
#
# With PROSPERO_DEPS=LOCAL, FreeType and SDL3 are the system's instead,
# as shared libraries: FreeType 2.14 and SDL3 3.4 or later, the oldest
# that Ubuntu 26.04 has. md4c stays fetched, since Prospero needs 0.6's
# admonitions, which no distribution has yet.
#
# Targets: md4c, freetype (or Freetype::Freetype), imgui (with its
# platform backends and the FreeType loader), and SDL3::SDL3-static (or
# SDL3::SDL3) on POSIX. For the phones' page (PhonePage.cmake) there is
# no SDL3, and imgui has just WebGL's backend. Third-party code
# keeps its own flags; consumers see its headers as system headers, so
# the core's warnings stay quiet about them.

include(FetchContent)
include(FetchContentBundled)
set(FETCHCONTENT_QUIET ON)

fetch_content_bundled(imgui imgui)
FetchContent_Declare(imgui
  URL https://github.com/ocornut/imgui/archive/b916186e66aa3c02b72c6ca17455516512ed8049.tar.gz
  URL_HASH SHA256=a8e9ed7adb544e2d528722e96a229272716fb9e220a4b9e2ceee5469d548f562
)

fetch_content_bundled(md4c md4c)
FetchContent_Declare(md4c
  URL https://github.com/mity/md4c/archive/refs/tags/v0.6.0.tar.gz
  URL_HASH SHA256=4d151298125a81da3b2efa2e0eed8bdb7a9318569804e4fa4d7a2375ab83ef70
  SOURCE_SUBDIR _none  # only md4c.c is wanted, not its CMake project
)

if(PROSPERO_DEPS STREQUAL "FETCH")
  # Savannah sometimes answers 504, so SourceForge's copy, the same file,
  # is tried next.
  fetch_content_bundled(freetype freetype)
  FetchContent_Declare(freetype
    URL https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.xz
        https://downloads.sourceforge.net/project/freetype/freetype2/2.15.0/freetype-2.15.0.tar.xz
    URL_HASH SHA256=93cd47eb719c325107f2d3cf087d06299e944c3b48a40b55537302304dea1dd5
    SYSTEM
  )
endif()

FetchContent_MakeAvailable(imgui md4c)

add_library(md4c STATIC ${md4c_SOURCE_DIR}/src/md4c.c)
target_include_directories(md4c SYSTEM PUBLIC ${md4c_SOURCE_DIR}/src)
target_compile_definitions(md4c PUBLIC MD4C_USE_UTF8)

if(PROSPERO_DEPS STREQUAL "FETCH")
  # FreeType without optional codecs: the fonts are embedded TrueType.
  set(FT_DISABLE_ZLIB     ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_BZIP2    ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_PNG      ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_BROTLI   ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_HVF      ON CACHE BOOL "" FORCE)
  set(SKIP_INSTALL_ALL    ON CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS_SAVE ${BUILD_SHARED_LIBS})
  set(BUILD_SHARED_LIBS OFF)
  FetchContent_MakeAvailable(freetype)
  set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_SAVE})
  set(prospero_freetype freetype)
else()
  find_package(Freetype 2.14 REQUIRED)
  message(STATUS "freetype: system ${FREETYPE_VERSION_STRING}")
  set(prospero_freetype Freetype::Freetype)
endif()

if(EMSCRIPTEN)
  set(prospero_sdl3)
elseif(NOT WIN32 AND PROSPERO_DEPS STREQUAL "FETCH")
  fetch_content_bundled(SDL3 sdl3)
  # A fix of its own to the macOS clipboard, downloaded or bundled, for
  # macOS alone: only it compiles that file, and elsewhere a bundled
  # deps/sdl3 may be read-only (the container builds mount it so)
  set(prospero_sdl3_patch)
  if(APPLE)
    set(prospero_sdl3_patch
      PATCH_COMMAND ${CMAKE_COMMAND} -DSRC=<SOURCE_DIR>
                    -P ${CMAKE_CURRENT_LIST_DIR}/patches/sdl3-clipboard.cmake)
  endif()
  FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
    URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
    ${prospero_sdl3_patch}
    SYSTEM
  )
  if(APPLE AND FETCHCONTENT_SOURCE_DIR_SDL3)
    execute_process(
      COMMAND ${CMAKE_COMMAND} -DSRC=${FETCHCONTENT_SOURCE_DIR_SDL3}
              -P ${CMAKE_CURRENT_LIST_DIR}/patches/sdl3-clipboard.cmake
      COMMAND_ERROR_IS_FATAL ANY)
  endif()
  # Video and events only, and the tray icon of a GUI kept running in the
  # background. X11, Wayland, GL and the Linux tray's libraries
  # (appindicator, GTK) stay dlopened, so one Linux binary still runs
  # headless where no display libraries exist.
  set(SDL_SHARED        OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC        ON  CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY  OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS         OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES      OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL       OFF CACHE BOOL "" FORCE)
  set(SDL_AUDIO         OFF CACHE BOOL "" FORCE)
  set(SDL_GPU           OFF CACHE BOOL "" FORCE)
  set(SDL_RENDER        OFF CACHE BOOL "" FORCE)
  set(SDL_CAMERA        OFF CACHE BOOL "" FORCE)
  set(SDL_JOYSTICK      OFF CACHE BOOL "" FORCE)
  set(SDL_HAPTIC        OFF CACHE BOOL "" FORCE)
  set(SDL_HIDAPI        OFF CACHE BOOL "" FORCE)
  set(SDL_POWER         OFF CACHE BOOL "" FORCE)
  set(SDL_SENSOR        OFF CACHE BOOL "" FORCE)
  set(SDL_TRAY          ON  CACHE BOOL "" FORCE)
  set(SDL_VULKAN        OFF CACHE BOOL "" FORCE)
  set(SDL_KMSDRM        OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(SDL3)
  set(prospero_sdl3 SDL3::SDL3-static)
elseif(NOT WIN32)
  find_package(SDL3 3.4 REQUIRED CONFIG COMPONENTS SDL3-shared)
  message(STATUS "SDL3: system ${SDL3_VERSION}")
  set(prospero_sdl3 SDL3::SDL3)
endif()

set(IMGUI ${imgui_SOURCE_DIR})

# Word wrap breaks ASCII text only at blanks. Dear ImGui also breaks
# after .,;!?" when a letter follows, which splits quoted words, paths
# and URLs in the compose box. Its classifier tables are static, so the
# build compiles a copy of imgui_draw.cpp without that line, made at
# configure time from whichever source is in use, fetched or deps/.
# CJK's 、 and 。 stay breakable.
set(imgui_wrap_from
  "ImTextClassifierSetCharClassFromStr(g_CharClassifierIsSeparator_0000_007f, 0, 128, ImWcharClass_Punct, \".,;!?\\\"\");")
file(READ ${IMGUI}/imgui_draw.cpp imgui_draw_text)
string(FIND "${imgui_draw_text}" "${imgui_wrap_from}" imgui_wrap_at)
if(imgui_wrap_at LESS 0)
  message(FATAL_ERROR "imgui_draw.cpp: the ASCII word-wrap punctuation line "
                      "has changed; update the patch in FetchGui.cmake")
endif()
string(REPLACE "${imgui_wrap_from}" "// prospero: ASCII breaks at blanks only"
       imgui_draw_text "${imgui_draw_text}")
set(imgui_draw_patched ${CMAKE_CURRENT_BINARY_DIR}/imgui-patched/imgui_draw.cpp)
file(WRITE ${imgui_draw_patched}.new "${imgui_draw_text}")
file(COPY_FILE ${imgui_draw_patched}.new ${imgui_draw_patched} ONLY_IF_DIFFERENT)
file(REMOVE ${imgui_draw_patched}.new)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${IMGUI}/imgui_draw.cpp)

# Accessibility: InputTextEx applies the edits an assistive tool queued
# for the active field, and tells where each field drew its text
# (src/imgui_a11y.h). A copy of imgui_widgets.cpp has the calls spliced
# in, made at configure time as imgui_draw.cpp's is. Each anchor must
# appear exactly once.
function(imgui_splice var anchor code what)
  string(FIND "${${var}}" "${anchor}" first)
  string(FIND "${${var}}" "${anchor}" last REVERSE)
  if(first LESS 0 OR NOT first EQUAL last)
    message(FATAL_ERROR "imgui_widgets.cpp: ${what} has changed; "
                        "update the accessibility patch in FetchGui.cmake")
  endif()
  string(REPLACE "${anchor}" "${code}${anchor}" text "${${var}}")
  set(${var} "${text}" PARENT_SCOPE)
endfunction()
file(READ ${IMGUI}/imgui_widgets.cpp imgui_widgets_text)
imgui_splice(imgui_widgets_text
  "bool ImGui::InputTextEx("
  "#include \"${PROJECT_SOURCE_DIR}/src/imgui_a11y.h\"  // prospero\n\n"
  "InputTextEx's definition")
imgui_splice(imgui_widgets_text
  "        // Update render selection flag after events have been handled"
  "        if (g.TestEngineHookItems && !is_readonly)  // prospero\n            prospero_axinput(g, state, id, callback, callback_user_data);\n\n"
  "the comment after InputTextEx's paste")
# Selected text in a field takes the theme's selection_text color, as
# selected text elsewhere does (src/imgui_a11y.h, prospero_seldraw).
imgui_splice(imgui_widgets_text
  "    // Render blinking cursor"
  "    if (render_selection)  // prospero\n        prospero_seldraw(g, state, draw_window->DrawList, line_index, buf_display, buf_display_end,\n                         line_visible_n0, line_visible_n1, draw_pos - draw_scroll, clip_rect,\n                         is_multiline, render_cursor);\n\n"
  "the comment before InputTextEx's caret")
# Misspelled words in the Prompt get a wavy underline (src/imgui_a11y.h,
# prospero_spelldraw), over a selection, under a composition.
imgui_splice(imgui_widgets_text
  "    // Render blinking cursor"
  "    if (is_multiline)  // prospero\n        prospero_spelldraw(g, state, id, draw_window->DrawList, line_index, buf_display,\n                           buf_display_end, line_visible_n0, line_visible_n1,\n                           draw_pos - draw_scroll, clip_rect, is_displaying_hint);\n\n"
  "the comment before InputTextEx's caret")
imgui_splice(imgui_widgets_text
  "    // Render blinking cursor"
  "    if (g.TestEngineHookItems)  // prospero\n        prospero_axdraw(g, state, id, flags, is_password, hint, buf_display, buf_display_end,\n                        draw_pos - draw_scroll, clip_rect, wrap_width);\n\n"
  "the comment before InputTextEx's caret")
# An input method's composition (src/ime.cpp) is drawn over the active
# field, its caret hidden meanwhile, and the IME's position moved to it.
imgui_splice(imgui_widgets_text
  "    // Render blinking cursor"
  "    ImVec2 prospero_imepos;  // prospero\n    bool prospero_composing = render_cursor && g.ActiveId == id && !is_readonly && !is_password &&\n        prospero_axpreedit(g, state, id, line_index, buf_display, buf_display_end,\n                           draw_pos - draw_scroll, cursor_offset, clip_rect, is_displaying_hint,\n                           &prospero_imepos);\n\n"
  "the comment before InputTextEx's caret")
imgui_splice(imgui_widgets_text
  "        if (cursor_is_visible && cursor_screen_rect.Overlaps(clip_rect))"
  "        cursor_is_visible = cursor_is_visible && !prospero_composing;  // prospero\n"
  "InputTextEx's caret drawing")
imgui_splice(imgui_widgets_text
  "    if (is_password && !is_displaying_hint)\n        PopPasswordFont();"
  "    if (prospero_composing)  // prospero\n        g.PlatformImeData.InputPos = prospero_imepos;\n\n"
  "InputTextEx's password font pop after the caret")
# A double-click selects a word as the transcript's, and a drag from it
# or a triple-click extends the selection by words or lines
# (src/imgui_a11y.h, prospero_dragunit).
imgui_splice(imgui_widgets_text
  "        if (state->SelectedAllMouseLock && !io.MouseDown[0])"
  "        prospero_dragunit(g, state, id, hovered, mouse_x, mouse_y);  // prospero\n"
  "InputTextEx's mouse-lock release after its drag")
# A combo box tells its label, value and state, which BeginCombo, unlike
# other widgets, never gives ImGui's item info.
imgui_splice(imgui_widgets_text
  "    // Render shape\n    const ImU32 frame_col = GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);"
  "    if (g.TestEngineHookItems)  // prospero\n        prospero_axcombo(id, label, preview_value, popup_open);\n\n"
  "BeginCombo's shape")
# A press on an open menu's header in the menu bar no longer closes the
# menu: a release over the header does, as Win32's and macOS's menus
# close, and a press dragged into the menu picks an item there. Enter
# or Space on a header still toggles it at once.
imgui_splice(imgui_widgets_text
  "bool ImGui::BeginMenuEx("
  "static ImGuiID prospero_menuclose;  // prospero: the header pressed while open\n\n"
  "BeginMenuEx's definition")
imgui_splice(imgui_widgets_text
  "        if (menu_is_open && pressed && menuset_is_open) // Click an open menu again to close it"
  [==[        // prospero: an open menu closes on the release over its header
        if (pressed && menu_is_open && menuset_is_open && IsMouseClicked(ImGuiMouseButton_Left))
        {
            prospero_menuclose = id;
            pressed = false;
        }
        else if (prospero_menuclose == id && (!menu_is_open || !IsMouseDown(ImGuiMouseButton_Left)))
        {
            pressed = menu_is_open && IsMouseReleased(ImGuiMouseButton_Left) &&
                      IsMouseHoveringRect(g.LastItemData.Rect.Min, g.LastItemData.Rect.Max);
            prospero_menuclose = 0;
        }
]==]
  "BeginMenuEx's close on a click of an open header")
# A pasted tab is kept in a multiline field, and becomes a space in a
# single-line one, as a pasted newline does there. ImGui drops it unless
# the field takes the Tab key as input, which none does but the prompt
# with a picker open. The Tab key itself still moves between fields.
imgui_splice(imgui_widgets_text
  "    // Filter non-printable (NB: isprint"
  "    if (c == '\\t' && input_source_is_clipboard && (flags & ImGuiInputTextFlags_Multiline) == 0)  // prospero\n        c = *p_char = ' ';\n\n"
  "InputTextFilterCharacter's control-character filter")
imgui_splice(imgui_widgets_text
  "        if (!pass)"
  "        pass |= (c == '\\t') && input_source_is_clipboard;  // prospero\n"
  "InputTextFilterCharacter's control-character pass")
set(imgui_widgets_patched ${CMAKE_CURRENT_BINARY_DIR}/imgui-patched/imgui_widgets.cpp)
file(WRITE ${imgui_widgets_patched}.new "${imgui_widgets_text}")
file(COPY_FILE ${imgui_widgets_patched}.new ${imgui_widgets_patched} ONLY_IF_DIFFERENT)
file(REMOVE ${imgui_widgets_patched}.new)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${IMGUI}/imgui_widgets.cpp)

# The FreeType loader shares one FT_Face among a font's sizes, and
# switched the face to a bake's size only when the bake's pointer
# differed from the last it used. ImGui packs its bake pool after
# discarding unused sizes (after a zoom), moving a live bake to an
# address the loader remembers, so its new glyphs were rasterized at
# another size: scattered letters too large, or empty (issue #77). The
# copy checks the face's active size instead.
file(READ ${IMGUI}/misc/freetype/imgui_freetype.cpp imgui_freetype_text)
function(imgui_ft_replace from to what)
  string(FIND "${imgui_freetype_text}" "${from}" first)
  string(FIND "${imgui_freetype_text}" "${from}" last REVERSE)
  if(first LESS 0 OR NOT first EQUAL last)
    message(FATAL_ERROR "imgui_freetype.cpp: ${what} has changed; "
                        "update the size patch in FetchGui.cmake")
  endif()
  string(REPLACE "${from}" "${to}" text "${imgui_freetype_text}")
  set(imgui_freetype_text "${text}" PARENT_SCOPE)
endfunction()
imgui_ft_replace("#include \"imgui_freetype.h\""
  "#include \"misc/freetype/imgui_freetype.h\""
  "the include of imgui_freetype.h")
imgui_ft_replace([==[    if (bd_font_data->BakedLastActivated != baked) // <-- could use id
    {
        // Activate current size
        ImGui_ImplFreeType_FontSrcBakedData* bd_baked_data = (ImGui_ImplFreeType_FontSrcBakedData*)loader_data_for_baked_src;
        FT_Activate_Size(bd_baked_data->FtSize);
        bd_font_data->BakedLastActivated = baked;
    }]==]
  [==[    // prospero: by the face's active size, not the bake's address, which
    // ImGui reuses when it packs its bake pool (issue #77)
    ImGui_ImplFreeType_FontSrcBakedData* bd_baked_data = (ImGui_ImplFreeType_FontSrcBakedData*)loader_data_for_baked_src;
    if (bd_font_data->FtFace->size != bd_baked_data->FtSize)
        FT_Activate_Size(bd_baked_data->FtSize);]==]
  "FontBakedLoadGlyph's size activation")
set(imgui_freetype_patched ${CMAKE_CURRENT_BINARY_DIR}/imgui-patched/imgui_freetype.cpp)
file(WRITE ${imgui_freetype_patched}.new "${imgui_freetype_text}")
file(COPY_FILE ${imgui_freetype_patched}.new ${imgui_freetype_patched} ONLY_IF_DIFFERENT)
file(REMOVE ${imgui_freetype_patched}.new)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${IMGUI}/misc/freetype/imgui_freetype.cpp)

# ImGui scrolls nothing while Ctrl is held, which on macOS is Cmd. There
# the wheel doesn't zoom (menukeys in ui.cpp), and a scroll goes on
# through Cmd+Tab, as in other apps.
set(imgui_wheel_from "    if (g.IO.KeyCtrl)\n        return;\n\n    // Mouse wheel scrolling\n")
file(READ ${IMGUI}/imgui.cpp imgui_core_text)
string(FIND "${imgui_core_text}" "${imgui_wheel_from}" imgui_wheel_first)
string(FIND "${imgui_core_text}" "${imgui_wheel_from}" imgui_wheel_last REVERSE)
if(imgui_wheel_first LESS 0 OR NOT imgui_wheel_first EQUAL imgui_wheel_last)
  message(FATAL_ERROR "imgui.cpp: UpdateMouseWheel's test of Ctrl has "
                      "changed; update the wheel patch in FetchGui.cmake")
endif()
string(REPLACE "${imgui_wheel_from}"
  "    if (g.IO.KeyCtrl && !g.IO.ConfigMacOSXBehaviors)  // prospero\n        return;\n\n    // Mouse wheel scrolling\n"
  imgui_core_text "${imgui_core_text}")
set(imgui_core_patched ${CMAKE_CURRENT_BINARY_DIR}/imgui-patched/imgui.cpp)
file(WRITE ${imgui_core_patched}.new "${imgui_core_text}")
file(COPY_FILE ${imgui_core_patched}.new ${imgui_core_patched} ONLY_IF_DIFFERENT)
file(REMOVE ${imgui_core_patched}.new)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${IMGUI}/imgui.cpp)

add_library(imgui STATIC
  ${imgui_core_patched}
  ${IMGUI}/imgui_demo.cpp
  ${imgui_draw_patched}
  ${IMGUI}/imgui_tables.cpp
  ${imgui_widgets_patched}
  ${imgui_freetype_patched}
)
target_include_directories(imgui SYSTEM PUBLIC ${IMGUI} ${IMGUI}/backends)
target_compile_definitions(imgui PUBLIC
  IMGUI_USER_CONFIG="${PROJECT_SOURCE_DIR}/src/imconfig.h"
)
target_compile_options(imgui PRIVATE
  $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti -fno-threadsafe-statics>
)
target_link_libraries(imgui PUBLIC ${prospero_freetype})
if(WIN32)
  target_sources(imgui PRIVATE
    ${IMGUI}/backends/imgui_impl_win32.cpp
    ${IMGUI}/backends/imgui_impl_dx11.cpp
  )
  target_link_libraries(imgui PUBLIC
    d3d11 dxgi d3dcompiler dwmapi imm32 user32 gdi32 shell32
  )
elseif(EMSCRIPTEN)
  target_sources(imgui PRIVATE ${IMGUI}/backends/imgui_impl_opengl3.cpp)
  target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
else()
  target_sources(imgui PRIVATE
    ${IMGUI}/backends/imgui_impl_sdl3.cpp
    ${IMGUI}/backends/imgui_impl_opengl3.cpp
  )
  target_link_libraries(imgui PUBLIC ${prospero_sdl3})
endif()
