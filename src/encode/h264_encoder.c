#include <stdio.h>
#include <stdlib.h>
#include <libavutil/avutil.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>

#include "h264_encoder.h"

//现在开始盲写回顾V2内容，普通注释表示我写过程中的疑问或者理解，//1这种前面带1的注释表示翻阅过字典后写的回答或者理解
struct H264Encoder
{
    const AVCodec *codec;//滑铁卢了，AVCodec这些结构体是哪个头文件的都不知道  
    AVCodecContext *avctx; 
    struct SwsContext *sws;//1妈的漏头文件了，我说呢，对了，你把常见的，至少是这里用到的结构体和api对应头文件先列出来，按表格：头文件名字->作用(其中函数功能主要是干什么的)->对应结构体->对应api //然后为什么定义成普通变量还报错，定义成指针变量不报错，因为是不透明类型？
    AVFrame *frame;
    int64_t next_pts;
    int width;
    int height;
};

static void print_averr(const char *where, int err)
{
    char buf[128];
    av_strerror(err, buf, sizeof(buf));
    fprintf(stderr, "[enc] %s: %s\n", where, buf);
}

//============A============
int h264_encoder_open(H264Encoder **out, int width, int height, int fps, int use_global_header, long bit_rate){
    if(!out || width <= 0 || height <= 0 || fps <= 0 ||bit_rate < 0){
        fprintf(stderr, "[enc]: encoder_open pass wrong params\n");
        return -1;
    }
    *out = NULL;

    H264Encoder *e = calloc(1, sizeof(*e));
    if(!e){
        fprintf(stderr, "[enc]: Failed to alloc memory to e\n");
        return -1;
    }

    e->codec = avcodec_find_encoder_by_name("libx264");//有必要每个这种分配语句都有错误处理分支吗，感觉有必要 //1 666这里返回值还是const类型
    if(!e->codec){
        fprintf(stderr, "[enc]: Encoder 'libx264' not found.\n");
        h264_encoder_close(&e);
        return -1;
    }

    e->avctx = avcodec_alloc_context3(e->codec);//先开机器再填格式吧
    if(!e->avctx){
        fprintf(stderr, "[enc]: avcodec_alloc_context3 failed\n");
        h264_encoder_close(&e);
        return -1;
    }
    e->avctx->width = width;
    e->avctx->height = height;
    e->avctx->pix_fmt = AV_PIX_FMT_YUV420P;//下面填格式就width* height，pix_fmt还知道怎么填，time_base和bit_rate知道有但是不知道怎么填了，然后别的格式就想不起来了都，回去看一眼了
    e->avctx->time_base = (AVRational){1, fps};//1pts刻度
    e->avctx->framerate = (AVRational){fps, 1};//1帧率
    e->avctx->gop_size = fps * 2;
    e->avctx->max_b_frames = 0;
    e->avctx->bit_rate = bit_rate;

    if (use_global_header) {
        e->avctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;//又有点忘记了，记得是SPS/PPS相关的  //1哦早就算好了？不对sps/pps有些是自己指定的，有些是算的吧，总之是指把算的存放到：1` = x264 算好后交给 FFmpeg 挂在 `ctx->extradata`（带外，MP4/RTSP 有文件头可放），0` = x264 自己塞进码流每个关键帧前面（带内，裸流没有文件头概念）。这个所谓的能接收信息的这个文件头可能需要讲讲，总之后面用MP4这里肯定要为1啊
    }
    if(av_opt_set(e->avctx->priv_data, "preset", "veryfast", 0) < 0){//这里是首先avctx是x264的格式机器，往x264里面的priv_data字段选参数吧，不是说对avctx机器本身的priv_data选参数吧，不对，这个机器本身的参数就是对应x264也就是格式机器的，总之我的意思是这里priv_data是依据说明书决定的，比如264或者265，不是说空机器本身的priv_data决定的
        fprintf(stderr, "[enc]: av_opt_set failed\n");
        h264_encoder_close(&e);
        return -1;
    }
    int ret = avcodec_open2(e->avctx, e->codec, NULL);//点火，开启真正的编码器，不过这里参数，第三个参数flags不太记得填什么了 //1怪不得，填NULL啊
    if(ret < 0){    
        print_averr("avcodec_open2\n", ret);
        h264_encoder_close(&e);
        return -1;//1怪不得必须要ret接收返回值
    }


//============B============
    e->frame = av_frame_alloc();
    if(!e->frame){
        fprintf(stderr, "[enc]: av_frame_alloc failed\n");
        h264_encoder_close(&e);
        return -1;
    }
    e->frame->format = e->avctx->pix_fmt;
    e->frame->width = e->avctx->width;
    e->frame->height = e->avctx->height;//感觉很多初始化字段的盲写中我老是会遗忘或者不知道这里该初始化哪些字段，但是format，width，height这种是知道的

    if(av_frame_get_buffer(e->frame, 32) < 0){
        fprintf(stderr, "[enc]: av_frame_get_buffer failed\n");
        h264_encoder_close(&e);
        return -1;
    }//1我操一直弄错了啊，get_buffer是让frame结构体按其格式YUV420P摆放好三个平面，这里是给这个存数据的结构体存内容的格式给摆放好啊

    e->sws = sws_getContext(e->avctx->width, e->avctx->height, AV_PIX_FMT_YUYV422, e->avctx->width, e->avctx->height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, NULL, NULL, NULL);//这个主要还是转内存排布格式，也就pix_fmt俩不一样
    if(!e->sws){
        fprintf(stderr, "[enc]: sws_getContext failed\n");
        h264_encoder_close(&e);
        return -1;
    }
//============B============


    *out = e;
    return 0;
}
//============A============


