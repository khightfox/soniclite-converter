# SonicLite Converter automated tests (CTest)

add_executable(test_conversion_profiles
    test_conversion_profiles.cpp
)
target_link_libraries(test_conversion_profiles PRIVATE soniclite_core)
add_test(NAME conversion_profiles COMMAND test_conversion_profiles)

add_executable(test_source_validation
    test_source_validation.cpp
)
target_link_libraries(test_source_validation PRIVATE soniclite_core)
add_test(NAME source_validation COMMAND test_source_validation)

add_executable(test_ffmpeg_conversion
    test_ffmpeg_conversion.cpp
)
target_link_libraries(test_ffmpeg_conversion PRIVATE soniclite_core)
add_test(NAME ffmpeg_conversion COMMAND test_ffmpeg_conversion)
set_tests_properties(ffmpeg_conversion PROPERTIES
    ENVIRONMENT "SONICLITE_FFMPEG_DIR=${SONICLITE_FFMPEG_DIR}"
)

add_executable(test_task_queue
    test_task_queue.cpp
)
target_link_libraries(test_task_queue PRIVATE soniclite_core)
add_test(NAME task_queue COMMAND test_task_queue)
set_tests_properties(task_queue PROPERTIES
    ENVIRONMENT "SONICLITE_FFMPEG_DIR=${SONICLITE_FFMPEG_DIR}"
)

add_executable(test_settings
    test_settings.cpp
)
target_link_libraries(test_settings PRIVATE soniclite_core)
add_test(NAME settings_and_database COMMAND test_settings)
