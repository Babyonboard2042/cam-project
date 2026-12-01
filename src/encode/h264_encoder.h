#ifndef H264_ENCODER__H
#define H264_ENCODER__H

#include <libavcodec/avcodec.h>

typedef struct H264Encoder H264Encoder;

int h264_encoder_open(H264Encoder **out, int width, int height, int fps, int use_global_header, long bit_rate);

int h264_encoder_send(H264Encoder *e, const uint8_t *frame_data, size_t len);

int h264_encoder_receive(H264Encoder *e, AVPacket *pkt);

int h264_encoder_flush(H264Encoder *e);

void h264_encoder_close(H264Encoder **enc);

AVCodecContext *h264_encoder_avctx(H264Encoder *enc);

#endif