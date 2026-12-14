# 用 FinaSU 的 UI 编译 InkSU 管理器

FinaSU 仓库的 `manager/` 就是 KernelSU 的 manager（Kotlin + Compose，261 个 kt）。目标是把它编成 `com.ink.inksu` / `InkSU` 的 APK，再改数据层接 inkd。

## 编译参数

```sh
./gradlew :app:assembleDebug --no-daemon -Dorg.gradle.jvmargs=-Xmx4g \
  -PKSU_PACKAGE_NAME=com.ink.inksu -PKSU_NAME=InkSU
```

产物：`app/build/outputs/apk/debug/InkSU__30001-debug.apk`（~30MB）

## 在非 git / 非标准 SDK 环境上必须打的 7 个补丁

1. **gradlew 换行**：`sed -i 's/\r$//' gradlew && chmod +x gradlew`（CRLF 会导致 `bad interpreter`）
2. **版本函数无 git**：`build.gradle.kts` 的 `getGitCommitCount()/getGitDescribe()` 调 `git rev-list --count HEAD`，非 git 目录抛出 `For input string: ""` → 包 try/catch，回退 `1` / `"v1.0-ink"`
3. **NDK 版本**：工程要 `30.0.16248370`，现成只有 `27.2.12479018` → `gradle/libs.versions.toml` 的 `ndk` 改 27.2，`local.properties` 写 `ndk.dir=/root/star/ndk`，并在 `$SDK/ndk/` 建同名软链
4. **许可证**：下载 commandlinetools，`sdkmanager --licenses` 全接受；`local.properties` 的 `sdk.dir` 指向标准 SDK 根
5. **compileSdk 37.2**：默认 channel 没有 android-37 → `sdkmanager --channel=3 "platforms;android-37.2"` 安装；`build.gradle.kts` 必须是 `compileSdk { release(37) { minorApiLevel = 2 } }`（改成整数 `compileSdk = 37` 会找不到 `android-37.0`）
6. **libcxx 版本**：`org.lsposed.libcxx:libcxx:27.2.12479018` 在 Maven 不存在 → `libs.versions.toml` 把 `lsposed-cxx` 单独写 `version = "27.0.12077973"`，不再 `version.ref = "ndk"`
7. **uapi 头文件**：tar 打包后 `manager/app/src/main/cpp/uapi` 变成空文件（原为符号链接）→ 删除后建目录，从 `FinaSU/uapi/{app_profile,feature,ksu,selinux,sulog}.h` 复制
