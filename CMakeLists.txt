if(CORGIDESK_JAMMY_APPIMAGE)
    cmake_minimum_required(VERSION 3.22...3.24)
else()
    cmake_minimum_required(VERSION 3.24)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(READ VERSION CORGIDESK_VERSION)
string(STRIP "${CORGIDESK_VERSION}" CORGIDESK_VERSION)
if(NOT CORGIDESK_VERSION MATCHES "^([0-9]+[.][0-9]+[.][0-9]+)(-beta[.]([1-9][0-9]*))?$")
    message(FATAL_ERROR "VERSION must be X.Y.Z or X.Y.Z-beta.N")
endif()
set(release_version "${CMAKE_MATCH_1}")
set(revision "${CMAKE_MATCH_3}")
if(NOT revision)
    set(revision 65535) # Final release sorts after all betas of the same version.
elseif(revision GREATER_EQUAL 65535)
    message(FATAL_ERROR "Beta number must be in 1..65534")
endif()
project(CorgiDesk VERSION ${release_version}
        DESCRIPTION "macOS Screen Sharing desktop client"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(corgidesk_target name)
    target_include_directories(${name} PRIVATE src)
    if(MINGW)
        target_compile_options(${name} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>)
        target_link_options(${name} PRIVATE -static)
    endif()
endfunction()

include(CTest)
set(session_sources src/session.cpp src/apple_clip.cpp src/apple_session.cpp
                    src/apple_tiles.cpp src/apple_desktop.cpp src/apple_channel.cpp)
if(BUILD_TESTING)
    find_package(Python3 3.9 COMPONENTS Interpreter REQUIRED)
    include(cmake/ProtocolTests.cmake)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(cmake/Linux.cmake)
    return()
endif()

add_library(recent STATIC src/history.cpp src/private_file.cpp src/devices.cpp src/passwords.cpp src/shortcut_profiles.cpp)
corgidesk_target(recent)
target_link_libraries(recent PRIVATE crypt32 advapi32 ole32)
if(BUILD_TESTING)
    add_executable(history_test tests/history_test.cpp)
    corgidesk_target(history_test)
    target_link_libraries(history_test PRIVATE recent)
    add_test(NAME recent_connections COMMAND history_test)
    add_executable(device_test tests/device_test.cpp)
    corgidesk_target(device_test)
    target_link_libraries(device_test PRIVATE recent)
    add_test(NAME devices_and_permissions COMMAND device_test)
endif()

include(cmake/Dependencies.cmake)
add_library(session STATIC ${session_sources} src/transport.cpp src/apple_files.cpp src/transfer_tree.cpp src/apple_media.cpp src/media_offer.cpp
            src/media_rtp.cpp src/media_audio.cpp src/web_audio.cpp src/media_video.cpp)
corgidesk_target(session)
target_compile_definitions(session PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
                                   PRIVATE GMP_STATICLIB CORGIDESK_MEDIA CORGIDESK_FILES)
target_include_directories(session SYSTEM PUBLIC "${ucrt}/include")
target_link_libraries(session PRIVATE "${ucrt}/lib/libz.a" "${ucrt}/lib/libhogweed.a"
                      "${ucrt}/lib/libnettle.a" "${ucrt}/lib/libgmp.a" ws2_32)
target_link_libraries(session PRIVATE bcrypt normaliz mfuuid ole32 crypt32 shlwapi winmm)

enable_language(RC)
# Only the small SDK loader is embedded. The optional WebView2 Runtime stays on the PC.
set(loader "${ucrt}/bin/WebView2Loader.dll")
set(loader_rc "${CMAKE_CURRENT_BINARY_DIR}/webview-loader.rc")
file(GENERATE OUTPUT "${loader_rc}" CONTENT "51 RCDATA \"${loader}\"\n")
set_property(SOURCE "${loader_rc}" PROPERTY OBJECT_DEPENDS "${loader}")
set(windows_version "${PROJECT_VERSION}.${revision}")
string(REPLACE "." "," resource_version "${windows_version}")
set(resources "${CMAKE_CURRENT_BINARY_DIR}/app-resources")
configure_file(assets/CorgiDesk.manifest.in "${resources}/CorgiDesk.manifest" @ONLY)
configure_file(assets/CorgiDesk.rc.in "${resources}/CorgiDesk.rc" @ONLY)
set_property(SOURCE "${resources}/CorgiDesk.rc" PROPERTY OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/assets/CorgiDesk.ico" "${resources}/CorgiDesk.manifest"
    "${CMAKE_SOURCE_DIR}/assets/home-mini.png" "${CMAKE_SOURCE_DIR}/assets/home-laptop.png"
    "${CMAKE_SOURCE_DIR}/assets/home-setup.png"
    "${CMAKE_SOURCE_DIR}/PRIVACY.md" "${CMAKE_SOURCE_DIR}/PRIVACY.en.md"
    "${CMAKE_SOURCE_DIR}/SIGNING.md" "${CMAKE_SOURCE_DIR}/CHANGELOG.md"
    "${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_SOURCE_DIR}/licenses/remotex-MIT.txt"
    "${CMAKE_SOURCE_DIR}/licenses/OrchardScreen-MIT.txt"
    "${CMAKE_SOURCE_DIR}/licenses/winpthreads.txt" "${ucrt}/share/licenses/webview2-loader/LICENSE"
    "${ucrt}/share/licenses/zlib/LICENSE"
    "${CMAKE_SOURCE_DIR}/assets/connected.wav" "${CMAKE_SOURCE_DIR}/assets/disconnected.wav")
add_library(discovery STATIC src/discovery.cpp src/wake_route.cpp)
corgidesk_target(discovery)
target_compile_definitions(discovery PRIVATE UNICODE _UNICODE)
target_link_libraries(discovery PUBLIC session recent PRIVATE iphlpapi dnsapi)
add_library(updates STATIC src/update_feed.cpp src/update_verify.cpp src/update_install.cpp src/update_http.cpp)
corgidesk_target(updates)
target_compile_definitions(updates PRIVATE GMP_STATICLIB NTDDI_VERSION=0x0A000002)
target_link_libraries(updates PUBLIC session PRIVATE runtimeobject version winhttp)
add_library(viewer OBJECT src/window.cpp src/connection_details.cpp src/connection_help.cpp src/canvas.cpp src/controls.cpp src/toolbar.cpp src/sidebar.cpp src/input.cpp src/viewer_clip.cpp
        src/frame.cpp src/accessibility.cpp src/feedback.cpp src/dialog.cpp src/guide.cpp src/privacy.cpp src/device_center.cpp src/tabs.cpp
        src/native_transfer.cpp src/task_list.cpp src/native_image.cpp src/shortcuts.cpp src/remote_actions.cpp
        src/update_center.cpp src/update_ui.cpp src/login.cpp)
corgidesk_target(viewer)
target_compile_definitions(viewer PRIVATE UNICODE _UNICODE CORGIDESK_VERSION=L"${CORGIDESK_VERSION}")
target_link_libraries(viewer PUBLIC discovery updates d2d1 dwrite comctl32 windowscodecs ole32 comdlg32 winmm dwmapi uxtheme imm32)
# WinLibs GCC 16 injects a second non-neutral manifest (binutils bug 34362).
# Shadow just that object with an empty linker script, scoped to this target.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/app-resources/default-manifest.o"
         CONTENT "/* CorgiDesk.rc provides the application manifest. */\n")
    target_link_options(viewer INTERFACE "-B./app-resources/")
