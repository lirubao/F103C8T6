import os

Import("env")

# FreeRTOS 内核位于 CubeMX 标准路径 Middlewares/Third_Party/FreeRTOS 下，
# 该目录不在 project 的 src_dir（Core/Src）内，PlatformIO 不会自动编译，
# 这里显式把整个 Source 目录（内核 + port + CMSIS_RTOS_V2）加入构建。
# src_filter：MemMang 下 5 个 heap 各自都实现 pvPortMalloc，全编会多重定义，
# 只保留 CubeMX Makefile 所选用的 heap_4；cmsis_os1.c 为已废弃的 v1 API，一并排除。
env.BuildSources(
    os.path.join("$BUILD_DIR", "freertos"),
    os.path.join("$PROJECT_DIR", "Middlewares", "Third_Party", "FreeRTOS", "Source"),
    src_filter=[
        "+<*>",
        "-<portable/MemMang/*>",
        "+<portable/MemMang/heap_4.c>",
        "-<CMSIS_RTOS_V2/cmsis_os1.c>",
    ],
)

# 用户应用代码放在 project 的 src/ 目录（不污染 CubeMX 生成的 Core/），
# 同样位于 src_dir 之外，需显式加入构建。
env.BuildSources(
    os.path.join("$BUILD_DIR", "app"),
    os.path.join("$PROJECT_DIR", "src"),
)
