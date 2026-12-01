====================================================
log1 · v4l2_capture.h 三个结构体初印象
日期：2026-11-04（阶段A前）
====================================================

【大方向】
- 头文件里三个自定义结构体都不是 V4L2 官方的
- V4L2 官方只有：v4l2_capability / v4l2_format / v4l2_buffer
- 分层：
    内核 v4l2_buffer      柜格身份证，ioctl 信封
      --index-->  V4l2MmapBuffer  应用侧钥匙账本（start + length）
      -->         V4l2Capture     整台设备的总状态包（open 时填满，所有函数共用）
    V4l2Frame = 单帧出货单（get_frame 交给下游的快照）
- 一帧的信息在 V4l2Frame，不在 V4l2Capture

【V4l2MmapBuffer】
- start         挂账①：指向某处？不是"取 buffer 来存数据"吗，为什么还要指定位置？
- length        buffer 长度   ✅
- 为什么没data  同挂账①：像链表管理器但只有起点+长度（数据本体不在结构体里，先记这个反直觉点）

【V4l2Capture —— 设备总状态】
- fd            指向 video0 的连接，所有 ioctl 走它   ✅
- dev           "备份"？看不懂   挂账②
- width/height  分辨率   ✅
- pixelformat   像素格式 = Step2 的 YUYV/NV12/420P 排布那套，FourCC 是排布的四字名   ✅
- bytesperline  每行多少字节，用法不懂   挂账③
- sizeimage     一帧总字节   ✅
- nb_buffers    实际租到的柜数——驱动会砍价，不一定全给   ✅ aha
- buffers[8]    借与还那批 buffer 的应用侧登记本；8 是自设上限，非内核限制   ✅
- streaming     开关：=1 表示 STREAMON 已调、数据允许流过来   ✅（兼防重复 start/stop）

【V4l2Frame —— 单帧出货单】
- index      不是第几帧，是柜格编号，还箱用   挂账④（还箱闭环）
- data       纠偏：data 是指针，指向共享内存那一格，结构体不装数据本体
- bytesused  有效字节数（不是"用过的"）   ✅
- sequence   帧序号，每帧 +1，跳号 = 丢帧   ✅ aha

【挂账清单】（预期后面阶段自然解开，没解开再回来查）
1. start 指向什么 / 为什么没 data —— 阶段 C（QUERYBUF + mmap 词条）
2. dev 备份干嘛用 —— 阶段 F（报错打印时见真身）
3. bytesperline 用法 —— 阶段 E（写文件 / 字节对账）
4. index → put_frame 还箱闭环 —— 阶段 D


====================================================
log2 · 阶段A上半场：xioctl / open / dev
日期：2026-11-04（吃饭前）
====================================================

【xioctl 的 do-while】
- 误读：以为"循环开设备"、循环只是方便判 EINTR
- 正解：循环在 ioctl 上，它就是 EINTR 重试本体
  ioctl 被信号打断 → 返回 -1 + EINTR（不是设备出错）→ do-while 再调一次
- 只判不重试的后果：采集途中一次普通信号 = 误判设备故障退出
- 用法不挂账 → API 字典词条一

(void)width;
(void)height;
(void)pixelformat;
(void)nbufs; 
// 这里是告诉编译器不用这个参数，-Wextra 会开启非常严格的警告，其中就包括 -Wunused-parameter。也就是说，如果你定义了一个函数参数，但在函数体里从头到尾都没用过它，编译器就会给你弹出一大堆黄字警告
// 为什么你这里要有这个参数，却又不使用它？这是为了保持接口（API）的通用性和未来扩展性，现在的代码还在第一阶段
//后续真的用到了，会怎样？完全没问题。(void)参数名; 只是一个普通表达式语句，它的作用仅仅是在“当前编译单元”里“消费”一下这个变量。

【memset(cap, 0, sizeof(*cap))】
- 自我纠偏：sizeof(*cap) 是解引用后的结构体大小，不是指针大小 ✅
- 模式沉淀：往后每个 VIDIOC 的结构体也 = {0} 清零——内核要读每个字段，脏内存 → EINVAL

