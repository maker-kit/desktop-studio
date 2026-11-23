# maker-desktop · Cavo

同一 Git 仓库中的三个实现入口：

- [`qt/`](qt/README.md)：当前 Qt 6 / QML / Filament 实现，包含源码、CMake、运行配置和测试。
- `electron/`：新 Electron 实现，由对应负责人独立维护。
- [`past/`](past/)：历史实现与记录，保留原位，不参与当前 Qt 构建。

共享设计、产品、规格及唯一演示操作文档保留在 [`docs/`](docs/)。视觉与交互基线为 [`docs/design/ui/视觉与交互准则.md`](docs/design/ui/视觉与交互准则.md)，操作步骤为 [`docs/IoT演示验证步骤.md`](docs/IoT演示验证步骤.md)。范例源仍只有根 [`example/proj/`](example/proj/)，各实现引用它，不另建一套范例。

Qt 从仓库根构建和启动：

```bash
cmake -S qt -B qt/build -G Ninja -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build qt/build --target cavo-studio --parallel
./qt/build/cavo-studio.app/Contents/MacOS/cavo-studio
```

三维构建需额外传入已审核的 `-DCAVO_FILAMENT_ROOT=/path/to/filament`；本机运行配置、原生库覆盖、安装与测试见 [`qt/README.md`](qt/README.md)。新配置使用 `qt/build/`，不搬用旧 CMake cache。原 `build/cavo-studio.app` 保留为迁移前镜像修复的可体验产物；迁移不会重启或替换用户窗口。

仓库许可证仍为根 [`LICENSE`](LICENSE)。Qt 第三方声明在 [`qt/THIRD_PARTY_NOTICES.md`](qt/THIRD_PARTY_NOTICES.md)；各实现沿用自己的依赖和分发审核边界。
