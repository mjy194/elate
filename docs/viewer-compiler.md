# Viewer 的可选 JSX 编译器

打开 `.jsx` 时，Viewer 从可执行文件旁的 `jsx-compiler/`（也可用绝对路径
`ELATE_VIEWER_COMPILER_DIR` 指定）加载开发包。包里有本平台的共享库和锁定的 React / Elate renderer 文件。
这是原生库加载：只使用你信任的包。直接打开已有 `.js` 不加载该库；普通 `libelt` 同样不依赖它。

## 制作开发包

开发机器需要 Go 1.24+、Python 3.12+ 和目标平台可用的 cgo C 编译器。
支持 Linux 和 Windows x64；交叉编译时设置 `GOOS`、`GOARCH` 和 `CC`。
默认 CMake 不运行这些步骤，也不下载任何依赖。

1. 显式填充 Go 缓存：在 `tools/eltviewer/compiler/` 中运行 `go mod download`。
   `go.mod` / `go.sum` 固定 esbuild 0.25.12 和它的依赖。
2. 按 `packages/react/package-lock.json` 的 `resolved` URL 下载以下三份原包到一个本地目录。
   保留原文件名；打包脚本会验证 SHA-512，不执行 npm 或包脚本：
   `react-19.2.3.tgz`、`react-reconciler-0.33.0.tgz`、`scheduler-0.27.0.tgz`。
3. 从仓库根目录显式构建（输出目录必须尚不存在）：

   ```sh
   python3 tools/eltviewer/compiler/build_pack.py --packages /path/to/tarballs --output build/jsx-compiler
   ```

构建工具关闭 Go 联网及工具链自动下载。把生成的完整目录复制到 `eltviewer` 旁，或配置
`cmake -S . -B build-viewer -DELATE_VIEWER_STAGE_COMPILER=/absolute/path/to/jsx-compiler` 后构建。
发布 Linux 包时，应按实际支持的最老发行版或 libc 基线构建，不要把本机 glibc 当通用基线。

Viewer 只在需要编译时加载该库，并让 Go 运行时驻留到进程退出。切换文件只释放当前上下文。
esbuild 在后台执行，更新通过内存传递；编译、运行或挂载失败均不替换已有预览。显式渲染空内容
属于成功提交，但完全不调用 `render` 则是无挂载错误。新编译结果不承诺保留 Hooks 状态。

开发包的 Go 侧插件保留项目内的 JSX/TSX 源码位置和样式来源（不嵌入机器绝对路径）。
改动相对依赖或补上缺失模块也会由 esbuild Watch 重新构建。

## 用独立 CLI 打包

下面的 POSIX shell 示例使用同版本的独立 `esbuild` CLI，不启动 Viewer 或 Node。
`pack` 指向已经构建好的开发包。输出 bundle 可直接交给未安装开发包的 Viewer：

```sh
pack=/absolute/path/to/jsx-compiler
esbuild App.jsx --bundle --jsx=automatic --format=iife --platform=neutral \
  --main-fields=module,main '--define:process.env.NODE_ENV="production"' \
  "--alias:elate/react=$pack/renderer/react_adapter.js" \
  "--alias:elate/react/color-picker=$pack/renderer/components/color-picker.jsx" \
  "--alias:react=$pack/renderer/node_modules/react" --outfile=app.js
eltviewer app.js
```

裸 esbuild CLI 不支持 Viewer 源码插件。若发布的 bundle 也需要源面板，可继续显式使用
仓库开发期的 `bundle.mjs`；它不是 Viewer 运行时依赖。