【cap->dev（log1 挂账② → 已拆）】
- 传入参数 dev = "/dev/video0"（main 从 argv 传）
- cap->fd = 按门牌开出来的连接编号（fd 只认编号不认名字）
- cap->dev = 门牌文字抄一份进结构体：
  1. 参数是调用方的内存，返回后不保证还在 → 结构体必须自包含
  2. 报错时 perror 不会说案发设备是 video0 还是 video1
  3. 将来多摄像头靠它区分实例
- 一句话：fd 是连接本身，dev 是连接的名片
- snprintf 不用 strcpy：路径超 63 字符时截断，不越界

【半成品对账（阶段A未完）】
- cap->fd = -1 先行     ✅ 好习惯（防 goto fail 误关随机 fd）
- O_RDWR | O_NONBLOCK   ✅ 对齐决策 7（非阻塞 + poll）
- 函数尾部 return       ⚠️ 还没有——QUERYCAP 写完补 return 0
- 断言 1                ⏳ 差 QUERYCAP + 能力位判断（device_caps 优先）+ printf driver/card

【log1 挂账进度】
1. start 指向什么 / 为什么没 data —— 阶段 C
2. dev 备份 —— ✅ 已拆（本 log）
3. bytesperline 用法 —— 阶段 E
4. index → put_frame 还箱闭环 —— 阶段 D


====================================================
log3 · 阶段A下半场：QUERYCAP / 能力位 / CMake 骨架
日期：2026-11-05
====================================================

【snprintf 真身】
- 误问：为什么不直接赋值 → 不能，char[64] 数组不能整体赋值（数组名非可修改左值）
- char 数组的"赋值" = 拷贝，snprintf 就是宽度封顶+保 '\0' 的拷贝
- 若字段改 char* 可直接赋值，但只存地址不存内容 → 悬垂，违背结构体自包含
- 确认：/dev/video0 只是路径字符串，一切皆文件，文本代表硬件

【memset 机械层】
- 三参 = 起始地址/值/字节数：第一个参数是地址啊
    memset(cap, 0, sizeof(*cap))    cap 是指针 → 本身即地址，大小要解引用
    memset(&qcap, 0, sizeof(qcap))  qcap 是变量 → 要取地址，大小直接 sizeof
- & 与 * 互补：变量取地址，指针解引用（同 P2 传 sockaddr）
- memset 不判错：返回目的地指针，永不失败不设 errno

【能力位与节点】
- capabilities = 物理设备全家桶；device_caps = 当前节点（你 open 的门牌）
- 真实 UVC：video0 = CAPTURE|STREAMING；video1 = META|STREAMING（不是"一个采集一个流式"）
- 坑：开到 video1 时 capabilities 仍有 CAPTURE 位 → 只看它误判能采集
- capabilities 的两个用途：
  1. 认章：DEVICE_CAPS 位 = 驱动声明"我填了 device_caps"
  2. 老内核兜底：老内核该字段恒 0，老时代无多节点分化，capabilities 不骗人
- 判据链：认章 → 有章用 device_caps（精确），没章退 capabilities（兜底）
- 教程简写 device_caps ? : capabilities 与词条版等价，盲写用词条版

【CMake 骨架】
- 三段：cmake -S . -B build
-S .：Source 的缩写。. 代表当前目录。意思告诉 CMake：“去当前目录下找 CMakeLists.txt 文件。”
-B build：Build 的缩写。意思是告诉 CMake：“把生成的那些乱七八糟的中间文件（Makefile、CMakeCache 等），统统扔到名叫 build 的文件夹里。”
        → cmake --build build -j$(nproc)（执行，等价 cd build && make）
        → 产物 build/bin/cam_app
- CMAKE_BINARY_DIR = build 目录；RUNTIME_OUTPUT_DIRECTORY = build/bin
- CMAKE_CURRENT_SOURCE_DIR（src/ 里）= src/ → main.c 的 include 路径来源
- add_compile_options 顶层写，子目录继承 → gcc 才是唯一裁判
- PRIVATE = 设置只给本 target；CAM_VERSION = 编译期注入版本宏

【挂账进度】
1. start / 为什么没 data —— 阶段 C
2. dev —— ✅ 已拆（log2）
3. bytesperline —— 阶段 E
4. index 还箱闭环 —— 阶段 D


