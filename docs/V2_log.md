log1 （11.10-11.11 · 阶段A 编码器开门 · h264_encoder.c 全注释疑问）

问题1：AVCodec 干什么的？"说明书"这个说法绕半天，到底是个啥？libx264 又是什么，编码器种类吗？
解决：libx264 是个独立的开源项目，实现"把 YUV 帧压成 H.264 码流"的算法，编译成库发布。
      FFmpeg 本身不带它，编译 FFmpeg 时 --enable-libx264 把它当插件挂进来。挂进来后 FFmpeg
      内部有一张编译期生成的全局花名册，libx264 登记为一个 const AVCodec 结构体，name 字段
      填的就是 "libx264"——这发生在你的程序运行之前。
      所以"说明书"没有玄的：就是这张花名册上现成的一项。avcodec_find_encoder_by_name("libx264")
      = 按名字翻表，把现成那项的地址递给你。不开新内存、不复制、你一个成员都不写，所以永远不
      free 它。说明书上能查的：name（名字）、pix_fmts（它能吃哪些像素格式的白名单，open2 校验
      你填的 420P 就查它）、capabilities（能力位，libx264 有 DELAY 位 = 输出晚于输入，所以收尾
      必须 flush）。


问题2：AVCodecContext"根据说明书开个新机器"太抽象，能不能具体点？
解决：开机器一点都不玄，alloc_context3 内部就干三件事：
      ① malloc 一块 sizeof(AVCodecContext) 大小的内存并清零（全零 = 什么参数都没设）；
      ② 把说明书地址记在 ctx->codec 字段里（记住自己是照谁开的，open2 校验要用）；
      ③ 按说明书类型挂一块 priv_data 私有选项区（见问题15）。
      "机器" = 一块结构体内存 + 挂着的小口袋。open2 之前它真的什么都不是——真正能编码的
      x264 引擎要等点火（open2）才建。


问题3：av_strerror 干什么的？
解决：FFmpeg 的错误码是负数（AVERROR 开头），不能走 perror（那是给 errno 用的，两套体系）；
      av_strerror 把数字翻成人话填进 buf，打印出来。where 参数是自己传的出错位置标签。


问题4：use_global_header 干什么的？GLOBAL_HEADER 这个宏又是什么意思？（我猜是
      "SPS/PPS 自己指定、分辨率这些自己指定"？）
解决：两个纠正 + 一个拆解。
      拆解宏：avctx->flags 是位标志集合——每个 bit 是一个开关。AV_CODEC_FLAG_GLOBAL_HEADER
      是 FFmpeg 预定义的掩码常量（代表其中某个 bit），|= 就是把那个 bit 立成 1、不动其他位
      （flags 从 0b0000 变 0b0001 这种）。
      它管的状态只有一个：SPS/PPS 的存放位置，不是内容——
      1 = x264 算好后交给 FFmpeg 挂在 ctx->extradata（带外，MP4/RTSP 有文件头可放）；
      0 = x264 自己塞进码流每个关键帧前面（带内，裸流没有文件头概念）。
      纠正猜测：不是"SPS/PPS 自己指定"——分辨率/帧率这些参数你在 avctx 上早就指定了，
      GLOBAL_HEADER 管的是"开局说明书放哪"。
      use_global_header 是自己接口的参数名，作用只是把"输出到哪"从 main 传进来：
      main 存裸流传 0、存 MP4 传 1，open 里把它翻译成上面那个宏。


问题5：calloc 是不是更好用？会"自动 free"？
解决：纠错——calloc 不自动 free！它和 malloc 只有两点区别：
      ① calloc(n, size) 分配后把内存清零；malloc(size) 的内存是垃圾值，要自己 memset；
      ② 参数形式不同。
      释放完全一样：都要 free()，不 free 都泄漏。这世上没有"自动 free"的普通堆内存
      （AVBufferRef 的引用计数是另一套机制，unref 减到 0 才真放，也不是自动）。
      以前的结构体初始化用 calloc 完全可以，全零状态更可预期，很多风格也推荐。malloc 的意义：
      不需要清零的大块内存省一次 memset，以及配合 realloc 扩容。


