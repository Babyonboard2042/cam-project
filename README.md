# cam-project

基于 ARM-Linux 的视频采集与实时编码系统（学习工程）。

## 版本

| 版本 | 链路 | 状态 |
|---|---|---|
| V0 | 工程骨架 | 完成 |
| V1 | V4L2 采集存 YUV | 进行中 |
| V2 | FFmpeg 编码 H.264 | 未开始 |
| V3 | RTSP 推流 | 未开始 |
| V4 | 三线程 + 环形缓冲 | 未开始 |
| V5 | 交叉编译上板 | 未开始 |

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j$(nproc)
```

## 运行

```bash
./build/bin/cam_app --version
```

## 目录

- `src/capture/`：V4L2 采集
- `src/encode/`：FFmpeg 编码（V2 创建）
- `src/transport/`：RTSP 推流（V3 创建）
- `src/ringbuf/`：环形缓冲（V4 创建）
- `docs/`：debug / lab / pitfalls

## 验收

每个版本只有两种验收：**跑通的现象 + 口述的原理**。