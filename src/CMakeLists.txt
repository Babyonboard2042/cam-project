# V1：采集，只用 libc + 内核头
add_executable(cam_app_v1
    cam_v1.c
    capture/v4l2_capture.c
)
target_include_directories(cam_app_v1 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(cam_app_v1 PRIVATE CAM_VERSION="${PROJECT_VERSION}")