问题6：framerate 到底给谁看？time_base 和它什么关系？
解决：time_base = 尺子（1 格 = 1/30 秒，编码器拿它换算 pts，内用）；framerate = 名牌
      （每秒 30 帧，{fps,1} = 30/1，贴给外面看的声明，不参与编码，外用）。
      谁看 framerate、什么时候用——三处：
      ① ffprobe out.mp4 输出里的 avg_frame_rate: 30/1 这一行，源头就是它，MP4 封装时写进
        轨道头盒子；
      ② 播放器估时长：MP4 里存了"总帧数 300 + 帧率 30fps"，播放器不用解完文件就知道
        时长 = 300/30 = 10 秒，进度条直接画出来；
      ③ 流媒体平台/工具的元数据校验。
      不设的后果：编码照样跑、画面节奏照样对（节奏由 pts 决定），但 ffprobe 的
      avg_frame_rate 不对、时长估算靠猜——元数据对不上账。
      类比：快递箱上贴的"易碎品"标签——不贴货也不会碎，但分拣的人不知道。


问题7：max_b_frames=0——之前学过关 B 帧是压缩手段，原来这里就开始用了？
解决：小纠：关 B 帧的主因不是压缩，是延迟。B 帧像"要对照前后两页才看得懂的批注"——编第 5 帧
      要等第 6/7 帧先到才能动手。摄像头实时流画面出来就要发，攒帧等不起，且编码顺序和显示
      顺序错开（DTS≠PTS）。真实收益排序：降延迟 > 省 CPU/内存 > 压缩率（B 帧其实能压得更小，
      但实时不要）。本地存档才用 B 帧换压缩率。


问题8：bit_rate 就是之前学的码率控制 CRF 吧？（后修正：之前学的其实是 CBR？那 ABR 是什么，
      这里到底是哪种？）
解决：CRF/CBR/ABR 是"码率控制"大类下的三种模式：
      ① CRF（恒定质量因子）：你给质量等级 0~51（23 默认），x264 自动决定用多少码率达到
        这个质量。画质恒定，文件大小不可预测。适合本地存档。
      ② ABR（平均码率）：你给目标（2Mbps），x264 长时间尺度上围绕它浮动——画面爆炸时
        糊一点守预算，画面简单时省着用。适合带宽可预期的场景（推流）。
      ③ CBR（严格恒定）：一秒都不许超。需要 rc_max_rate + rc_buffer_size + nal-hrd 一套
        组合拳，x264 只能近似做。适合弱网/硬带宽限制。
      确认：avctx->bit_rate 这个字段实现的就是 ABR，V2 用它为 V3 推流铺路。
      CRF 与它二选一，同设时 CRF 赢、bit_rate 被无视。


问题9：preset/veryfast 是 FFmpeg 自己的档？有哪些档？x264 其他选项又是什么？
解决：preset = "力气档位"，是 x264 的（不是 FFmpeg 的），控制编一帧花多大力气（运动估计
      搜多大范围、模式决策试多少方案）。十档：ultrafast / superfast / veryfast / faster /
      fast / medium(默认) / slow / slower / veryslow / placebo——越慢压缩率越高。
      实时约束：30fps 每帧只有 33ms 预算，medium 都可能编不过来，veryfast 是安全档。
      其他选项全集（字典 4.1.7 有整表）：tune（场景开关包：zerolatency 关缓冲零延迟推流用 /
      fastdecode 老设备 / film / animation）、crf（质量因子 0~51，每 +6 体积约减半）、
      profile（baseline 禁 B 帧最兼容 / main / high 压缩率最好）、level（能力承诺，平台校验
      用）、g（= gop_size 同一东西两个入口）、bf（= max_b_frames）、qp/qmin/qmax/lookahead。


