#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <poll.h>
#include <sys/mman.h>

#include "v4l2_capture.h"

static int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do
    {
        r = ioctl(fd, request, arg);
    } while (r == -1 && errno == EINTR);

    return r;
}

static void print_fourcc(uint32_t fourcc)
{
    printf("%c%c%c%c",
           (char)(fourcc & 0xff),
           (char)((fourcc >> 8) & 0xff),
           (char)((fourcc >> 16) & 0xff),
           (char)((fourcc >> 24) & 0xff));
}

int v4l2_capture_open(V4l2Capture *cap, const char *dev, int width, int height, uint32_t pixelformat, unsigned int nbufs)
{
    memset(cap, 0, sizeof(*cap));
    snprintf(cap->dev, sizeof(cap->dev), "%s", dev);

    cap->fd = -1;
    cap->fd = open(dev, O_RDWR | O_NONBLOCK, 0);
    if (cap->fd == -1)
    {
        perror("open");
        return -1;
    }

    struct v4l2_capability qcap;
    memset(&qcap, 0, sizeof(qcap));
    if ((xioctl(cap->fd, VIDIOC_QUERYCAP, &qcap)) == -1)
    {
        perror("VIDIOC_QUERYCAP");
        v4l2_capture_close(cap);
        return -1;
    }

    printf("[cap] driver = %s, card = %s, bus = %s\n", qcap.driver, qcap.card, qcap.bus_info);

    uint32_t caps = qcap.device_caps ? qcap.device_caps : qcap.capabilities;
    if (!(caps & V4L2_CAP_VIDEO_CAPTURE))
    {
        fprintf(stderr, "[cap] %s is not a video capture device\n", dev);
        v4l2_capture_close(cap);
        return -1;
    }

    if (!(caps & V4L2_CAP_STREAMING))
    {
        fprintf(stderr, "[cap] %s is not support streaming I/O \n\n", dev);
        v4l2_capture_close(cap);
        return -1;
    }

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = (unsigned int)width;
    fmt.fmt.pix.height = (unsigned int)height;
    fmt.fmt.pix.pixelformat = pixelformat;
    fmt.fmt.pix.field = V4L2_FIELD_ANY;
    if (xioctl(cap->fd, VIDIOC_S_FMT, &fmt) == -1)
    {
        perror("VIDIOC_S_FMT");
        v4l2_capture_close(cap);
        return -1;
    }

    struct v4l2_format got;
    memset(&got, 0, sizeof(got));
    got.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(cap->fd, VIDIOC_G_FMT, &got) == -1)
    {
        perror("VIDIOC_G_FMT");
        v4l2_capture_close(cap);
        return -1;
    }

    printf("[cap] request %dx%d ", width, height);
    print_fourcc(pixelformat);
    printf(" -> negotiated %ux%u ", got.fmt.pix.width, got.fmt.pix.height);
    print_fourcc(got.fmt.pix.pixelformat);
    printf(" bytesperline=%u sizeimage=%u\n",
           (unsigned int)got.fmt.pix.bytesperline,
           (unsigned int)got.fmt.pix.sizeimage);

    if (got.fmt.pix.pixelformat != pixelformat)
    {
        fprintf(stderr, "[cap] WARN: driver changed pixelformat\n");
    }
    if (got.fmt.pix.width != (unsigned int)width ||
        got.fmt.pix.height != (unsigned int)height)
    {
        fprintf(stderr, "[cap] WARN: driver adjusted geometry\n"); // geometry:几何(不用记录只是翻译给自己看而已)
    }

    cap->width = (int)got.fmt.pix.width;
    cap->height = (int)got.fmt.pix.height;
    cap->pixelformat = got.fmt.pix.pixelformat;
    cap->bytesperline = got.fmt.pix.bytesperline;
    cap->sizeimage = got.fmt.pix.sizeimage;

    if (cap->sizeimage == 0)
    {
        cap->sizeimage = (size_t)cap->bytesperline * (size_t)cap->height;
        fprintf(stderr, "[cap] WARN: sizeimage=0, fallback to %zu (packed only)\n",
                cap->sizeimage);
    }

    if (nbufs == 0)
    {
        nbufs = 4;
    }
    if (nbufs > V4L2_MAX_BUFFERS)
    {
        nbufs = V4L2_MAX_BUFFERS;
    }

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = nbufs;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;

    if (xioctl(cap->fd, VIDIOC_REQBUFS, &req) == -1)
    {
        perror("VIDIOC_REQBUFS");
        v4l2_capture_close(cap);
        return -1;
    }

    if (req.count == 0)
    {
        fprintf(stderr, "[cap] REQBUFS returned 0 buffers\n");
        v4l2_capture_close(cap);
        return -1;
    }
    if (req.count > V4L2_MAX_BUFFERS)
    {
        fprintf(stderr, "[cap] REQBUFS returned %u > max %d\n", req.count, V4L2_MAX_BUFFERS);
        v4l2_capture_close(cap);
        return -1;
    }

    cap->nb_buffers = req.count;
    printf("[cap] REQBUFS %u buffers\n", cap->nb_buffers);

    for (unsigned int i = 0; i < cap->nb_buffers; i++)
    {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i; // 序号

        if (xioctl(cap->fd, VIDIOC_QUERYBUF, &buf) == -1)
        {
            perror("VIDIOC_QUERYBUF");
            v4l2_capture_close(cap);
            return -1;
        }

        cap->buffers[i].length = buf.length;
        cap->buffers[i].start = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, cap->fd, buf.m.offset);
        if (cap->buffers[i].start == MAP_FAILED)
        { // mmap失败的返回值
            cap->buffers[i].start = NULL;
            perror("mmap");
            v4l2_capture_close(cap);
            return -1;
        }

        printf("[cap] buffer[%u] len = %u offset = %u mapped = %p\n", i, (unsigned int)buf.length, (unsigned int)buf.m.offset, cap->buffers[i].start);

        struct v4l2_buffer q;
        memset(&q, 0, sizeof(q));
        q.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        q.memory = V4L2_MEMORY_MMAP;
        q.index = i;
        if(xioctl(cap->fd, VIDIOC_QBUF, &q) == -1){
            perror("VIDIOC_QBUF");
            v4l2_capture_close(cap);
            return -1;
        }
    }

    return 0;
}

