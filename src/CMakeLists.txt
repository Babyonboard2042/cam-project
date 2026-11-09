add_executable(cam_app
    main.c
    capture/v4l2_capture.c
)

target_include_directories(cam_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(cam_app PRIVATE CAM_VERSION="${PROJECT_VERSION}")