问题10：priv_data 是什么？编码器在代码里面到底是啥？怎么结构体里还有"给编码器的私人口袋"？
解决：核心认知——"编码器"在代码里 = libx264.so 这个库里的一堆 C 函数 + x264 自己的上下文
      结构体。x264 的内部结构体在 x264 自己的头文件里，FFmpeg 的头文件根本看不见它（不透明）。
      你从头到尾没直接碰 x264：调 avcodec_send_frame 时 FFmpeg 内部转手调 x264 的编码函数。
      AVCodecContext 是 FFmpeg 的通用面板，所有编码器共用一套成员。但 x264 自家几十个选项
      （preset/crf/tune）通用面板塞不下——面板上没有 preset 这个旋钮。FFmpeg 的办法：面板上
      留一个 void* 万能挂口 = priv_data，alloc 时按说明书类型给 x264 挂一块它自己的选项表。
      av_opt_set(priv_data, "preset", "veryfast", 0) = 往 x264 自己的小本本上写一条键值纸条。
      类比：酒店前台（FFmpeg）管标准服务（width/height/bit_rate 通用旋钮），但每家酒店后面的
      厨房（x264）有自己的调味罐（preset/tune），前台货架没有——所以给厨房单独开个储物间
      （priv_data），你写纸条进去让厨房照做。


问题11：open2 必须要吗？"不允许再改参数"？extradata 到底是啥？SPS/PPS 是谁算的？
      代码里根本没看到计算的代码。
解决：必须。它是整个流程唯一真正创建 x264 引擎的点，点火干三件事：
      ① 校验参数（width/pix_fmt 查说明书白名单，不合法直接拒绝）；
      ② 真的 malloc 出 x264 编码引擎 + 内部帧队列（这就是收尾必须 flush 的原因——队列里
        可能还压着货）；
      ③ GLOBAL_HEADER 置位时，x264 初始化完顺手把 SPS/PPS 算好写进 ctx->extradata。
      SPS/PPS 谁算的：看不到代码是正常的——它在 libx264 内部。链条：open2 点火 → FFmpeg
      调 x264 的初始化函数 → x264 按你填的参数（640×480、30fps、high profile）套 H.264
      标准的语法模板，生成符合规范的 SPS/PPS 二进制串 → FFmpeg 拷进 ctx->extradata。
      你只干两件事：填参数（原料）+ 立 flag（决定成品放哪）。类比：你填表，x264 按公文格式
      打印成正式文件，FFmpeg 把文件放进档案袋（extradata）。
      extradata = "extra data"额外数据 = 那份 SPS/PPS 开局说明书本体，挂在码流之外存在 ctx
      里的一块内存。解码器没拿到它，后面码流全是乱码。MP4 模式下它会被拷进文件头 avcC 盒子。
      open2 后可打印 extradata_size，应 >0；=0 说明 flag 没生效，立即停。
      "点火后面板焊死"——对，open2 后改参数不生效（有的报错有的静默忽略，后者最恶心）。
      关于"FFmpeg 老是自己干了这干了那我看不懂"：边界就一条——你给它合法参数和原料（YUV 帧），
      它给你正确的码流。和 V1 的 V4L2 驱动一个道理：ioctl 背后驱动干了多少你也没看。你要能
      口述"它干了哪三件事"（上面三点），不用懂内部怎么实现（那是 libx264 源码级）。


