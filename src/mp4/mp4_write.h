//这个模块总体是干什么的？封装成mp4格式然后播放？之前V1输出是.yuv裸流文件，这里是封装成mp4格式的？感觉理解应该没错，封装成这个格式，是为了更适配普遍的播放器吧，不然一直ffplay播放也太变态了？
//哎哟，我MP4的结构体和api都忘光光了，这个不打紧回去看一眼叫什么
#ifndef MP4_WRITER_H
#define MP4_WRITER_H

#include <libavcodec/avcodec.h>

typedef struct Mp4Writer Mp4Writer;

int mp4_writer_open(Mp4Writer **mp, const char *path, AVCodecContext *avctx);

int mp4_writer_write(Mp4Writer *mp, AVPacket *pkt);

void mp4_writer_close(Mp4Writer **mp);

#endif