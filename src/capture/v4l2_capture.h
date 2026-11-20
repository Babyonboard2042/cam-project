#include <linux/videodev2.h>
#include <stddef.h>
#include <stdint.h>

#define V4L2_MAX_BUFFERS 8

typedef struct
{
    void *start;
    size_t length;
} V4l2MmapBuffer;

typedef struct
{
    int fd;
    char dev[64];

    int width;
    int height;
    uint32_t pixelformat;
    uint32_t bytesperline; // 这是干什么的，之前还写错成bytesused了
    size_t sizeimage;      // 1size_t

    unsigned int nb_bufs;
    V4l2MmapBuffer buffers[V4L2_MAX_BUFFERS];
    int streaming;
} V4l2Capture;

typedef struct
{
    int index;
    void *data;
    size_t bytesused;
    uint32_t sequence;
} V4l2Frame;

int v4l2_capture_open(V4l2Capture *cap, const char *dev, int width, int height, uint32_t pixelformat, unsigned int nbufs);

int v4l2_capture_start(V4l2Capture *cap);

int v4l2_capture_getframe(V4l2Capture *cap, V4l2Frame *frame, int timeout_ms); //

int v4l2_capture_putframe(V4l2Capture *cap, int index);

void v4l2_capture_close(V4l2Capture *cap);