问题12：close 里三个 free 全是 FFmpeg 特有 API，为什么不能用 free？只有 avctx 看得懂。
解决：因为这三个东西内部都还挂着别的 malloc，直接 free 只放外壳其余全漏：
      ① sws_freeContext(enc->sws)：翻译官内部有自己的工作缓冲（格式转换临时内存/查表）。
        注意它参数是一级指针——不会帮你置 NULL；
      ② av_frame_free(&enc->frame)：二级指针。frame 的 data[0..2] 指着三块像素内存
        （get_buffer 铺的），连壳带像素一起放，最后 *p=NULL（重复调用安全）；
      ③ avcodec_free_context(&enc->avctx)：最大一笔——ctx 本体 + priv_data（x264 选项区）
        + extradata + open2 建的内部引擎和队列，全连着放。所以绝对不要 free(avctx)，更不要
        free(avctx->extradata)——双重释放。
      最后 free(enc)：这是你自己 calloc 的，用 free 没问题。
      规律：FFmpeg 的东西用 FFmpeg 的配套 API 放，自己的用 free——谁分配谁释放。
      收尾顺序 = 分配逆序：sws/frame 是 avctx 的下游耗材，先放耗材 → 拆机器 → 放自己的壳。
      阶段A 的 close 暂不写 sws/frame（那时还是 NULL），阶段B 创建后补两行（已挂账）。


问题13（补录）：pts/time_base 是什么？
解决：pts = Presentation Time Stamp，显示时间戳 = 这帧"第几拍"显示。播放器必须知道每帧
      何时显示：30fps 视频，第 0 帧放第 0 秒、第 1 帧放 1/30 秒。pts 不用秒，是拍号（整数），
      一拍多长由 time_base 定义：{1,30} = 1 拍 = 1/30 秒 → pts=0 是 0 秒、pts=30 是整 1 秒。
      代码里 next_pts++ 就是拍号自增。
      为什么不用 float 秒：浮点累积误差；为什么不用固定毫秒：各层容器单位不同，分数能无损
      换算（V3 的换汇 rescale）。


问题14：find_by_name 返回地址给 AVCodec 成员，这一步为什么？x264 不是个完整软件吗，
      直接调它的 API 不就行了，存内存地址干什么？
解决：绕过 FFmpeg 直接调 x264 完全可行——x264 自己的 API 是 x264_encoder_open /
      x264_encoder_encode / x264_encoder_close（x264.h 里），V5 换瑞芯微 MPP 也是这路数。
      FFmpeg 这层的价值是统一收件口：所有编码器（libx264 / vaapi / nvenc / MPP）共用同一套
      调用口 find→alloc→open2→send_frame→receive_packet→close。
      AVCodec* 的实际用途就三个：①传给 alloc_context3 决定私人口袋按谁开 ②传给 open2 当
      第二参数，FFmpeg 靠它找"x264 家的 init 函数"去调 ③自己查表（pix_fmts 白名单、
      capabilities 能力位）。所以它是"门牌号"——FFmpeg 是大厅，你递门牌，大厅内部转发。
      牌子后续每步都要递，所以必须存着。
      "说明书"就是这家编码器的公开档案（名字/能吃哪些像素格式/能力/私有选项），编译期
      定好的全局数据，运行时只能查不能造。


问题15：priv_data 里记的是"编码器类型"吗？既然 ctx->codec 已经记了 AVCodec 地址，再记
      一个类型干什么？
解决：不是类型，是实例数据——我上一轮抓"类型"这个词做文章了，你的原意是问"是不是又记了
      一遍编码器是谁"，答案是不是。
      ctx->codec     类型 const AVCodec*，指向全局花名册那一项（全局唯一、只读），作用 =
                     告诉后续函数"这家编码器是谁"。
      ctx->priv_data 类型 void*，指向 x264 自己定义的结构体 X264Context（每台机器一份、
                     可写），内容是 { x264_param_t params; x264_t *enc; ... }——params 是
                     x264 的配置单（preset 最终落这里），enc 是引擎本体（open2 才赋值）。
      "传 1 号说明书开 1 号口袋"的实现：alloc 按 codec->priv_data_size 分配口袋尺寸 →
      口袋第一个成员是 const AVClass*（"这张表怎么解释"的元数据）→ av_opt_set 读它拿到
      x264 的选项表 → 按名字 "preset" 查到字节偏移 → 写值。
      一句话：AVCodec 是模具，priv_data 是按模具压出来的那块料——形状由模具定，但料不是模具。


