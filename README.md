# InkSU

自研 root 管理器（v0.1）：**不落盘 su 二进制**，守护进程以 abstract socket 接收请求，按 uid 策略放行；管理器 UI 使用 FinaSU（KernelSU fork）界面。

> 状态：daemon 与原生管理器已编译通过；FinaSU UI 已编译成 `com.ink.inksu` 包，数据层尚未接到 inkd（见「下一步」）。

## 目录

```
daemon/
  inkd.c        root 守护进程（abstract socket @inksu）
  inksu.c       客户端（cmdline）
  build.sh       NDK 交叉编译（aarch64 静态）
manager/
  AndroidManifest.xml
  src/com/ink/inksu/MainActivity.java   原生 View 版管理器（v0.1）
  build-app.sh                           aapt2 + d8 + apksigner 构建脚本
docs/
  BUILD-UI-FINASU.md   FinaSU(KernelSU) manager 编译记录与 7 个补丁
```

## 设计

| 决策 | 实现 |
|---|---|
| 不落盘 su | 提权只发生在 `inkd` 内部 `fork + setgroups/setgid/setuid(0) + exec sh`，文件系统里没有 su |
| 隐藏通道 | `bind` 到 abstract namespace `@inksu`（`sun_path[0]=0`），无路径、`ls` 不可见 |
| 不信任客户端 | `getsockopt(SO_PEERCRED)` 取真实 uid，客户端自报的 uid 不作数 |
| 策略 | `/data/adb/inksu/policy`：`<uid> <allow\|deny\|ask>`，缺省 ask |
| 待批 | `/data/adb/inksu/pending/<id>.req` 命令原文，`.res` 写入 `allow`/`deny`，超时 25s 拒绝 |
| 协议 | 行协议 + base64：`REQ <uid> <b64cmd>` → `OK <b64out>` / `DENY` / `ERR msg` |
| 日志 | `/data/adb/inksu/inkd.log` |

## 使用（root）

```sh
# 编译（需 Android NDK，默认路径 /root/star/ndk）
./daemon/build.sh

# 设备上
adb push inkd inksu /data/local/tmp/
adb shell su -c "cp /data/local/tmp/inkd /data/local/tmp/inksu /data/adb/ 2>/dev/null; /data/local/tmp/inkd &"
/data/local/tmp/inksu "id"
```

首次调用默认 `ask`：`inkd` 在 `/data/adb/inksu/pending/` 生成 `<id>.req`，管理器批准写 `.res`，或直接写策略 `echo "10303 allow" >> /data/adb/inksu/policy`。

## 下一步

1. 把 FinaSU UI 的数据层（`KsuCli` / `Jni` / `libksu`）换成 inkd socket 协议；
2. KPM 内核隐藏模块（getdents 过滤、kallsyms 隐藏、路径重定向）；
3. 包名/名称随机化（当前 `com.ink.inksu` / `InkSU` 为开发期名称）。

## 构建记录

- daemon/客户端：NDK r27c（`aarch64-linux-android30-clang -static`），产物各 ~2.3MB。
- manager：`javac --release 8` + `d8 --min-api 28` + `aapt2 link` + `apksigner`，17KB。
- FinaSU UI：见 `docs/BUILD-UI-FINASU.md`（Gradle 9.9.3 / AGP / SDK 37.2 canary / NDK 27.2 / libcxx 27.0.12077973）。
