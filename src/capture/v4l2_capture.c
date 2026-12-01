#include "v4l2_capture.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int xioctl(int fd, unsigned long request, void *arg)
{
    int r;

    do {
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

int v4l2_capture_open(V4l2Capture *cap, const char *dev,
                      int width, int height, uint32_t pixelformat,
                      unsigned int nbufs)
{
    memset(cap, 0, sizeof(*cap));
    cap->fd = -1;
    snprintf(cap->dev, sizeof(cap->dev), "%s", dev);

    if (nbufs == 0) {
        nbufs = 4;
    }
    if (nbufs > V4L2_MAX_BUFFERS) {
        nbufs = V4L2_MAX_BUFFERS;
    }

    cap->fd = open(dev, O_RDWR | O_NONBLOCK, 0);
    if (cap->fd == -1) {
        perror("open");
        return -1;
    }

    struct v4l2_capability qcap;
    memset(&qcap, 0, sizeof(qcap));
    if (xioctl(cap->fd, VIDIOC_QUERYCAP, &qcap) == -1) {
        perror("VIDIOC_QUERYCAP");
        goto fail;
    }

    printf("[cap] driver=%s card=%s bus=%s\n",
           qcap.driver, qcap.card, qcap.bus_info);

    uint32_t caps = qcap.device_caps ? qcap.device_caps : qcap.capabilities;

    if (!(caps & V4L2_CAP_VIDEO_CAPTURE)) {
        fprintf(stderr, "[cap]: %s is not a video capture device\n", dev);
        goto fail;
    }
    if (!(caps & V4L2_CAP_STREAMING)) {
        fprintf(stderr, "[cap]: %s does not support streaming I/O\n", dev);
        goto fail;
    }

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = (unsigned int)width;
    fmt.fmt.pix.height = (unsigned int)height;
    fmt.fmt.pix.pixelformat = pixelformat;
    fmt.fmt.pix.field = V4L2_FIELD_ANY;

    if (xioctl(cap->fd, VIDIOC_S_FMT, &fmt) == -1) {
        perror("VIDIOC_S_FMT");
        goto fail;
    }

    struct v4l2_format got;
    memset(&got, 0, sizeof(got));
    got.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(cap->fd, VIDIOC_G_FMT, &got) == -1) {
        perror("VIDIOC_G_FMT");
        goto fail;
    }

    printf("[cap] request %dx%d ", width, height);
    print_fourcc(pixelformat);
    printf(" -> negotiated %ux%u ", got.fmt.pix.width, got.fmt.pix.height);
    print_fourcc(got.fmt.pix.pixelformat);
    printf(" bytesperline=%u sizeimage=%u\n",
           (unsigned int)got.fmt.pix.bytesperline,
           (unsigned int)got.fmt.pix.sizeimage);

    if (got.fmt.pix.pixelformat != pixelformat) {
        fprintf(stderr, "[cap]: WARN: driver changed pixelformat\n");
    }
    if (got.fmt.pix.width != (unsigned int)width ||
        got.fmt.pix.height != (unsigned int)height) {
        fprintf(stderr, "[cap]: WARN: driver adjusted geometry\n");
    }

    cap->width = (int)got.fmt.pix.width;
    cap->height = (int)got.fmt.pix.height;
    cap->pixelformat = got.fmt.pix.pixelformat;
    cap->bytesperline = got.fmt.pix.bytesperline;
    cap->sizeimage = got.fmt.pix.sizeimage;

    if (cap->sizeimage == 0) {
        cap->sizeimage = (size_t)cap->bytesperline * (size_t)cap->height;
        fprintf(stderr, "[cap]: WARN: sizeimage=0, fallback to %zu (packed only)\n",
                cap->sizeimage);
    }

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = nbufs;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;

    if (xioctl(cap->fd, VIDIOC_REQBUFS, &req) == -1) {
        perror("VIDIOC_REQBUFS");
        goto fail;
    }
    if (req.count == 0) {
        fprintf(stderr, "[cap]: REQBUFS returned 0 buffers\n");
        goto fail;
    }
    if (req.count > V4L2_MAX_BUFFERS) {
        fprintf(stderr, "[cap]: REQBUFS returned %u > max %d\n",
                req.count, V4L2_MAX_BUFFERS);
        goto fail;
    }

    cap->nb_bufs = req.count;
    printf("[cap] REQBUFS: %u buffers\n", cap->nb_bufs);

    for (unsigned int i = 0; i < cap->nb_bufs; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;

        if (xioctl(cap->fd, VIDIOC_QUERYBUF, &buf) == -1) {
            perror("VIDIOC_QUERYBUF");
            goto fail;
        }

        cap->buffers[i].length = buf.length;
        cap->buffers[i].start = mmap(NULL, buf.length,
                                     PROT_READ | PROT_WRITE,
                                     MAP_SHARED, cap->fd, buf.m.offset);
        if (cap->buffers[i].start == MAP_FAILED) {
            cap->buffers[i].start = NULL;
            perror("mmap");
            goto fail;
        }

        struct v4l2_buffer q;
        memset(&q, 0, sizeof(q));
        q.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        q.memory = V4L2_MEMORY_MMAP;
        q.index = i;
        if (xioctl(cap->fd, VIDIOC_QBUF, &q) == -1) {
            perror("VIDIOC_QBUF");
            goto fail;
        }

        printf("[cap] buffer[%u] len=%u offset=%u mapped=%p\n",
               i, (unsigned int)buf.length, (unsigned int)buf.m.offset,
               cap->buffers[i].start);
    }

    return 0;

fail:
    /* 已持有 fd/mmap 后失败一律走这里：close 统一收尾，避免半初始化泄漏 */
    v4l2_capture_close(cap);
    return -1;
}

int v4l2_capture_start(V4l2Capture *cap)
{
    if (cap->fd < 0) {
        fprintf(stderr, "[cap]: start: device not open\n");
        return -1;
    }

    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if (xioctl(cap->fd, VIDIOC_STREAMON, &type) == -1) {
        perror("VIDIOC_STREAMON");
        return -1;
    }
    cap->streaming = 1;
    return 0;
}

int v4l2_capture_getframe(V4l2Capture *cap, V4l2Frame *frame, int timeout_ms)
{
    if (cap->fd < 0) {
        fprintf(stderr, "[cap]: getframe: device not open\n");
        return -1;
    }

    struct pollfd pfd;
    pfd.fd = cap->fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    int r;
    do {
        r = poll(&pfd, 1, timeout_ms);
    } while (r == -1 && errno == EINTR);

    if (r == -1) {
        perror("poll");
        return -1;
    }
    if (r == 0) {
        return 0;
    }
    if (pfd.revents & POLLERR) {
        fprintf(stderr, "[cap]: poll: POLLERR\n");
        return -1;
    }
    if (!(pfd.revents & POLLIN)) {
        fprintf(stderr, "[cap]: poll: unexpected revents=0x%x\n",
                (unsigned int)pfd.revents);
        return -1;
    }

    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;

    if (xioctl(cap->fd, VIDIOC_DQBUF, &buf) == -1) {
        if (errno == EAGAIN) {
            return 0;
        }
        perror("VIDIOC_DQBUF");
        return -1;
    }

    if (buf.flags & V4L2_BUF_FLAG_ERROR) {
        struct v4l2_buffer q;
        memset(&q, 0, sizeof(q));
        q.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        q.memory = V4L2_MEMORY_MMAP;
        q.index = buf.index;

        if (xioctl(cap->fd, VIDIOC_QBUF, &q) == -1) {
            perror("VIDIOC_QBUF");
            return -1;
        }
        
        frame->index = (int)buf.index;
        frame->sequence = buf.sequence;
        fprintf(stderr, "[cap]: drop corrupt frame seq=%u bytesused=%u\n",
                buf.sequence, buf.bytesused);
        return 2;               /* 坏帧：已还箱，不算错误 */
    }

    if (buf.index >= cap->nb_bufs) {
        fprintf(stderr, "[cap]: DQBUF bad index %u\n", buf.index);
        return -1;
    }

    frame->index = (int)buf.index;
    frame->data = cap->buffers[buf.index].start;
    frame->bytesused = (size_t)buf.bytesused;
    frame->sequence = buf.sequence;
    return 1;
}

int v4l2_capture_putframe(V4l2Capture *cap, int index)
{
    if (cap->fd < 0) {
        fprintf(stderr, "[cap]: putframe: device not open\n");
        return -1;
    }
    if (index < 0 || index >= (int)cap->nb_bufs) {
        fprintf(stderr, "[cap]: QBUF bad index %d\n", index);
        return -1;
    }

    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index = (unsigned int)index;

    if (xioctl(cap->fd, VIDIOC_QBUF, &buf) == -1) {
        perror("VIDIOC_QBUF");
        return -1;
    }
    return 0;
}

int v4l2_capture_stop(V4l2Capture *cap)
{
    if (cap->fd < 0 || !cap->streaming) {
        return 0;                           /* 没开流，不算错误 */
    }

    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    int ret = 0;
    if (xioctl(cap->fd, VIDIOC_STREAMOFF, &type) == -1) {
        perror("VIDIOC_STREAMOFF");         /* 失败也继续清标志，不阻断清理 */
        ret = -1;
    }
    cap->streaming = 0;
    return ret;
}

void v4l2_capture_close(V4l2Capture *cap)
{
    v4l2_capture_stop(cap);

    for (unsigned int i = 0; i < cap->nb_bufs; i++) {
        if (cap->buffers[i].start != NULL) {
            munmap(cap->buffers[i].start, cap->buffers[i].length);
            cap->buffers[i].start = NULL;
            cap->buffers[i].length = 0;
        }
    }
    cap->nb_bufs = 0;

    if (cap->fd >= 0) {
        close(cap->fd);
        cap->fd = -1;
    }
}