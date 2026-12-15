find_package(yaml-cpp REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(OFFLINE_AV REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil)
add_library(drone_offline_config STATIC config.cpp)
target_include_directories(drone_offline_config PUBLIC ..)
ament_target_dependencies(drone_offline_config rclcpp)
target_link_libraries(drone_offline_config yaml-cpp)

execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    OUTPUT_VARIABLE DRONE_OFFLINE_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
add_library(drone_offline STATIC video_cache.cpp message_source.cpp frame_source.cpp
    ros_adapters.cpp playback.cpp output_recorder.cpp diagnostics.cpp runner.cpp)
target_include_directories(drone_offline PUBLIC ..)
target_compile_definitions(drone_offline PRIVATE DRONE_OFFLINE_SOURCE_REVISION="${DRONE_OFFLINE_REVISION}")
ament_target_dependencies(drone_offline rclcpp sensor_msgs nav_msgs std_msgs rosbag2_cpp)
target_link_libraries(drone_offline drone_tracker_ros platform_rk3576
    PkgConfig::OFFLINE_AV OpenSSL::Crypto drone_diagnostics ${CMAKE_DL_LIBS})
install(DIRECTORY schema DESTINATION share/drone_tracker/offline)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/tools/offline/" DESTINATION lib/drone_tracker/offline
    FILES_MATCHING PATTERN "*.py" PATTERN "__pycache__" EXCLUDE PATTERN "tests" EXCLUDE)
install(PROGRAMS "${PROJECT_SOURCE_DIR}/tools/offline/rk3576_offline_evaluate" DESTINATION lib/drone_tracker)
if(DRONE_TRACKER_BUILD_TESTS)
    add_executable(offline_core_tests tests/core_test.cpp)
    target_link_libraries(offline_core_tests drone_offline)
    set(OFFLINE_TEST_VIDEO "${CMAKE_CURRENT_BINARY_DIR}/fixtures/gray.mkv")
    add_test(NAME offline_generate_fixture COMMAND ${Python3_EXECUTABLE}
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/generate_fixture.py" "${OFFLINE_TEST_VIDEO}")
    set_tests_properties(offline_generate_fixture PROPERTIES FIXTURES_SETUP offline_files)
    add_test(NAME offline_core_tests COMMAND offline_core_tests "${OFFLINE_TEST_VIDEO}")
    set_tests_properties(offline_core_tests PROPERTIES FIXTURES_REQUIRED offline_files TIMEOUT 45)
    add_executable(offline_input_transport_tests tests/input_transport_test.cpp)
    target_link_libraries(offline_input_transport_tests drone_offline)
    add_test(NAME offline_input_transport_tests COMMAND offline_input_transport_tests)
    set_tests_properties(offline_input_transport_tests PROPERTIES TIMEOUT 30
        ENVIRONMENT "ROS_DOMAIN_ID=${DRONE_TEST_ROS_DOMAIN_ID};ROS_LOCALHOST_ONLY=1")
    add_test(NAME offline_evaluator_tests COMMAND ${Python3_EXECUTABLE} -B -m unittest discover
        -s "${PROJECT_SOURCE_DIR}/tools/offline/tests" -v)
endif()
