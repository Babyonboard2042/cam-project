#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "encode/h264_encoder.h"
#include "mp4/mp4_write.h"

/* V1 存货：定长写 */
static int write_all(FILE *fp, const void *buf, size_t len)
{
    const unsigned char *p = (const unsigned char *)buf;
    size_t off = 0;
    while (off < len) {
        size_t n = fwrite(p + off, 1, len - off, fp);
        if (n == 0) {
            if (ferror(fp)) { perror("fwrite"); return -1; }
            fprintf(stderr, "fwrite returned 0\n");
            return -1;
        }
        off += n;
    }
    return 0;
}

/* V1 存货：单调时钟 */
static double monotonic_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void usage(void)
{
    fprintf(stderr, "usage: cam_app <in.yuv> <out.h264|out.mp4> <h264|mp4> [frames] [fps]\n");
}

/* 写出一个包：MP4 走码头，裸流走 fwrite；写完 unref（muxer 接管时再 unref 是幂等兜底） */
static int write_one_packet(Mp4Writer *mux, FILE *ofp, AVPacket *pkt, size_t *out_bytes)
{
    size_t n = (size_t)pkt->size;    /* 先记下：muxer 接管后 pkt 会被置空 */
    if (mux) {
        if (mp4_writer_write(mux, pkt) == -1) return -1;
    } else {
        if (write_all(ofp, pkt->data, n) == -1) return -1;
    }
    *out_bytes += n;
    av_packet_unref(pkt);
    return 0;
}

/* 收干编码器库存：循环 receive 到暂时无包 */
static int drain(H264Encoder *enc, AVPacket *pkt, Mp4Writer *mux, FILE *ofp,
                 int *written, size_t *out_bytes)
{
    int r;
    while ((r = h264_encoder_receive(enc, pkt)) == 1) {
        if (write_one_packet(mux, ofp, pkt, out_bytes) == -1) return -1;
        (*written)++;
    }
    return r < 0 ? -1 : 0;
}

int main(int argc, char *argv[])
{
    if (argc < 4) { usage(); return 1; }

    const char *in_path = argv[1];
    const char *out_path = argv[2];
    const char *fmt = argv[3];
    int want_frames = argc > 4 ? atoi(argv[4]) : 300;
    int fps = argc > 5 ? atoi(argv[5]) : 30;

    int is_mp4 = strcmp(fmt, "mp4") == 0;
    int is_h264 = strcmp(fmt, "h264") == 0;
    if (!is_mp4 && !is_h264) { usage(); return 1; }

    static const int WIDTH = 640, HEIGHT = 480;
    size_t frame_bytes = (size_t)WIDTH * HEIGHT * 2;   /* YUYV 614,400 */

    FILE *fp = fopen(in_path, "rb");
    if (!fp) { perror("fopen input"); return 1; }

    H264Encoder *enc = NULL;
    Mp4Writer *mux = NULL;
    FILE *ofp = NULL;
    uint8_t *buf = NULL;
    AVPacket *pkt = NULL;
    int rc = 1;

    if (h264_encoder_open(&enc, WIDTH, HEIGHT, fps, is_mp4, 2000000L) == -1) goto fail;

    if (is_mp4) {
        if (mp4_writer_open(&mux, out_path, h264_encoder_avctx(enc)) == -1) goto fail;
    } else {
        ofp = fopen(out_path, "wb");                     /* 裸流：SPS/PPS 带内 */
        if (!ofp) { perror("fopen output"); goto fail; }
    }

    buf = malloc(frame_bytes);
    pkt = av_packet_alloc();
    if (!buf || !pkt) { fprintf(stderr, "alloc failed\n"); goto fail; }

    double t0 = monotonic_sec();
    int got = 0;
    int written = 0;
    size_t out_bytes = 0;

    while (got < want_frames) {
        size_t n = fread(buf, 1, frame_bytes, fp);
        if (n < frame_bytes) {                           /* 焊死：整帧读，短读即停 */
            fprintf(stderr, "[run] input ends early: got %zu/%zu bytes at frame %d\n",
                    n, frame_bytes, got);
            break;
        }

        int r;
        while ((r = h264_encoder_send(enc, buf, n)) == 1) {   /* 工厂满：drain 到能收，再重发同一帧 */
            if (drain(enc, pkt, mux, ofp, &written, &out_bytes) == -1) goto fail;
        }
        if (r == -1) goto fail;
        got++;
        if (drain(enc, pkt, mux, ofp, &written, &out_bytes) == -1) goto fail;

        if (got % 60 == 0) {
            double el = monotonic_sec() - t0;
            printf("[run] %d frames | %.2f fps | out %zu bytes\n",
                   got, el > 0 ? got / el : 0.0, out_bytes);
            fflush(stdout);
        }
    }

    if (h264_encoder_flush(enc) == -1) fprintf(stderr, "[run] flush failed\n");
    if (drain(enc, pkt, mux, ofp, &written, &out_bytes) == -1) goto fail;

    double el = monotonic_sec() - t0;
    printf("[run] stop: frames=%d packets=%d out_bytes=%zu elapsed=%.2fs\n",
           got, written, out_bytes, el);
    rc = got > 0 ? 0 : 1;

fail:
    /* 收尾顺序：pkt → buf → muxer(trailer→avio→free) → encoder(sws→frame→avctx) → fp */
    av_packet_free(&pkt);
    free(buf);
    if (mux) mp4_writer_close(&mux);
    if (ofp) fclose(ofp);
    h264_encoder_close(&enc);
    fclose(fp);
    return rc;
}