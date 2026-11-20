#include "capture/v4l2_capture.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifndef CAM_VERSION
#define CAM_VERSION "dev"
#endif

static volatile sig_atomic_t g_stop = 0;

static void handle_sigint(int sig)
{
    (void)sig;
    g_stop = 1;
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "usage: %s [--version|--help] [dev] [out.yuv] [width] [height] [yuyv|nv12|yuv420p] [frames]\n"
            "  defaults: /dev/video0 out.yuv 640 480 yuyv 300\n", prog);
}

static uint32_t parse_pixfmt(const char *s)
{
    if (strcmp(s, "yuyv") == 0 || strcmp(s, "yuyv422") == 0) {
        return V4L2_PIX_FMT_YUYV;
    }
    if (strcmp(s, "nv12") == 0) {
        return V4L2_PIX_FMT_NV12;
    }
    if (strcmp(s, "yuv420p") == 0 || strcmp(s, "i420") == 0) {
        return V4L2_PIX_FMT_YUV420;
    }
    return 0;
}

static int write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = (const unsigned char *)buf;
    size_t off = 0;

    while (off < len) {
        ssize_t n = write(fd, p + off, len - off);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("write");
            return -1;
        }
        if (n == 0) {
            fprintf(stderr, "write returned 0\n");
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static double monotonic_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--version") == 0) {
        printf("%s\n", CAM_VERSION);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        usage(argv[0]);
        return 0;
    }

    const char *dev = argc > 1 ? argv[1] : "/dev/video0";
    const char *out = argc > 2 ? argv[2] : "out.yuv";
    int width = argc > 3 ? atoi(argv[3]) : 640;
    int height = argc > 4 ? atoi(argv[4]) : 480;
    const char *fmtstr = argc > 5 ? argv[5] : "yuyv";
    int want_frames = argc > 6 ? atoi(argv[6]) : 300;

    uint32_t pixelformat = parse_pixfmt(fmtstr);
    if (pixelformat == 0) {
        fprintf(stderr, "unknown pixel format: %s\n", fmtstr);
        usage(argv[0]);
        return 2;
    }
    if (width <= 0 || height <= 0 || want_frames <= 0) {
        fprintf(stderr, "width, height, frames must be positive\n");
        return 2;
    }

    signal(SIGINT, handle_sigint);

    V4l2Capture cap;
    if (v4l2_capture_open(&cap, dev, width, height, pixelformat, 4) == -1) {
        return 1;
    }

    printf("[run] cam_project %s | %dx%d | frames=%d | out=%s\n",
           CAM_VERSION, cap.width, cap.height, want_frames, out);

    if (v4l2_capture_start(&cap) == -1) {
        v4l2_capture_close(&cap);
        return 1;
    }

    int ofd = open(out, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (ofd == -1) {
        perror("open output");
        v4l2_capture_close(&cap);
        return 1;
    }

    double t0 = monotonic_sec();
    int got = 0;
    int timeouts = 0;
    size_t bytes = 0;
    uint32_t last_seq = 0;
    int warned_bytesused = 0;
    int bad_frames = 0;

    while (got < want_frames && !g_stop) {
        V4l2Frame f;
        int r = v4l2_capture_getframe(&cap, &f, 2000);

        if (r == -1) {
            fprintf(stderr, "[run] getframe error after %d frames\n", got);
            break;
        }
        if (r == 0) {
            if (++timeouts >= 3) {
                fprintf(stderr, "[run] 3 consecutive timeouts, device stalled\n");
                break;
            }
            continue;
        }
        if (r == 2) {
            bad_frames++;
            timeouts = 0;
            last_seq = f.sequence;
            continue;
        }
        timeouts = 0;
        last_seq = f.sequence;

        if (!warned_bytesused && f.bytesused != cap.sizeimage) {
            fprintf(stderr, "[run] WARN: bytesused=%zu sizeimage=%zu\n",
                    f.bytesused, cap.sizeimage);
            warned_bytesused = 1;
        }

        if (write_all(ofd, f.data, f.bytesused) == -1) {
            v4l2_capture_putframe(&cap, f.index);
            break;
        }
        bytes += f.bytesused;

        if (v4l2_capture_putframe(&cap, f.index) == -1) {
            break;
        }

        got++;
        if (got % 30 == 0) {
            double elapsed = monotonic_sec() - t0;
            printf("[run] %d/%d frames | %.2f fps | %zu bytes\n",
                   got, want_frames,
                   elapsed > 0 ? got / elapsed : 0.0,
                   bytes);
            fflush(stdout);
        }
    }

    double elapsed = monotonic_sec() - t0;
    printf("[run] stop: frames=%d bytes=%zu elapsed=%.2fs avg_fps=%.2f\n",
           got, bytes, elapsed, elapsed > 0 ? got / elapsed : 0.0);
    printf("[run] expected_raw_bytes=%zu (frames * sizeimage)\n",
           (size_t)got * cap.sizeimage);
    printf("[run] bad_frames=%d\n", bad_frames);
    if (got > 0) {
        printf("[run] driver_seq_last=%u dropped_est=%d\n",
               last_seq, (int)(last_seq + 1u) - got);
    }

    close(ofd);
    v4l2_capture_close(&cap);
    if (g_stop || got == want_frames) {
        return 0;
    }
    
	fprintf(stderr, "[run] WARN: failed to fetch all frames\n");
    return 1;
}