find_package(PkgConfig REQUIRED)
pkg_check_modules(AVCODEC  REQUIRED libavcodec)
pkg_check_modules(AVUTIL   REQUIRED libavutil)
pkg_check_modules(AVFORMAT REQUIRED libavformat)
pkg_check_modules(SWSCALE  REQUIRED libswscale)

add_executable(cam_app_v1
    cam_v1.c
    capture/v4l2_capture.c
)
target_include_directories(cam_app_v1 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(cam_app_v2
    cam_v2.c
    encode/h264_encoder.c
    mp4/mp4_write.c
)
target_include_directories(cam_app_v2 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${AVCODEC_INCLUDE_DIRS} ${AVUTIL_INCLUDE_DIRS}
    ${AVFORMAT_INCLUDE_DIRS} ${SWSCALE_INCLUDE_DIRS})
target_compile_definitions(cam_app_v2 PRIVATE CAM_VERSION="${PROJECT_VERSION}")
target_link_libraries(cam_app_v2 PRIVATE
    ${AVCODEC_LIBRARIES} ${AVUTIL_LIBRARIES}
    ${AVFORMAT_LIBRARIES} ${SWSCALE_LIBRARIES})