====================================================
log4 · 阶段B：S_FMT/G_FMT 谈格式与回执
日期：2026-11-05
====================================================

【fmt.fmt.pix 三层套娃】
- 误以为写错了 → 实为 union：v4l2_format 第二成员 fmt 是联合体
- union = 多成员共享同一块内存，一次一个分支；type 字段负责选分支
- 疑问+解决 → 指引：字典词条三「union 结构 + type 枚举表」

【type / V4L2_BUF_TYPE_VIDEO_CAPTURE】
- type = 声明"这个信封是给哪个通道的"；CAPTURE = 单平面视频采集通道
- 认知升级：每种 VIDIOC 配一种结构体 → 在 format 上变成"多种结构体挤一个 union，type 选分支"
- → 字典词条三 type 枚举表

【field / V4L2_FIELD_ANY】
fmt.fmt.pix.field = V4L2_FIELD_ANY; // 这个干啥的？应用层提议时填 ANY 是合法且推荐的，但驱动回传结果时如果还是 ANY，那才是错的。Linux 内核文档明确要求：驱动绝不能把 V4L2_FIELD_ANY 原样返回给用户空间。驱动收到 ANY 后，必须把它映射成一个具体的值（NONE、TOP、BOTTOM 或 INTERLACED），然后在 VIDIOC_G_FMT 的返回结果里填上实际生效的那个 。继续填 V4L2_FIELD_ANY 就行。 你现在的代码就是标准的应用层写法。等 VIDIOC_G_FMT 返回后，got.fmt.pix.field 会变成 V4L2_FIELD_NONE（USB 摄像头最常见的情况），你也不用做额外处理，因为 sizeimage 的兜底计算 bytesperline * height 对逐行扫描是正确的。
- 我问：扫不就是读写数据吗 → 纠偏：field 是元数据，管"一帧 480 行在时间上怎么凑"
- 隔行 = 拆两场（奇数行/偶数行）差 1/50s，CRT 带宽遗产，运动画面梳齿；逐行 = 连续扫完
- 分工焊死：field描述的是一帧的行按什么时间结构扫出来：逐行（progressive）：一行接一行，USB 摄像头基本都是这个，隔行（interlaced）：一帧拆成上下两场，1080i 那种V4L2_FIELD_ANY：让驱动自己决定
pixelformat = 字节排布，二者正交
- → 字典词条三 field 补注

【FourCC / v4l2_fourcc / 位运算】
- 疑问：pixelformat 本体长什么样？>>8/16/24 和 &0xff 在干嘛？v4l2_fourcc 是新 API？
- 悟1：v4l2_fourcc 不是 API，是纯 C 算术宏；V4L2_PIX_FMT_YUYV = 0x56595559
- 悟2（原话保留）：本质就是和全为 1 的位 & 不变——想留谁就把掩码那几位设 1
- 位运算 = 十六进制字符切分游戏：>> 砍右边 n/4 字符，&0xff 罩口罩留最低字节，| 强塞 1
- → 字典词条三「FourCC 节 + 附·C 位运算补课」，log 只留指针

【arg 三种流向（信封模型定稿）】
- QUERYCAP = 空白回执单（全 out）
- S_FMT = 谈判表（in-out 同一信封）：我填提议 → 内核就地改写"就近满足" → 同信封回实际值
- G_FMT = 回执单（type 是我填的 in，其余 out）
- 统一模型：ioctl(fd, request) 说"对谁、干什么"，arg 说"细节输入 + 结果输出"

【cap-> 五连赋值 = 最终状态】
- 确认：cap 格式字段 open 进来全 0，此刻第一次有真值；抄的是回执不是提议
- 泛化铁律：协商式 API = 提议 → 裁决 → 裁决当唯一事实源（V5 MPP 同款）
- sizeimage==0 兜底 = 字典词条三坑表最后一行（packed only）

【打印三段作用】
- request -> negotiated 一行对照 = 断言 2 本体
- 两个 WARN if = "驱动改了我的要求"自动报警（D-001 花屏预防针）

【挂账进度】
1. start / 为什么没 data —— 阶段 C
2. dev —— ✅ 已拆（log2）
3. bytesperline —— 回执里见到真身，用法仍挂账 → 阶段 E
4. index 还箱闭环 —— 阶段 D

