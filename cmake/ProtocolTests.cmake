function(corgidesk_protocol_tests)
    add_executable(core_test tests/core_test.cpp)
    corgidesk_target(core_test)
    add_test(NAME viewport_and_address COMMAND core_test)
    add_executable(apple_tiles_test tests/apple_tiles_test.cpp)
    corgidesk_target(apple_tiles_test)
    target_link_libraries(apple_tiles_test PRIVATE session)
    add_test(NAME apple_adaptive_tiles COMMAND apple_tiles_test)
    add_executable(apple_clip_test tests/apple_clip_test.cpp)
    corgidesk_target(apple_clip_test)
    target_link_libraries(apple_clip_test PRIVATE session)
    add_test(NAME clipboard_apple_text COMMAND apple_clip_test)
    add_executable(clipboard_test tests/clipboard_test.cpp)
    corgidesk_target(clipboard_test)
    target_link_libraries(clipboard_test PRIVATE session)
    add_test(NAME clipboard_text COMMAND clipboard_test)
    foreach(mode selection account missing disabled encrypted backlog typing superseded)
        add_test(NAME clipboard_apple_${mode} COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/apple_peer.py" "$<TARGET_FILE:clipboard_test>" ${mode})
    endforeach()
    add_executable(connection_test tests/connection_test.cpp)
    corgidesk_target(connection_test)
    target_link_libraries(connection_test PRIVATE session)
    add_test(NAME frame_store COMMAND connection_test)
    add_executable(apple_desktop_test tests/apple_desktop_test.cpp ${loader_rc})
    corgidesk_target(apple_desktop_test)
    target_link_libraries(apple_desktop_test PRIVATE session)
    set(desktop_modes adaptive full corrupt encrypted damaged bad_record controls slow display
                      display_switch display_pending display_menu display_paste display_resume
                      display_remove display_invalid display_unconfirmed display_mirror
                      startup startup_complete startup_timeout idle link_timeout)
    list(APPEND desktop_modes transfer recover recover_copy tcp_virtual tcp_pacing tcp_refused tcp_multi
         tcp_timeout tcp_resize_timeout tcp_partial)
    foreach(mode IN LISTS desktop_modes)
        add_test(NAME apple_desktop_${mode} COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/apple_desktop.py" "$<TARGET_FILE:apple_desktop_test>" ${mode})
    endforeach()
    foreach(mode password_only mac standard legacy no_extensions empty_commands unsupported denied no_encryption bad_encryption
                 cancel oversize bandwidth lan raw bad_bounds unknown unexpected_text)
        add_test(NAME loopback_${mode}
                 COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/loopback.py"
                         "$<TARGET_FILE:connection_test>" ${mode})
    endforeach()
endfunction()
