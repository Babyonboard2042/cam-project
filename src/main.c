#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <sys/types.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <time.h>

#include "capture/v4l2_capture.h"

#ifndef CAM_VERSION
#define CAM_VERSION "dev"
#endif

static int write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = (const unsigned char *)buf;
    size_t off = 0;
    while (off < len)
    {
        ssize_t n = write(fd, p + off, len - off);
        if (n == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }
            perror("Write");
            return -1;
        }
        if (n == 0)
        {
            fprintf(stderr, "write returned 0\n");
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static volatile sig_atomic_t g_stop = 0;

static void handle_sigint(int sig)
{
    (void)sig;
    g_stop = 1;
}

static double monotonic_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int main(int argc, char *argv[])
{
    const char *dev = argc > 1 ? argv[1] : "/dev/video0";
    const char *out = argc > 2 ? argv[2] : "out.yuv";
    int width = argc > 3 ? atoi(argv[3]) : 640;
    int height = argc > 4 ? atoi(argv[4]) : 480;
    int want_frames = argc > 5 ? atoi(argv[5]) : 300;//这些都比较好理解，没传这个参数就用后面的默认参数

    signal(SIGINT, handle_sigint);//然后讲以下的逻辑：SIGINT触发handle_sigint，使g_stop = 1，正常open+start(streaming on)，然后打开out，后面跟flag无则创建，然后可读可写，O_TRUNC打开文件时清空文件
    

    V4l2Capture cap;
    if (v4l2_capture_open(&cap, dev, width, height, V4L2_PIX_FMT_YUYV, 4) == -1)
    {
        return 1;
    }
    if (v4l2_capture_start(&cap) == -1)
    {
        v4l2_capture_close(&cap);
        return 1;
    }

    int ofd = open(out, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (ofd == -1)
    {
        perror("open output");
        v4l2_capture_close(&cap);
        return 1;
    } 

    double t0 = monotonic_sec();//t0获取当前时间，monotonic_sec这个函数感觉应该是计算时间间隔的
    int got = 0;
    int timeouts = 0;
    size_t bytes = 0;

    while (got < want_frames && !g_stop)//got < 需要采集的帧数，且g_stop 为0(即没被ctrl+c阻断过)，开启循环，getframe(就是取满的箱子啊)
    //另外这里返回0有两种可能1poll链表无人就绪2dqbufEAGAIN无数据(这俩不是一个意思吗，都是没取到满箱，突然有点看不懂了，poll挂的就是cap->fd啊)，然后返回一次0timeouts++，超过3次就报错退出循环，总之这里意思是允许有三次无论什么情况导致的上述1poll链表无人就绪2dqbufEAGAIN情况发生，成功了就立马先重置timeouts
    //然后开始write把每帧数据按回传的bytesused大小写入ofd也就是out文件中，且成功一次就bytes+=f.bytesused，然后再putframe还空箱，got++表示一次循环完，最后if判断满30次循环就，不对这里应该是取30帧就打印一轮信息，再调一次monotonic_sec也就是现在时间 - t0(开始时间)，哦这个函数最后是为了打印(怎么称呼？帧率？他返回的是秒和纳秒)，哦就是一轮的帧率，三元运算符我没看全。不过这个got为什么能有一堆小数的？哦是got / elapsed，又没看全，那现在阶段E基本上没问题了吧。
    {
        V4l2Frame f;
        int r = v4l2_capture_get_frame(&cap, &f, 2000);

        if (r == -1)
        {
            fprintf(stderr, "get_frame error after %d frames\n", got);
            break;
        }
        if (r == 0)
        {
            if (++timeouts >= 3)
            {
                fprintf(stderr, "3 consecutive timeouts, device stalled\n");
                break;
            }
            continue;
        }
        timeouts = 0;

        if (write_all(ofd, f.data, f.bytesused) == -1)
        {
            v4l2_capture_put_frame(&cap, f.index);
            break;
        }
        bytes += f.bytesused;

        if (v4l2_capture_put_frame(&cap, f.index) == -1)
        {
            break;
        }

        got++;
        if (got % 50 == 0)
        {
            double elapsed = monotonic_sec() - t0;
            printf("[run] %d/%d frames | %.2f fps  time: %.2f | %zu bytes\n", got, want_frames, elapsed > 0 ? got / elapsed : 0.0, elapsed, bytes);
            fflush(stdout);
        }
    }

    double elapsed = monotonic_sec() - t0;
    printf("[run] stop: frames=%d bytes=%zu elapsed=%.2fs avg_fps=%.2f\n",
           got, bytes, elapsed, elapsed > 0 ? got / elapsed : 0.0);

    close(ofd);
    v4l2_capture_close(&cap);
    return got > 0 ? 0 : 1;
}