int v4l2_capture_start(V4l2Capture *cap)
{ // 开机
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if (xioctl(cap->fd, VIDIOC_STREAMON, &type) == -1)
    {
        perror("VIDIOC_STREAMON");
        return -1;
    }
    cap->streaming = 1; // 有点好奇这里应该是VIDIOC_STREAMON先给cap->fd也就是video0开这个CAPTURE的开关，后面cap->streaming只是方便判断和记录？感觉cap里面的很多成员变量都是用来备份或者保存的？
    return 0;
}

int v4l2_capture_get_frame(V4l2Capture *cap, V4l2Frame *frame, int timeout_ms)//return 1才是真正成功，poll超时返回0或者fd没数据EAGAIN也返回0，其他返回-1都是错误分支
{
    struct pollfd pfd;
    pfd.fd = cap->fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    int r;
    do
    {
        r = poll(&pfd, 1, timeout_ms);
    } while (r == -1 && errno == EINTR);

    if (r == -1)
    {
        perror("poll");
        return -1;
    }
    if (r == 0)
    {
        return 0;
    }

    if (pfd.revents & POLLERR)
    {
        fprintf(stderr, "[cap] poll: POLLERR\n");
        return -1;
    }
    if (!(pfd.revents & POLLIN))
    {
        fprintf(stderr, "[cap] poll: unexpected revents=0x%x\n", (unsigned int)pfd.revents);
        return -1;
    }

    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;

    if(xioctl(cap->fd, VIDIOC_DQBUF, &buf) == -1){
        if(errno == EAGAIN){
            return 0;
        }
        perror("VIDIOC_DQBUF");
        return -1;
    }

    if(buf.index >= cap->nb_buffers){
        fprintf(stderr, "[cap] DQBUF bad index %u\n", buf.index);
        return -1;
    }

    frame->index = (int)buf.index;
    frame->data = cap->buffers[buf.index].start;
    frame->bytesused = (size_t)buf.bytesused;
    frame->sequence = buf.sequence;

    return 1;
}

int v4l2_capture_put_frame(V4l2Capture *cap, int index){//这里相比之下要更好理解，就是先判断还的箱子是不是之前借的，然后，咦？这里怎么还要v4l2_buffer啊，哦借这个传index让内核知道这个箱子空了可以用了是吧。不过我觉得值得注意的一点应该是箱子实际内容我们是没有手动清空的，应该是采取覆盖写的方式吧，这里只是告诉他可以用了直接覆盖写，那没什么问题我觉得，所以才要严格控制箱子的q和dq，没毛病啊感觉，这里就没有回调，纯buf传进去告诉内核这个index的箱子可以用了就没了吧？
    if(index < 0 || index >= (int)cap->nb_buffers){
        fprintf(stderr, "[cap] QBUF bad index %d\n", index);
        return -1;
    }

    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index = (unsigned int)index;

    if(xioctl(cap->fd, VIDIOC_QBUF, &buf) == -1){
        perror("VIDIOC_QBUF");
        return -1;
    } 
    return 0;
}

void v4l2_capture_stop(V4l2Capture *cap){
    if(cap->fd >= 0 && cap->streaming){
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if(xioctl(cap->fd, VIDIOC_STREAMOFF, &type) == -1){
            perror("VIDIOC_STREAMOFF");
        }
        cap->streaming = 0;
    }
}

void v4l2_capture_close(V4l2Capture *cap)
{
    v4l2_capture_stop(cap);

    for (unsigned int i = 0; i < cap->nb_buffers; i++)
    {
        if (cap->buffers[i].start != NULL)
        {
            munmap(cap->buffers[i].start, cap->buffers[i].length);
            cap->buffers[i].start = NULL;
            cap->buffers[i].length = 0;
        }
    }
    cap->nb_buffers = 0;

    if (cap->fd >= 0)
    {
        close(cap->fd);
        cap->fd = -1;
    }
}