endif()
target_link_options(viewer INTERFACE -municode -Wl,--no-insert-timestamp $<$<CONFIG:Release>:-s>)

function(corgidesk_viewer name)
    add_executable(${name} WIN32 ${ARGN} "${resources}/CorgiDesk.rc" "${loader_rc}")
    corgidesk_target(${name})
    target_include_directories(${name} PRIVATE "${resources}" assets "${CMAKE_SOURCE_DIR}")
    target_compile_definitions(${name} PRIVATE UNICODE _UNICODE CORGIDESK_VERSION=L"${CORGIDESK_VERSION}")
    target_link_libraries(${name} PRIVATE viewer)
endfunction()
corgidesk_viewer(CorgiDesk src/windows_clip.cpp src/wake.cpp src/system_theme.cpp)

if(BUILD_TESTING)
    corgidesk_protocol_tests()
    add_executable(update_test tests/update_test.cpp)
    corgidesk_target(update_test)
    target_link_libraries(update_test PRIVATE updates)
    add_test(NAME signed_updates COMMAND update_test)
    add_executable(discovery_test tests/discovery_test.cpp)
    corgidesk_target(discovery_test)
    target_link_libraries(discovery_test PRIVATE discovery)
    add_test(NAME nearby_services COMMAND discovery_test)
    add_executable(wake_route_test tests/wake_route_test.cpp)
    corgidesk_target(wake_route_test)
    target_link_libraries(wake_route_test PRIVATE discovery)
    add_test(NAME wake_routes COMMAND wake_route_test)
    add_test(NAME release_version COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tests/version_test.py" "$<TARGET_FILE:CorgiDesk>")
    add_test(NAME release_safeguards COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tests/package_test.py")
    add_test(NAME win10_public_guards COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tests/win10_public_test.py")
    add_test(NAME beta33_evidence_guards COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tests/beta33_evidence_test.py")
    add_executable(image_test tests/image_test.cpp src/native_image.cpp)
    corgidesk_target(image_test)
    target_link_libraries(image_test PRIVATE windowscodecs ole32 gdi32)
    add_test(NAME apple_clipboard_image COMMAND image_test)
    add_executable(canvas_test tests/canvas_test.cpp src/canvas.cpp)
    corgidesk_target(canvas_test)
    target_compile_definitions(canvas_test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(canvas_test PRIVATE d2d1 dwrite windowscodecs ole32 gdi32)
    add_test(NAME windows_canvas COMMAND canvas_test)
    add_executable(windows_clip_test tests/windows_clip_test.cpp src/windows_clip.cpp src/native_image.cpp)
    corgidesk_target(windows_clip_test)
    target_link_libraries(windows_clip_test PRIVATE session windowscodecs ole32 gdi32)
    add_test(NAME clipboard_windows COMMAND windows_clip_test)
    add_test(NAME socket_lifetime COMMAND connection_test sockets)
    add_executable(transfer_tasks_test tests/transfer_tasks_test.cpp)
    corgidesk_target(transfer_tasks_test)
    target_link_libraries(transfer_tasks_test PRIVATE session)
    add_test(NAME transfer_tasks COMMAND transfer_tasks_test)
    add_executable(native_video_test tests/native_video_test.cpp)
    corgidesk_target(native_video_test)
    target_link_libraries(native_video_test PRIVATE session)
    add_test(NAME windows_media_video COMMAND native_video_test)
    add_test(NAME hevc_444_packetization COMMAND "${Python3_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/tests/apple_media.py" "$<TARGET_FILE:native_video_test>" hevc_444)
    foreach(mode media media_avc media_resize media_compact media_reconnect media_bframes media_recover media_audio_limit
                 media_no_runtime media_refused media_unsupported media_timeout media_no_udp media_no_picture)
        add_test(NAME apple_${mode} COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/apple_media.py" "$<TARGET_FILE:apple_desktop_test>" ${mode})
    endforeach()
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/test-profiles/media_recover")
    add_test(NAME apple_audio_page COMMAND apple_desktop_test 0 audio_page)
    set_tests_properties(apple_audio_page PROPERTIES TIMEOUT 60
                         ENVIRONMENT "LOCALAPPDATA=${CMAKE_BINARY_DIR}/test-profiles/media_recover")
    # Avoid competing WebView2 cold starts on the same test machine.
    set_tests_properties(apple_media apple_media_avc apple_media_reconnect apple_media_bframes apple_media_recover
                         apple_media_audio_limit apple_audio_page PROPERTIES RESOURCE_LOCK webview2_audio)
    option(CORGIDESK_UI_TESTS "Run visible viewer tests on an interactive desktop" OFF)
    if(CORGIDESK_UI_TESTS)
        add_test(NAME viewer_process COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_viewer_test.py")
        corgidesk_viewer(clipboard_fixture tests/memory_clip.cpp tests/memory_updates.cpp tests/memory_wake.cpp tests/memory_theme.cpp)
        add_test(NAME clipboard_focus_ui COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/clipboard_ui.py"
                 "$<TARGET_FILE:clipboard_fixture>" "${CMAKE_BINARY_DIR}/captures")
        set_tests_properties(clipboard_focus_ui PROPERTIES RUN_SERIAL TRUE TIMEOUT 40)
        foreach(script paste_ui text_sharing_ui copy_freshness_ui screenshot_ui transfer_ui transfer_priority_ui drop_ui tasks_ui copy_ui recovery_ui
                       connection_ui connection_help_ui ime_ui office_trial_ui daily_controls_ui password_ui profile_keys_ui tabs_ui
                       remote_ui updates_ui wake_ui reuse_ui layout_ui)
            add_test(NAME ${script} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/${script}.py"
                     "$<TARGET_FILE:clipboard_fixture>" "${CMAKE_BINARY_DIR}/captures")
            set_tests_properties(${script} PROPERTIES RUN_SERIAL TRUE TIMEOUT 40)
        endforeach()
        set_tests_properties(wake_ui PROPERTIES TIMEOUT 60)
        # Give each independent set of modal windows the same deadline. Running
        # shortcuts_ui.py directly still exercises all three on one connection.
        foreach(scenario shortcut_menu_ui shortcuts_ui shortcut_sharing_ui)
            add_test(NAME ${scenario} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/shortcuts_ui.py"
                     "$<TARGET_FILE:clipboard_fixture>" "${CMAKE_BINARY_DIR}/captures" "${scenario}")
            set_tests_properties(${scenario} PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
        endforeach()
        # Keep all restarts for each profile together. Direct invocation covers
        # both scenarios in order, including migration after clearing history.
        foreach(scenario history_ui history_upgrade_ui)
            add_test(NAME ${scenario} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/history_ui.py"
                     "$<TARGET_FILE:CorgiDesk>" "${CMAKE_BINARY_DIR}/captures" "${scenario}")
            set_tests_properties(${scenario} PROPERTIES RUN_SERIAL TRUE TIMEOUT 40)
        endforeach()
        foreach(script ui_smoke stream clipboard_ui history_profiles_ui devices_ui device_states_ui saved_data_ui
                       apple_ui media_ui retina_ui sidebar_ui pointer_ui recommendation_ui live_adaptation_ui shared_adaptation_ui
                       shared_4k_ui dct_adaptation_ui dct_split_ui)
            add_test(NAME ${script}
                     COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/${script}.py"
                             "$<TARGET_FILE:CorgiDesk>" "${CMAKE_BINARY_DIR}/captures")
            set_tests_properties(${script} PROPERTIES RUN_SERIAL TRUE TIMEOUT 40)
        endforeach()
        # WebView2 can keep its data files open after the viewer has exited.
        # Keep its cache in this build, separate from disposable app settings.
        file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/test-profiles/media_ui")
        set_tests_properties(media_ui PROPERTIES
                             ENVIRONMENT "WEBVIEW2_USER_DATA_FOLDER=${CMAKE_BINARY_DIR}/test-profiles/media_ui")
    endif()
endif()
