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

【(void)width / (void)height / (void)pixelformat / (void)nbufs】
- 压 -Wunused-parameter 警告（-Wextra）
- 深层：open 签名 V2/V4 还要用（接口先定边界再写实现），参数先用后到
- "每版一个难题"的代价面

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