【断言 2】⏳ 待跑：negotiated 640x480 YUYV bytesperline=1280 sizeimage=614400
         WARN 两行不出现 = 驱动没改你的要求 = 双保险通过


====================================================
log5 · 阶段C：REQBUFS/QUERYBUF/mmap 
日期：2026-11-06
====================================================

【V4L2_MAX_BUFFERS = 账本行数（误读拆解）】
- 误读：buffers[8] 当成"8 字节"——被 char dev[64] 的巧合骗了
- 正解：C 里 T arr[N] = N 个元素，元素多大由 T 决定；
  V4l2MmapBuffer 一行 = 指针 8B + size_t 8B = 16 字节（64位）→ 8 行共 128B
- 8 的来历：数组大小编译期定死，"想租几个"运行期才知道
  → 头文件预留 8 行富余，运行期钳位（nbufs==0→4 是工程约定：0=默认值）
- 三层关系：nbufs=想租几个 / MAX_BUFFERS=账本登记得上限 / req.count=实际租到

【票据 vs 账本 vs 箱子（三对象分清）】
- 箱子 = 内核里 614400B 的帧内存（REQBUFS 分配）——借还的是它
- v4l2_buffer = ioctl 一次性票据（栈上信封）：memset 重填反复用，
  纸是自己的，柜格才是借的
- V4l2MmapBuffer = 账本一行（钥匙 start + 长度 length），
  close 凭它 munmap；内核不知道账本存在
- 阶段C 结束时箱子停在 [应用持有,空的]，还没入队——借还从阶段D QBUF 开始

【IO 模式三兄弟】
MMAP=内核当二房东（V1 唯一）；USERPTR=自己租房驱动搬进来（挂账）；
DMABUF=房产证(fd)跨设备通行（V5 触发）
→ 指引：教程 3.4（原 API 字典词条已并入教程，字典文件已删）

【大结论】
V4L2 ≈ 网络套接字：协议固定、命令与信封结构体成对、谁填谁读固定、
错误分层固定。区别一处：网络 = 每步一个函数；V4L2 = ioctl 万能遥控器
× N 个命令码。学习范式从 L3 平移到 L5，V5 的 MPP 同款骨架。

【本条不记录项】
QUERYBUF 循环上界 bug（写错已修）、(void) 四连过时（已删）、
mmap offset 与文件 offset 区别（已有笔记）

【挂账进度】
1. start 指向什么 / 为什么没 data —— ✅ 已拆（阶段C：QUERYBUF+mmap+账本）
2. dev 备份 —— ✅ 已拆（log2）
3. bytesperline 用法 —— 阶段 E
4. index → put_frame 还箱闭环 —— 阶段 D（下一步）

【断言 3】✅ 四行 buffer[i] len=614400 offset=... mapped=0x...，地址各异


====================================================
log6  mmap 五个参数，用租柜子讲
日期：2026-11-17
====================================================

场景：REQBUFS(count=4) 之后，内核已经造好 4 个柜子。
柜子在仓库里（内核内存），你家（用户进程）看不见、摸不到。

第一步 QUERYBUF(i)：问管理员“第 i 号柜子多大、门牌号多少”。
回来两个数：
  length  = 柜子大小（YUYV 640x480 是 614400）
  m.offset = 门牌号，实测 0 / 32768 / 65536 / 98304

门牌号不是 614400 的倍数，也没有公式，是驱动自己编的。
你唯一要做的：原样收下，绝对不许自己算 i × sizeimage。

第二步 mmap：拿门牌号开窗。

  start = mmap(NULL,                   // 窗开在你家哪个位置？系统挑，挑完告诉你
               buf.length,             // 窗开多大？柜子多大就多大
               PROT_READ | PROT_WRITE, // 窗要能读能写
               MAP_SHARED,             // 窗后面必须是真柜子，不能是照片
               cap->fd,                // 哪个仓库
               buf.m.offset);          // 哪个柜子的门牌号

返回值 start 就是窗在你家的位置。以后 start[0] ~ start[length-1]
读到的就是柜子里的内容，不是拷贝。

----------------------------------------------------
四个疑问逐个砸

