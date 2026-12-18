cmake_minimum_required(VERSION 3.10)

# 在语言及 SDK 发现之前校验平台。
set(DRONE_TRACKER_PLATFORM "jetson" CACHE STRING "Production platform")
set_property(CACHE DRONE_TRACKER_PLATFORM PROPERTY STRINGS jetson rk3576)
if(NOT DRONE_TRACKER_PLATFORM MATCHES "^(jetson|rk3576)$")
    message(FATAL_ERROR "DRONE_TRACKER_PLATFORM='${DRONE_TRACKER_PLATFORM}' unsupported; supported: jetson/rk3576")
endif()
option(DRONE_TRACKER_BUILD_OSD "Build RK3576 HDMI OSD backend" OFF)
option(DRONE_TRACKER_BUILD_RECORDING "Build independent RK3576 recording validation tools" OFF)
if(DRONE_TRACKER_BUILD_RECORDING AND NOT DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    message(FATAL_ERROR "DRONE_TRACKER_BUILD_RECORDING requires rk3576")
endif()
option(DRONE_TRACKER_OSD_LOW_LEVEL_FEEDBACK "Build optional quadrotor telemetry adapter" OFF)
if(DRONE_TRACKER_BUILD_OSD AND NOT DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    message(FATAL_ERROR "DRONE_TRACKER_BUILD_OSD requires rk3576")
endif()
if(DRONE_TRACKER_OSD_LOW_LEVEL_FEEDBACK AND NOT DRONE_TRACKER_BUILD_OSD)
    message(FATAL_ERROR "DRONE_TRACKER_OSD_LOW_LEVEL_FEEDBACK requires DRONE_TRACKER_BUILD_OSD")
endif()
project(drone_tracker LANGUAGES CXX)
if(DRONE_TRACKER_PLATFORM STREQUAL "jetson")
    set(CMAKE_CUDA_ARCHITECTURES 87)
    set(CUDA_ARCHITECTURES "87")
    enable_language(CUDA)
else()
    include(src/platform/rk3576/dependencies.cmake)
endif()

add_compile_definitions(ROS_PACKAGE_NAME="${PROJECT_NAME}")

set(CMAKE_BUILD_TYPE Release)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CUDA_STANDARD 17)
set(CMAKE_CUDA_STANDARD_REQUIRED ON)

# Find required packages
find_package(ament_cmake REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(vision_msgs REQUIRED)
find_package(nav_msgs REQUIRED)
find_package(cv_bridge REQUIRED)
find_package(std_msgs REQUIRED)
find_package(mavros_msgs REQUIRED)
find_package(rosbag2_cpp REQUIRED)

find_package(OpenCV REQUIRED)
find_package(Threads REQUIRED)
option(DRONE_TRACKER_BUILD_TESTS "Build hybrid tracker unit tests" OFF)
if(DRONE_TRACKER_BUILD_TESTS)
    enable_testing()
    add_executable(camera_intrinsics_tests src/tests/camera_intrinsics_test.cpp)
    target_include_directories(camera_intrinsics_tests PRIVATE src)
    add_test(NAME camera_intrinsics_tests COMMAND camera_intrinsics_tests)
    if(DEFINED ENV{ROS_DOMAIN_ID})
        set(DRONE_TEST_ROS_DOMAIN_ID "$ENV{ROS_DOMAIN_ID}")
    else()
        string(RANDOM LENGTH 6 ALPHABET 0123456789abcdef DRONE_DOMAIN_RANDOM)
        math(EXPR DRONE_TEST_ROS_DOMAIN_ID "0x${DRONE_DOMAIN_RANDOM} % 200 + 1")
    endif()
endif()
if(DRONE_TRACKER_PLATFORM STREQUAL "jetson")
    find_package(CUDAToolkit REQUIRED)
    find_package(VPI REQUIRED)

    add_library(drone_frame STATIC
        src/frame/vpi_frame.cpp
    )
    target_include_directories(drone_frame PUBLIC
        src
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(drone_frame PUBLIC
        ${OpenCV_LIBS}
        vpi
    )

    add_subdirectory(src/mv_camera)
endif()
if(DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    add_subdirectory(src/diagnostics)
    find_package(quadrotor_msgs REQUIRED)
    add_subdirectory(src/recording)
endif()
add_subdirectory(src/hybrid_tracker)
add_subdirectory(src/platform)
add_subdirectory(src/osd)
if(DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    add_subdirectory(tests/nanotracev3_performance_benchmarks/baseline)
    add_subdirectory(tests/nanotracev3_performance_benchmarks/search_direct)
    add_subdirectory(tests/nanotracev3_performance_benchmarks/window_preprocess)
endif()

# Executable
add_library(drone_tracker_ros STATIC src/drone_tracker_node.cpp)
target_include_directories(drone_tracker_ros PUBLIC src)
if(DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    target_compile_definitions(drone_tracker_ros PUBLIC DRONE_TRACKER_RK3576)
    target_link_libraries(drone_tracker_ros drone_recording)
endif()
add_executable(drone_tracker_node src/drone_tracker_main.cpp)
target_link_libraries(drone_tracker_node drone_tracker_ros platform_${DRONE_TRACKER_PLATFORM})
if(DRONE_TRACKER_BUILD_RECORDING)
    add_executable(recording_validation_node src/tests/recording_validation_node.cpp)
    target_link_libraries(recording_validation_node drone_tracker_ros platform_${DRONE_TRACKER_PLATFORM})
endif()

set(DRONE_TRACKER_ROS_DEPENDENCIES
    ament_index_cpp
    rclcpp
    sensor_msgs
    geometry_msgs
    nav_msgs
    vision_msgs
    cv_bridge
    std_msgs
    mavros_msgs
    rosbag2_cpp
)

ament_target_dependencies(drone_tracker_ros ${DRONE_TRACKER_ROS_DEPENDENCIES})
target_link_libraries(drone_tracker_ros hybrid_tracker)
target_link_libraries(drone_tracker_ros drone_osd_telemetry)
if(DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
    target_link_libraries(drone_tracker_ros OpenSSL::Crypto)
endif()
if(DRONE_TRACKER_BUILD_OSD)
    target_compile_definitions(drone_tracker_ros PRIVATE DRONE_TRACKER_HAS_OSD)
    target_link_libraries(drone_tracker_ros drone_osd_rk3576)
endif()
if(DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    add_subdirectory(src/offline)
    target_link_libraries(drone_tracker_ros drone_offline_config)
    target_link_libraries(drone_tracker_node drone_offline)
endif()

install(TARGETS
  drone_tracker_node
  DESTINATION lib/${PROJECT_NAME}
)
install(FILES src/osd/FONT_LICENSE.txt src/osd/DEJAVU_FONT_LICENSE.txt
    DESTINATION share/${PROJECT_NAME}/licenses)

install(DIRECTORY
  models
  DESTINATION share/${PROJECT_NAME}/
)

install(DIRECTORY
  launch
  DESTINATION share/${PROJECT_NAME}/
)

install(DIRECTORY
  parameters
  DESTINATION share/${PROJECT_NAME}/
)

if(DRONE_TRACKER_BUILD_TESTS AND DRONE_TRACKER_PLATFORM STREQUAL "rk3576")
    add_subdirectory(tests/tracking_regression)
    include(src/platform/rk3576/sc233hgs_camera_tests.cmake)
    add_executable(cpu_affinity_tests src/platform/rk3576/tests/cpu_affinity_test.cpp)
    target_link_libraries(cpu_affinity_tests PRIVATE cpu_affinity)
    add_test(NAME cpu_affinity_tests COMMAND cpu_affinity_tests)
    add_test(NAME recording_release_capabilities COMMAND drone_tracker_node --diagnostic-protocol-version)
    set_tests_properties(recording_release_capabilities PROPERTIES
        ENVIRONMENT "DRONE_TRACKER_RELEASE_CAPABILITIES=1"
        PASS_REGULAR_EXPRESSION "\"topic_recording_affinity\":1")
    add_test(NAME deployment_cpu_policy_tests COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/deployment/tests/test_cpu_policy.py ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME deployment_package_tests COMMAND ${Python3_EXECUTABLE} -B -m unittest discover
        -s ${CMAKE_CURRENT_SOURCE_DIR}/deployment/tests -p test_package.py)
    add_test(NAME deployment_diagnostics_tests COMMAND ${Python3_EXECUTABLE} -B -m unittest discover
        -s ${CMAKE_CURRENT_SOURCE_DIR}/deployment/tests -p test_diagnostics.py)
    set_tests_properties(deployment_diagnostics_tests PROPERTIES TIMEOUT 120)
    add_test(NAME deployment_install_policy_tests COMMAND ${Python3_EXECUTABLE} -B -m unittest discover
        -s ${CMAKE_CURRENT_SOURCE_DIR}/deployment/tests -p test_install_policy.py)
    set_tests_properties(deployment_install_policy_tests PROPERTIES TIMEOUT 90)
    add_executable(ros_transport_tests src/tests/ros_transport_test.cpp)
    target_link_libraries(ros_transport_tests cpu_affinity)
    ament_target_dependencies(ros_transport_tests rclcpp std_msgs)
    set(ROS_TRANSPORT_TEST_PROGRAM "$<TARGET_FILE:ros_transport_tests>")
    if(CMAKE_CROSSCOMPILING)
        # Cross-process discovery does not work in the selected QEMU user runtime.
        # Run identical OS/ROS assertions natively; retain the ARM probe for board checks.
        include(ExternalProject)
        set(ROS_TRANSPORT_NATIVE_DIR "${CMAKE_CURRENT_BINARY_DIR}/native-ros-transport")
        ExternalProject_Add(ros_transport_native
            SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/tests/ros_transport_native"
            BINARY_DIR "${ROS_TRANSPORT_NATIVE_DIR}"
            CMAKE_ARGS -DDRONE_REPO_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
                -DCMAKE_CXX_COMPILER=/usr/bin/c++ -DCMAKE_BUILD_TYPE=Release
            INSTALL_COMMAND ""
            BUILD_ALWAYS TRUE
            BUILD_BYPRODUCTS "${ROS_TRANSPORT_NATIVE_DIR}/ros_transport_native_tests")
        set(ROS_TRANSPORT_TEST_PROGRAM "${ROS_TRANSPORT_NATIVE_DIR}/ros_transport_native_tests")
    endif()
    add_test(NAME ros_transport_tests COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tests/run_ros_transport_test.py ${ROS_TRANSPORT_TEST_PROGRAM}
        --samples 30 --period-ms 5 --negative-checks)
    add_test(NAME ros_transport_contention_tests COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tests/run_ros_transport_test.py ${ROS_TRANSPORT_TEST_PROGRAM}
        --samples 100 --period-ms 5 --contention)
    set_tests_properties(ros_transport_tests ros_transport_contention_tests PROPERTIES TIMEOUT 60
        RUN_SERIAL TRUE ENVIRONMENT "ROS_DOMAIN_ID=${DRONE_TEST_ROS_DOMAIN_ID};ROS_LOCALHOST_ONLY=1")
    add_executable(target_observation_tests src/tests/target_observation_test.cpp)
    target_link_libraries(target_observation_tests drone_tracker_ros)
    add_test(NAME target_observation_tests COMMAND target_observation_tests)
    add_executable(ros_video_tests src/tests/ros_video_test.cpp)
    target_link_libraries(ros_video_tests drone_tracker_ros rk3576_video)
    set(ROS_VIDEO_FIXTURES "${CMAKE_CURRENT_BINARY_DIR}/ros-video-fixtures")
    target_compile_definitions(ros_video_tests PRIVATE ROS_VIDEO_FIXTURES="${ROS_VIDEO_FIXTURES}"
        OBSERVATION_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(ros_video_fixture_generator src/platform/rk3576/tests/video_fixture_generator.cpp)
    target_link_libraries(ros_video_fixture_generator rk3576_video)
    add_test(NAME ros_video_generate_fixtures COMMAND ros_video_fixture_generator "${ROS_VIDEO_FIXTURES}")
    set_tests_properties(ros_video_generate_fixtures PROPERTIES FIXTURES_SETUP ros_video_files)
    add_test(NAME ros_video_tests COMMAND ros_video_tests)
    add_test(NAME ros_affinity_initialization_tests COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/tests/run_ros_transport_test.py $<TARGET_FILE:ros_video_tests>
        --node-initialization)
    set_tests_properties(ros_affinity_initialization_tests PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE
        ENVIRONMENT "ROS_DOMAIN_ID=${DRONE_TEST_ROS_DOMAIN_ID};ROS_LOCALHOST_ONLY=1")
    add_test(NAME ros_continuous_camera_tests COMMAND ros_video_tests --continuous-camera)
    set_tests_properties(ros_continuous_camera_tests PROPERTIES TIMEOUT 45
        ENVIRONMENT "ROS_DOMAIN_ID=${DRONE_TEST_ROS_DOMAIN_ID};ROS_LOCALHOST_ONLY=1")
    add_test(NAME ros_initialization_tests COMMAND ${CMAKE_COMMAND}
        -DPROGRAM=$<TARGET_FILE:drone_tracker_node> -DOSD_BUILT=${DRONE_TRACKER_BUILD_OSD}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/src/tests/ros_initialization_test.cmake)
    # 只编译公共 ROS 配置策略，不链接 Jetson SDK，也不声称实机验证。
    add_library(drone_tracker_jetson_config STATIC src/drone_tracker_node.cpp)
    target_include_directories(drone_tracker_jetson_config PUBLIC src)
    ament_target_dependencies(drone_tracker_jetson_config ${DRONE_TRACKER_ROS_DEPENDENCIES})
    target_link_libraries(drone_tracker_jetson_config hybrid_tracker)
    target_link_libraries(drone_tracker_jetson_config drone_osd_telemetry)
    add_executable(jetson_config_tests src/tests/jetson_config_test.cpp)
    target_link_libraries(jetson_config_tests drone_tracker_jetson_config)
    add_test(NAME jetson_config_tests COMMAND jetson_config_tests)
    set_tests_properties(ros_video_tests PROPERTIES FIXTURES_REQUIRED ros_video_files TIMEOUT 600 ENVIRONMENT "ROS_DOMAIN_ID=${DRONE_TEST_ROS_DOMAIN_ID};ROS_LOCALHOST_ONLY=1")
endif()

ament_package()