//============B============
int h264_encoder_send(H264Encoder *e, const uint8_t *frame_data, size_t len){//send是要干什么，我记得是先open开格式转换器，然后先转换内存排布，再压缩，操有点跟MP4封装搞混了啊，然后是send送帧和接收，这里送帧往哪送接收谁来收呢？
//1进send，开始先make_writeable（上一帧可能被编码器引用，先确保独占。这里编码器是这个格式转换器吗，libx264才是编码器吧，这个会加引用计数吗我记得不会啊？），再sws_scale调格式转换器，哦我懂了，这里是frame_data，之前V1采集的裸帧进来转换格式然后存到AVFrame里面的data字段，然后send这个东西啊，用AVPacket接收，ok有个问题这里为啥要send，receive这步，直接放data字段里面不就可以了吗？
//哦对了，这函数开头的部分一写sws_scale跳出来那些参数就想起来了，stride和另一个数组总之是把字节搬到三个平面，然后get_bufer摆放，这里我需要看原文，我不太记得这里怎么写了
    if(!e || !frame_data){
        fprintf(stderr, "[enc]: encoder_send pass wrong params\n");
        return -1;
    }
    size_t expect = e->avctx->width * e->avctx->height * 2;//之前V1传width，height格式协商有可能被驱动修改，这里传给avctx的，哦应该是V1采集完之后的确认分辨率吧，怪不得这里不用考虑，然后len这个参数有啥用？想判断啥？正常一帧YUYV422原始帧大小确实width*height*2啊，这里len的作用是什么没太懂
    if(expect != len){
        fprintf(stderr, "[enc] short frame: %zu != %zu\n", len, expect);
        return -1;
    }
    
    if(av_frame_make_writable(e->frame) < 0){
        fprintf(stderr, "[enc]: av_frame_make_writable failed\n");
        return -1;
    }
    const uint8_t *src[4] = {frame_data, NULL, NULL, NULL};
    int stride[4] = {e->avctx->width * 2, 0, 0, 0};
    if(sws_scale(e->sws, src, stride, 0, e->avctx->height,  e->frame->data, e->frame->linesize) < 0){//1linesize是之前的get_buffer对齐字节那里自动就填好的包括padding字节的长度
        fprintf(stderr,  "[enc]: sws_scale failed\n");
        return -1;
    }

    e->frame->pts = e->next_pts;//这里next_pts谁填的啊，哦是后面send_frame开始出转换后的帧才开始计数，然后这里next_pts在最开始随着calloc创建已经初始化为1了
    int ret = avcodec_send_frame(e->avctx, e->frame);//这里我知道，而且这个send才是真正的H264编码，真正的压缩，这里avctx编码器才真正开始工作
    if(ret == AVERROR(EAGAIN)){
        return 1;
    }
    if(ret < 0){
        print_averr("send_frame\n", ret);
        return -1;
    }
    e->next_pts++;
    return 0;
}

int h264_encoder_receive(H264Encoder *e, AVPacket *pkt){
    if(!e || !pkt){
        fprintf(stderr, "[enc]: encoder_receive pass wrong params\n");
        return -1;
    }
    int ret = avcodec_receive_packet(e->avctx, pkt);//咦？还有receive_frame函数？这个干什么的，区别只是单纯写入不同结构体和字段吗，对了这里为什么要用packet接收
    if(ret == AVERROR(EAGAIN) || ret == AVERROR_EOF){//怎么又有()的又有_的？
        return 0;
    }
    if(ret == 0){
        return 1;
    }
    print_averr("receive_packet\n", ret);
    return -1;
}
//============B============


//============C============
int h264_encoder_flush(H264Encoder *e){//这里我知道是保持一直send把包推完
    if(!e){
        fprintf(stderr, "[enc]: encoder_flush pass wrong params\n");
        return -1;
    }
    int ret = avcodec_send_frame(e->avctx, NULL);
    if(ret < 0 && ret != AVERROR_EOF){
        print_averr("flush send NULL", ret);
        return -1;
    }
    return 0;
}//这里难道要一直开着机吗，在main里面会断吧应该？还是说这里就是这样？
//============C============


//============A============
void h264_encoder_close(H264Encoder **enc){
    if(!enc || !*enc){
        return;
    }
    H264Encoder *e = *enc;
    if(e->frame){
        av_frame_free(&e->frame);
    }
    if(e->sws){
        sws_freeContext(e->sws);
    }
    if(e->avctx){
        avcodec_free_context(&e->avctx);//1参数还是二级指针
    }
    free(e);
    *enc = NULL;
}

AVCodecContext *h264_encoder_avctx(H264Encoder *enc){
    return enc ? enc->avctx : NULL;
}
//============A============