Q1 NULL 让系统挑的是啥地址？是柜子地址吗？
A 挑的是“窗开在你家（进程地址空间）的哪个空位”。挑完通过返回值告诉你，
  这个返回值你存进 cap->buffers[i].start，类型 void*。
  所以 start 是窗地址，不是柜子地址。
  柜子地址在仓库（内核），用户态拿不到也不需要；你只需要窗地址。
  两个地址由页表对应：你读 start[0..length-1]，读到的就是柜子里的内容。
  以后 munmap 也是拿这个 start 去关窗。

Q2 length 是整片区域还是每格？
A 每格。一柜一窗，4 个柜子要 mmap 4 次，得到 4 个不同的 start。
  不是 mmap 一次开一大片。

Q3 offset 是啥？是地址吗？
A 是整数，但不是能直接用的地址。普通文件 mmap 的 offset 是“从文件头数多少字节”，
  那确实像个地址；设备文件不按这个来，由驱动自己定义。
  uvcvideo 把它当“取件码”：拿这个码去自己的表里查是哪一格柜子，查到就映射。
  取件码不是你家地址，但管理员认它，你也只能原样交给他。
  实测步长 32768，不是 sizeimage 的倍数，说明没有公式可算。
  唯一正确做法：QUERYBUF 给多少传多少，不解读、不计算、不猜。

Q4 MAP_SHARED 是不是我写外面、内核那边也变？
A 是同一块内存，不是复印件。你写窗口 = 写柜子；
  驱动写柜子 = 你从窗口看到新内容。
  所以 DQBUF 到 QBUF 之间必须把数据用完（写文件），
  QBUF 一交，驱动随时覆盖，窗口还在但内容已经不是你的了。

----------------------------------------------------
一张对照

  REQBUFS      租 4 个柜子
  QUERYBUF(i)  问第 i 个：多大（length）、门牌号（offset）
  mmap         按门牌号开一扇对应大小的窗，返回窗地址 start
  读 start     读柜子，零拷贝

三个数各管一件事，别混：
  length    开窗大小，mmap 和 munmap 都用它
  sizeimage 一帧的容量，算期望总字节用它
  bytesused DQBUF 回来这帧实际装了多少，写文件用它

错误长什么样：
  offset 写死 0        → 4 扇窗全开在 1 号柜，4 帧内容一模一样
  length 用 sizeimage 之类别人的数 → munmap 崩溃或映射不全
  MAP_PRIVATE          → 拿到副本，驱动更新你看不到


====================================================
log7  阶段E 关账 + get_frame 返回0 语义合并
日期：2026-11-09
====================================================

断言5 验收：300帧 elapsed=9.89s avg_fps=30.34，bytes=184320000 = 300×614400，
ls -l 对账一致，ffplay -f rawvideo -pixel_format yuyv422 -video_size 640x480 out.yuv
首次看到画面。开头 fps 偏高（33.72 → 收敛 30.34）= 开机 4 预填箱瞬间出货 + 累计平均口径，正常。

问题1：get_frame 返回 0 有两个来源——poll 超时无人就绪 / DQBUF 撞 EAGAIN，这俩是不是一个意思？
解决：是，语义在设计时已合并为"暂时没帧，不算错误"。路1 = poll 等 2000ms 内
done 队列一直空（正常路径）；路2 = poll 报就绪后、DQBUF 那一瞬间队列空（防御分支）。
上层不区分两条路，统一 timeouts++。成功一次立即清零 = 连续超时计数
（连续 3 次才判设备断流），非累计。
指路：教程 6.6 词条②；V1 字典 Q2（三态契约）/ Q5。

理解延伸（用户）：单线程没有 DQBUF 竞争者，路2 几乎不触发；多线程/多消费者
场景"poll 就绪但箱子被抢"才变成真实路径，fd 一多就换 epoll。方向成立——
竞争是否真实存在，取决于有几个消费者。

挂账划掉：Linux Shell 基础结一小笔——相对路径落 cwd（out.yuv 落在运行目录）、
find ~ -name、2>/dev/null 重定向，均已实战。
## 帧率是谁规定的？——不是你的代码
搜你的代码，从头到尾没有出现"30"这个帧率设置。事实是：

