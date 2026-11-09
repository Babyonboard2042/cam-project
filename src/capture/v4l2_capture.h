#ifndef V4L2_CAPTURE_H__
#define V4L2_CAPTURE_H__

#include <stddef.h>
#include <stdint.h>
#include <linux/videodev2.h> //Linux V4L2 开发的核心头文件，这个头文件定义了 Linux 内核与用户空间程序之间，关于“视频设备”所有的数据结构和控制命令（ioctl 宏）。你之前跑过的 v4l2-ctl 命令，底层全是调用的它。

#define V4L2_MAX_BUFFERS 8

typedef struct
{
    void *start;
    size_t length;
} V4l2MmapBuffer; // Buffer结构体,也就是负责拿视频数据,需要退还的那个buffer

typedef struct
{
    int fd;
    char dev[64];

    int width;
    int height;
    uint32_t pixelformat;
    uint32_t bytesperline;
    size_t sizeimage;

    unsigned int nb_buffers;
    V4l2MmapBuffer buffers[V4L2_MAX_BUFFERS];
    int streaming;
} V4l2Capture; // 这是什么结构体,V4L2总的结构体?其中包含fd,dev是什么?宽带和高度,编码格式pixelformat,bytesperline字节每行?(这是字节流速吗?)sizeimage一帧图像的大小;nb_buffers存什么的?然后当然是之前那个buffer,大小为8,然后是streaming又是什么,结合生活语境我认为是直播结合这里语境是流量还是流速吗?哦这应该是一帧图片的信息结构体吧

typedef struct
{
    int index;
    void *data;
    size_t bytesused;
    uint32_t sequence;
} V4l2Frame; // V4L2框架结构体,这是表示什么的?index,表示这是第几个?data是具体采集到的数据吗,bytesused已使用字节,sequence频率,流速?

int v4l2_capture_open(V4l2Capture *cap, const char *dev,
                      int width, int height, uint32_t pixelformat,
                      unsigned int nbufs);
int v4l2_capture_start(V4l2Capture *cap);
int v4l2_capture_get_frame(V4l2Capture *cap, V4l2Frame *frame, int timeout_ms);
int v4l2_capture_put_frame(V4l2Capture *cap, int index);
void v4l2_capture_stop(V4l2Capture *cap);
void v4l2_capture_close(V4l2Capture *cap); // 接口后面再看

#endif