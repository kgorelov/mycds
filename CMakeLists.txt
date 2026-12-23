cmake_minimum_required(VERSION 3.20)
project(mycds VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)

# 1. libcdio and libcurl
pkg_check_modules(LIBCDIO REQUIRED IMPORTED_TARGET libcdio)
pkg_check_modules(LIBCURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(SNDFILE QUIET IMPORTED_TARGET sndfile)
pkg_check_modules(GDK_PIXBUF QUIET IMPORTED_TARGET gdk-pixbuf-2.0)

# 2. libMirage (from external/cdemu/libmirage submodule)
list(APPEND CMAKE_MODULE_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/cdemu/libmirage/cmake"
)

set(GTKDOC_ENABLED OFF CACHE BOOL "Disable gtk-doc for libMirage" FORCE)
set(INTROSPECTION_ENABLED OFF CACHE BOOL "Disable GObject Introspection for libMirage" FORCE)
set(VAPI_ENABLED OFF CACHE BOOL "Disable Vala API for libMirage" FORCE)
set(POST_INSTALL_HOOKS OFF CACHE BOOL "Disable post-install hooks for libMirage" FORCE)

# Configure libMirage plugin output path so plugins load directly from the build tree
set(CMAKE_INSTALL_LIBDIR "${CMAKE_BINARY_DIR}/lib" CACHE PATH "Library directory" FORCE)
set(MIRAGE_BUILD_PLUGIN_DIR "${CMAKE_BINARY_DIR}/lib/libmirage-3.3")
set(SAVED_CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${MIRAGE_BUILD_PLUGIN_DIR}")

add_subdirectory(external/cdemu/libmirage)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${SAVED_CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
set_target_properties(mirage PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

# 3. SDL3 and OpenGL
find_package(OpenGL REQUIRED)

find_package(SDL3 QUIET)
if(NOT SDL3_FOUND)
    include(FetchContent)
    set(SDL_AUDIO ON CACHE BOOL "Enable SDL3 Audio" FORCE)
    set(SDL_VIDEO ON CACHE BOOL "Enable SDL3 Video" FORCE)
    set(SDL_UNIX_CONSOLE_BUILD OFF CACHE BOOL "Allow console-only SDL3 build" FORCE)
    set(SDL_OPENGL ON CACHE BOOL "Enable SDL3 OpenGL support" FORCE)
    set(SDL_RENDER OFF CACHE BOOL "Disable SDL3 Render" FORCE)
    set(SDL_GPU OFF CACHE BOOL "Disable SDL3 GPU" FORCE)
    set(SDL_CAMERA OFF CACHE BOOL "Disable SDL3 Camera" FORCE)
    set(SDL_JOYSTICK OFF CACHE BOOL "Disable SDL3 Joystick" FORCE)
    set(SDL_HAPTIC OFF CACHE BOOL "Disable SDL3 Haptic" FORCE)
    set(SDL_HIDAPI OFF CACHE BOOL "Disable SDL3 HIDAPI" FORCE)
    set(SDL_POWER OFF CACHE BOOL "Disable SDL3 Power" FORCE)
    set(SDL_SENSOR OFF CACHE BOOL "Disable SDL3 Sensor" FORCE)
    set(SDL_DIALOG OFF CACHE BOOL "Disable SDL3 Dialog" FORCE)
    set(SDL_TRAY OFF CACHE BOOL "Disable SDL3 Tray" FORCE)
    set(SDL_SHARED ON CACHE BOOL "Build SDL3 shared library" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "Disable SDL3 static library" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "Disable SDL3 test library" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "Disable SDL3 tests" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "Disable SDL3 examples" FORCE)

    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.18
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3)
endif()

# 4. Dear ImGui
add_library(imgui STATIC
    external/imgui/imgui.cpp
    external/imgui/imgui_demo.cpp
    external/imgui/imgui_draw.cpp
    external/imgui/imgui_tables.cpp
    external/imgui/imgui_widgets.cpp
    external/imgui/backends/imgui_impl_sdl3.cpp
    external/imgui/backends/imgui_impl_opengl3.cpp
)

target_include_directories(imgui PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui/backends"
)

target_link_libraries(imgui PUBLIC
    SDL3::SDL3
    OpenGL::GL
    ${CMAKE_DL_LIBS}
)

# 4. Core library
add_library(mycds_core STATIC
    src/audio/audio_output.cpp
    src/cli/command_loop.cpp
    src/inspect.cpp
    src/library/disc_enrichment.cpp
    src/library/disc_identity.cpp
    src/library/disc_importer.cpp
    src/library/http_client.cpp
    src/library/image_codec.cpp
    src/library/library_json.cpp
    src/library/library_manager.cpp
    src/library/library_metadata_cache.cpp
    src/library/local_library.cpp
    src/library/mock_library.cpp
    src/metadata/cddb_disc_id.cpp
    src/metadata/cddb_provider.cpp
    src/metadata/metadata_matcher.cpp
    src/metadata/metadata_store.cpp
    src/metadata/metadata_workflow.cpp
    src/playback/playback_controller.cpp
    src/source/cue_parser.cpp
    src/source/cue_image_source.cpp
    src/source/local_file_stream.cpp
    src/source/sndfile_stream.cpp
    src/source/toc_parser.cpp
    src/source/toc_image_source.cpp
    src/source/image_source.cpp
    src/source/physical_cd_source.cpp
)

if(TARGET image-toc)
    add_dependencies(mycds_core image-toc)
endif()

target_include_directories(mycds_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_options(mycds_core PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(mycds_core PUBLIC
    PkgConfig::LIBCDIO
    PkgConfig::LIBCURL
    mirage
    SDL3::SDL3
)

if(TARGET PkgConfig::SNDFILE)
    target_compile_definitions(mycds_core PUBLIC MYCDS_HAVE_SNDFILE=1)
    target_link_libraries(mycds_core PUBLIC PkgConfig::SNDFILE)
endif()

if(TARGET PkgConfig::GDK_PIXBUF)
    target_compile_definitions(mycds_core PUBLIC MYCDS_HAVE_GDK_PIXBUF=1)
    target_link_libraries(mycds_core PUBLIC PkgConfig::GDK_PIXBUF)
endif()

# 5. Main executable
add_executable(cdplayer
    src/main.cpp
)

target_compile_options(cdplayer PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(cdplayer PRIVATE
    mycds_core
)

# 6. GUI executable
add_executable(mycds
    src/gui/app/font_manager.cpp
    src/gui/app/gui_application.cpp
    src/gui/app/input_shortcuts.cpp
    src/gui/artwork_draw.cpp
    src/gui/artwork_texture_cache.cpp
    src/gui/cd_brushed_metal.cpp
    src/gui/cd_controls_widget.cpp
    src/gui/cd_cover_widget.cpp
    src/gui/cd_display_model.cpp
    src/gui/cd_display_widget.cpp
    src/gui/cd_eject_menu_widget.cpp
    src/gui/cd_layout.cpp
    src/gui/cd_playlist_widget.cpp
    src/gui/cd_ui_style.cpp
    src/gui/cd_volume_meter_widget.cpp
    src/gui/eject_menu_state.cpp
    src/gui/engine/engine_registry.cpp
    src/gui/engine/hifi/hifi_rack_engine.cpp
    src/gui/screens/about_screen.cpp
    src/gui/screens/cd_load_screen.cpp
    src/gui/screens/disk_info_screen.cpp
    src/gui/screens/eject_menu_common.cpp
    src/gui/screens/image_file_screen.cpp
    src/gui/screens/library_screen.cpp
    src/gui/screens/settings_screen.cpp
    src/gui/state/gui_session_state.cpp
    src/gui/state/json_kv.cpp
    src/gui/theme/theme_loader.cpp
    src/gui/theme/theme_registry.cpp
    src/gui/main.cpp
)

target_compile_options(mycds PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(mycds PRIVATE
    mycds_core
    imgui
    OpenGL::GL
)

# 7. Unit tests
enable_testing()
find_package(GTest QUIET)
if(GTest_FOUND)
    add_executable(cue_support_tests
        tests/cue_support_tests.cpp
    )
    target_compile_options(cue_support_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(cue_support_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME cue_support_tests COMMAND cue_support_tests)

    add_executable(cddb_metadata_tests
        tests/cddb_metadata_tests.cpp
    )
    target_compile_options(cddb_metadata_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(cddb_metadata_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME cddb_metadata_tests COMMAND cddb_metadata_tests)

    add_executable(library_phase1_tests
        tests/library_phase1_tests.cpp
    )
    target_compile_options(library_phase1_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(library_phase1_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME library_phase1_tests COMMAND library_phase1_tests)

    add_executable(library_phase2_tests
        tests/library_phase2_tests.cpp
    )
    target_compile_options(library_phase2_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(library_phase2_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME library_phase2_tests COMMAND library_phase2_tests)

    add_executable(library_phase3_tests
        tests/library_phase3_tests.cpp
    )
    target_compile_options(library_phase3_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(library_phase3_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    if(TARGET PkgConfig::SNDFILE)
        target_compile_definitions(library_phase3_tests PRIVATE MYCDS_HAVE_SNDFILE=1)
        target_link_libraries(library_phase3_tests PRIVATE PkgConfig::SNDFILE)
    endif()
    add_test(NAME library_phase3_tests COMMAND library_phase3_tests)

    add_executable(library_phase4_tests
        tests/library_phase4_tests.cpp
    )
    target_compile_options(library_phase4_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(library_phase4_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME library_phase4_tests COMMAND library_phase4_tests)

    add_executable(library_phase5_tests
        tests/library_phase5_tests.cpp
    )
    target_compile_options(library_phase5_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(library_phase5_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME library_phase5_tests COMMAND library_phase5_tests)

    add_executable(library_phase6_tests
        tests/library_phase6_tests.cpp
        src/gui/artwork_texture_cache.cpp
        src/gui/cd_display_model.cpp
        src/gui/eject_menu_state.cpp
        src/gui/state/gui_session_state.cpp
        src/gui/state/json_kv.cpp
    )
    target_compile_options(library_phase6_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_include_directories(library_phase6_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui"
    )
    target_link_libraries(library_phase6_tests PRIVATE
        mycds_core
        imgui
        OpenGL::GL
        GTest::gtest_main
    )
    add_test(NAME library_phase6_tests COMMAND library_phase6_tests)

    add_executable(address_conversion_tests
        tests/address_conversion_tests.cpp
    )
    target_compile_options(address_conversion_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(address_conversion_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME address_conversion_tests COMMAND address_conversion_tests)

    add_executable(image_source_tests
        tests/image_source_tests.cpp
    )
    target_compile_options(image_source_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(image_source_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME image_source_tests COMMAND image_source_tests)

    add_executable(audio_output_tests
        tests/audio_output_tests.cpp
    )
    target_compile_options(audio_output_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(audio_output_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME audio_output_tests COMMAND audio_output_tests)

    add_executable(playback_tests
        tests/playback_tests.cpp
    )
    target_compile_options(playback_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(playback_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME playback_tests COMMAND playback_tests)

    add_executable(cli_tests
        tests/cli_tests.cpp
    )
    target_compile_options(cli_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(cli_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME cli_tests COMMAND cli_tests)

    add_executable(validation_hardening_tests
        tests/validation_hardening_tests.cpp
    )
    target_compile_options(validation_hardening_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_link_libraries(validation_hardening_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME validation_hardening_tests COMMAND validation_hardening_tests)

    add_executable(cd_display_model_tests
        tests/cd_display_model_tests.cpp
        src/gui/cd_display_model.cpp
    )
    target_compile_options(cd_display_model_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_include_directories(cd_display_model_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(cd_display_model_tests PRIVATE
        mycds_core
        GTest::gtest_main
    )
    add_test(NAME cd_display_model_tests COMMAND cd_display_model_tests)

    add_executable(cd_brushed_metal_tests
        tests/cd_brushed_metal_tests.cpp
        src/gui/cd_brushed_metal.cpp
        src/gui/theme/theme_registry.cpp
    )
    target_compile_options(cd_brushed_metal_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_include_directories(cd_brushed_metal_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui"
    )
    target_link_libraries(cd_brushed_metal_tests PRIVATE
        imgui
        OpenGL::GL
        GTest::gtest_main
    )
    add_test(NAME cd_brushed_metal_tests COMMAND cd_brushed_metal_tests)

    add_executable(ui_theme_tests
        tests/ui_theme_tests.cpp
        src/gui/state/json_kv.cpp
        src/gui/theme/theme_loader.cpp
        src/gui/theme/theme_registry.cpp
        src/gui/cd_brushed_metal.cpp
    )
    target_compile_options(ui_theme_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_include_directories(ui_theme_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui"
    )
    target_link_libraries(ui_theme_tests PRIVATE
        imgui
        OpenGL::GL
        GTest::gtest_main
    )
    add_test(NAME ui_theme_tests COMMAND ui_theme_tests)

    add_executable(ui_engine_tests
        tests/ui_engine_tests.cpp
        src/gui/artwork_draw.cpp
        src/gui/artwork_texture_cache.cpp
        src/gui/cd_brushed_metal.cpp
        src/gui/cd_controls_widget.cpp
        src/gui/cd_cover_widget.cpp
        src/gui/cd_display_model.cpp
        src/gui/cd_display_widget.cpp
        src/gui/cd_eject_menu_widget.cpp
        src/gui/cd_layout.cpp
        src/gui/cd_playlist_widget.cpp
        src/gui/cd_ui_style.cpp
        src/gui/cd_volume_meter_widget.cpp
        src/gui/eject_menu_state.cpp
        src/gui/engine/engine_registry.cpp
        src/gui/engine/hifi/hifi_rack_engine.cpp
        src/gui/screens/about_screen.cpp
        src/gui/screens/cd_load_screen.cpp
        src/gui/screens/disk_info_screen.cpp
        src/gui/screens/eject_menu_common.cpp
        src/gui/screens/image_file_screen.cpp
        src/gui/screens/library_screen.cpp
        src/gui/screens/settings_screen.cpp
        src/gui/state/gui_session_state.cpp
        src/gui/state/json_kv.cpp
        src/gui/theme/theme_registry.cpp
    )
    target_compile_options(ui_engine_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_include_directories(ui_engine_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui"
    )
    target_link_libraries(ui_engine_tests PRIVATE
        mycds_core
        imgui
        OpenGL::GL
        GTest::gtest_main
    )
    add_test(NAME ui_engine_tests COMMAND ui_engine_tests)

    add_executable(cd_controls_widget_tests
        tests/cd_controls_widget_tests.cpp
        src/gui/artwork_draw.cpp
        src/gui/artwork_texture_cache.cpp
        src/gui/cd_controls_widget.cpp
        src/gui/cd_cover_widget.cpp
        src/gui/cd_display_widget.cpp
        src/gui/cd_display_model.cpp
        src/gui/cd_eject_menu_widget.cpp
        src/gui/cd_layout.cpp
        src/gui/cd_playlist_widget.cpp
        src/gui/cd_ui_style.cpp
        src/gui/cd_volume_meter_widget.cpp
        src/gui/cd_brushed_metal.cpp
        src/gui/eject_menu_state.cpp
        src/gui/engine/engine_registry.cpp
        src/gui/engine/hifi/hifi_rack_engine.cpp
        src/gui/screens/about_screen.cpp
        src/gui/screens/cd_load_screen.cpp
        src/gui/screens/disk_info_screen.cpp
        src/gui/screens/eject_menu_common.cpp
        src/gui/screens/image_file_screen.cpp
        src/gui/screens/library_screen.cpp
        src/gui/screens/settings_screen.cpp
        src/gui/state/gui_session_state.cpp
        src/gui/state/json_kv.cpp
        src/gui/theme/theme_registry.cpp
    )
    target_compile_options(cd_controls_widget_tests PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
    target_include_directories(cd_controls_widget_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui"
    )
    target_link_libraries(cd_controls_widget_tests PRIVATE
        mycds_core
        imgui
        OpenGL::GL
        GTest::gtest_main
    )
    add_test(NAME cd_controls_widget_tests COMMAND cd_controls_widget_tests)
endif()
