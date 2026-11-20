add_executable(cam_app
    main.c
    capture/v4l2_capture.c
)

target_include_directories(cam_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(cam_app PRIVATE CAM_VERSION="${PROJECT_VERSION}")

# FFmpeg（Ubuntu apt 版直接用库名，头文件走 /usr/include/x86_64-linux-gnu 默认搜索路径）
target_link_libraries(cam_app PRIVATE avcodec avformat swscale avutil)