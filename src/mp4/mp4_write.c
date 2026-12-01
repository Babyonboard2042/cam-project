#include <stdio.h>
#include <stdlib.h>
#include <libavformat/avformat.h>

#include "mp4_write.h"

struct Mp4Writer{
    AVFormatContext *oc;
    AVStream *st;
    AVRational enc_tb;
};//1看了字典才想起来

static void print_averr(const char *where, int err)
{
    char buf[128];
    av_strerror(err, buf, sizeof(buf));
    fprintf(stderr, "[mp4] %s: %s\n", where, buf);
}

int mp4_writer_open(Mp4Writer **mp, const char *path, AVCodecContext *avctx){//这里开始完全没考虑或者没想到后面两个参数，并且作用直到目前这个注释的代码块为主仍然不知道有什么用
    if(!mp || !path || !avctx){//这里是先造个总表且说明书是mp4的总表再造轨，//1然后把编码器的参数拷到轨里面(这里看了才想起来)。然后不出意外应该紧跟着建时基副本
        fprintf(stderr, "[mp4]: mp4_writer_open pass wrong params\n");
        return -1;
    }

    Mp4Writer *m = calloc(1, sizeof(Mp4Writer));
    if(!m){
        fprintf(stderr, "[mp4]: failed to alloc memory to m\n");
        return -1;
    }

    if (avformat_alloc_output_context2(&m->oc, NULL, "mp4", path) < 0) {
        fprintf(stderr, "[mp4] alloc_output_context2 failed\n");
        mp4_writer_close(&m);
        return -1;
    }

    m->st = avformat_new_stream(m->oc, avctx->codec);//1第二个参数填NULL，那这个参数还有啥用，为什么会与后面的avcodec_parameters_from_context填参数冲突呢，这里是怕编码器的参数和这里开轨的avcodec说明书不一样吗？我以为这里是基于说明书开的轨啊，那这里这个轨其实开的时候其他参数不重要，重要是挂载在这根总线下就可以，我以为是必须基于说明书格式呢。
    if(!m->st){
        fprintf(stderr, "[mp4] avformat_new_stream failed\n");
        mp4_writer_close(&m);
        return -1;
    }

    if(avcodec_parameters_from_context(m->st->codecpar, avctx) < 0){
        fprintf(stderr, "[mp4] avcodec_parameters_from_context failed\n");
        mp4_writer_close(&m);
        return -1;
    }
    //下面的代码功能和语句忘光光了
    m->st->time_base = avctx->time_base;//不是，怎么这里还要赋值一遍这个，下面enc_tb是存副本的我能理解啊
    m->enc_tb = avctx->time_base;

    if(!(m->oc->oformat->flags & AVFMT_NOFILE)){//我有点混乱了，这里这个o'format是什么时候初始化好的，造总线的时候顺带就造好了吗 //1有个大的AVOutputFormat表吗，那些filename之类的寻找都是在找这表里面的啊，然后这里是context2开总表然后按名字找到mp4的那个outputformat然后填入这里的总线的AVOutputFormat结构体？这个结构体后面还有用吗，给谁用，哦下面判断flags那有用
        //
        if(avio_open(&m->oc->pb, path, AVIO_FLAG_WRITE) < 0){
            fprintf(stderr, "[mp4] avio_open %s failed\n", path);
            mp4_writer_close(&m);
            return -1;
        }
    }
    
    AVDictionary *opts = NULL;
    av_dict_set(&opts, "movflags", "+faststart", 0);

    if(avformat_write_header(m->oc, &opts) < 0){
        fprintf(stderr, "[mp4] write_header failed\n");
        av_dict_free(&opts);
        mp4_writer_close(&m);
        return -1;
    } 

    av_dict_free(&opts);

    *mp = m;
    return 0;
}

int mp4_writer_write(Mp4Writer *mp, AVPacket *pkt){
    if(!mp || !pkt){
        fprintf(stderr, "[mp4]: mp4_write pass wrong params\n");
        return -1;
    }

    av_packet_rescale_ts(pkt, mp->enc_tb, mp->st->time_base);
    pkt->stream_index = mp->st->index;
    int ret = av_interleaved_write_frame(mp->oc, pkt);
    if(ret < 0){
        print_averr("av_interleaved_write_frame", ret);
        return -1;
    }
    
    return 0;
}

void mp4_writer_close(Mp4Writer **mp){
    if(!mp || !*mp){
        fprintf(stderr, "[mp4]: mp4_write_close pass wrong params\n");
        return;
    }

    Mp4Writer *m = *mp;
    
    if(m->oc){
        av_write_trailer(m->oc);
        if (!(m->oc->oformat->flags & AVFMT_NOFILE)) {
            avio_closep(&m->oc->pb);                         
        }
        avformat_free_context(m->oc);                      
        m->oc = NULL;
    }
    
    free(m);
    *mp = NULL;
}