- 你跟驱动只谈了 一次合同 ：`VIDIOC_S_FMT` （640×480 + YUYV），这次协商 只含分辨率和像素格式，不含帧率
- 帧率你没谈 → 驱动走 默认配置 = 当前模式 30fps。所以“默认就走这个”这个猜测对了一半：是默认，但不是“设置了分辨率就默认匹配”的联动逻辑，而是“帧率压根没被你碰过，驱动保持默认”
- 30fps 的真正决定者 = 摄像头硬件 + 驱动。之前你用`v4l2-ctl --list-formats-ext` 看到的那串模式（含 1280×720@30fps——你记的“720”就是阶段 B 实验里 1000×720 被就近改成 1280×720 那个）就是它的能力表
- ffmpeg 在这件事里零参与 ——它只是你回放用的工具，采集侧没有任何它的代码
- 想显式控制帧率的接口是`VIDIOC_G_PARM` /`VIDIOC_S_PARM` （`timeperframe` = 分子/分母，如 1/30）。V1 没调不欠账，知道“帧率也是一次 ioctl 协商”即可
- 补一个你已经实测过的现象呼应：暗光下自动曝光会把 30fps 压到更低（曝光时间变长）——所以 fps 不是硬件的硬承诺，是“当前条件下能跑的节奏”
你加 elapsed 打印、改 50 帧报一次自己验证采集节奏——这个实证习惯很好，1.68s / 50 帧 ≈ 29.8fps，跟 30fps 对上了。




offset 细讲，四层

1. 类型和单位：`__u32` ，单位是字节，但内核实际只认页号。

你传`mmap(..., offset=32768)` ，内核第一件事是`offset >> 12` ，存进`vm_pgoff` 。32768 >> 12 = 8，低 12 位直接丢弃。所以 offset 必须页对齐，驱动返回的也都是 4096 的倍数——你看到的 32768 就是 8 页。

2. mmap 进来之后的匹配过程。

内核按顺序做四件事：
VFS:  file->f_op->mmap        → 找到 /dev/video0 的 v4l2_mmap
v4l2: v4l2_mmap               → 转给 vb2_mmap
vb2:  offset = vm_pgoff<<12   → 遍历所有 buffer 的 m.offset，找“精确相等”的那个
memops: 调用该 buffer 的 mmap  → 把这个 buffer 的内存映射进你进程

找不到相等的就返回`EINVAL` 。注意是 精确相等 ，不是“最接近”或者“按顺序取下一个”。所以 offset 的作用只有一个： 在表里查是哪一格 。它既不是地址，也不是间距。

3. 两种驱动流派，offset 数值完全不同。

- 连续内存驱动 （dma-contig 这类）：所有 buffer 在一大块连续内存里，offset 就是真实字节偏移，常见`0 / 614400 / 1228800 / 1843200` ，和你“自算 i×sizeimage”的直觉一致。
- UVC 这种每格单独分配的驱动 ：根本没有统一基址，offset 退化成编号。你实测`0 / 32768 / 65536 / 98304` ，步长 8 页，而一帧是 150 页（614400/4096），两者毫无关系。
这就是为什么 V4L2 把`m.offset` 定义成“驱动自己定”。同一份应用代码要在这两种驱动上都能跑，就不能假设任何一种公式——只能原样传递。

4. 为什么错填会当场报错，而不是悄悄错。

V4L2 的匹配是精确比对，所以你按`i × 614400` 自算，在第一格（i=0，offset=0）还能蒙对，从第二格开始表里找不到 614400，`mmap` 直接`EINVAL` ，程序在 C 阶段就退出。它不会给你映射到错格子——这点比想象中安全，但错误也更早暴露。

两个 5 分钟实验，把上面的说法变成亲眼可见

1. 把`mmap` 的 offset 改成`1` ，其余不动。程序能跑，四格全映射成功——因为 1>>12=0，匹配到了 buffer0。四扇窗全开在 1 号柜，D 阶段会看到 4 帧一模一样。
2. 改成`36864` （32768+4096，表里没有）。直接`mmap: Invalid argument` ，`errno=EINVAL` 。
做完这两个，offset 是什么就再也不会忘了： 它是给 vb2 查表用的取件码，内核只认页号，必须和 QUERYBUF 回填的一模一样。