问题16：fps 不就是帧率吗？time_base={1,fps} 表示 1 秒切成 fps 格，正好一帧一格。那
      "1/1000、1/90000 也能表示 30fps"是什么意思？凭什么把 fps 变成不同刻度的尺子？
解决：先确认我的理解——传 30 就是"1 格 = 1/30 秒、每秒 30 帧"，1 格正好 1 帧；传 1000 就是
      "1 格 = 1 毫秒、每秒 1000 帧"，也是 1 格 1 帧。这个理解完全正确，没有错。
      关键是：当前代码把同一个 fps 绑给了两个字段：
      e->avctx->time_base = (AVRational){1, fps};    ← 1 格 = 1/fps 秒
      e->avctx->framerate = (AVRational){fps, 1};    ← 每秒 fps 帧
      所以"1 格 = 1 帧"是这两行绑出来的结果，不是 time_base 的定义。time_base 本身只是
      "pts 的单位"，跟帧率无关。
      那 1/1000、1/90000 是怎么来的：当前函数只有一个 fps 参数，所以这种组合在 V2 里根本
      写不出来（要写得把签名改成两个参数：fps=30 + tb_den=90000）。它只是用来纠正"time_base
      = 帧率的倒数"这个误认——两者是可以拆开的。
      拆开的唯一理由：真实帧间隔不是 time_base 的整数倍。真实采集的间隔是 33.4ms / 32.9ms /
      33.5ms / 33.1ms 这种抖动值，用 {1,30}（每格 33.33ms）记，四帧全记成 pts=1，抖动被
      抹平；用 {1,90000}（每格 11.1µs），记成 3006 / 2961 / 3015 / 2979，抖动保住。帧率还是
      30，framerate 没动，只是 pts 换了个更细的记法。
      结论：V2 保持 {1,fps} 不变，完全够用（pts 是造出来的 next_pts++，假设每帧严格等间隔
      1/30 秒）。1/90000 是 V3/V5 用真实采集时间戳时的事，现在只是概念澄清，不写代码。
      顺带纠正一句：pts 不是"告诉编码器 1 秒 30 帧"——那是 framerate 的事（平均速率）。
      pts 是逐帧的时刻表：这帧第 0 秒、那帧第 0.0334 秒……帧间隔严格相等时可以由帧号推算，
      所以看着多余；真实视频有抖动、要音画对齐、要 seek，就必须每帧给。


问题17：我脑子里没有 V2 的完整流程（对比 epoll 那套 socket→bind→listen→accept→
      epoll_ctl→epoll_wait 很清晰）。
解决：V2 骨架和 V1 完全同构：开门一次 → 循环多次 → 收尾一次。
      【A 开门·一次性】find_encoder(领门牌) → alloc_context3(开空白面板) → 填 avctx 参数
        (width/height/pix_fmt/time_base/framerate/gop/bf/bit_rate) → flags|=GLOBAL_HEADER
        → av_opt_set(preset) → avcodec_open2(点火：建 x264 引擎 + 生成 SPS/PPS)
      【B 每帧循环】fread YUYV(614400B) → sws_scale(YUYV→YUV420P) → frame->pts=next_pts++
        → send_frame → receive_packet 循环收 → 得到 AVPacket
      【C 输出】裸流 fwrite / MP4 rescale_ts + stream_index + av_interleaved_write_frame
      【D 收尾·一次性】send_frame(NULL) → receive_packet 收到 EOF（吐完库存）
        → [MP4] write_trailer → avio_closep → 逆序释放
      对照 V1：open→REQBUFS→QBUF→STREAMON→循环(DQBUF→处理→QBUF)→STREAMOFF→munmap→close。
      "借箱子"换成"建编码器"，骨架一模一样。close 里 sws/frame 属于阶段B，阶段A 不写
      （见挂账区）。


挂账划掉：无（阶段A 未遇真实 bug，全是概念疑问）