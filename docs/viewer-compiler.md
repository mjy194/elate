# Elate JSX 与模块打包

```sh
eltviewer tests/fixtures/react/smart-home.jsx
elt build tests/fixtures/react/smart-home.jsx -o home.js
eltviewer home.js
```

Viewer 预览直接加载经过转换的模块图，不先向磁盘写 bundle。保存入口、相对依赖或补齐缺失文件后会重新加载；编译、模块初始化或挂载失败保留上次画面。切换文件时不使用旧结果。重载不保留 Hooks 状态。两条路径都不启动 Node、Go、esbuild 或编译助手，无需安装 npm 包。

- `elt::jsx::xform`：纯文本接口，只转换 JSX，保留普通 JS 和 ESM 语义，返回诊断及源码位置。
- `elt::build::load_proj`：加载静态模块图并解析导入和重导出。Viewer 使用该接口。
- `elt::build::bundle`：可打包入口路径或已加载的 `mod_graph`（不再读文件），输出普通 JavaScript 脚本（IIFE）。CLI 只处理参数、诊断和写文件。文件不依赖源码、npm 目录、Elate 特殊包格式或解码器。纯 JS 项目可用标准脚本方式在裸 QuickJS 中执行；Elate React 项目仍需要正常的原生宿主接口。新版 Viewer 仍接受旧全局脚本。

默认项目根为入口所在目录。写在父目录的依赖，打包时可用 `--root` 指定更高的项目根。支持相对 `.js/.mjs/.jsx/.css`、静态 ES module、CSS 文本来源，以及随附的 `react` 与 `elate/react`。只有明确内置的模块别名会被解析，不执行构建脚本，不加载任意 npm 包、不支持 TypeScript 或动态导入。标准脚本链接支持默认、命名和命名空间导入、显式重导出、活绑定及可正常初始化的循环；不支持通配 `export * from`、顶层 await、import.meta、带转义的标识符、导入属性或通用 CommonJS。输出应以非严格模式的顶层普通脚本加载（不能拼到 `"use strict"` 脚本里，也不能作为 `type=module` 加载）。模块体仍是严格模式，模块工厂通过 `with` 维持导入的活绑定，无需 eval 或 Function 构造器。命名空间保留可读活绑定，不模拟原生模块命名空间的类型标签和属性描述符。文件及符号链接目标须限定在项目根内。请只打开可信的源码与 bundle。包里携带用于 Elements 的原始 JSX 与 CSS，**不是源码脱敏格式**。

输出写入前会编译校验模块图及最终脚本，不执行源码。JSX 文本转换仍只用解析器，不访问 QuickJS；打包的语法校验使用随库编译的 QuickJS，即便不构建 React 宿主也可用。CLI 不覆盖输入或参与模块查找的候选路径，输入或校验失败时保留原产物。包含 React 的脚本同时携带相应的 MIT 许可正文。

原生构建会用同版本 `elt build` 自动生成工作台和取色器。交叉构建不执行目标平台程序，默认使用随源码保存的产物；也可显式设 `ELATE_HOST_ELT` 以使用匹配的宿主 CLI。刷新版本库产物：

```sh
elt build tools/eltviewer/ui/workbench.jsx -o tools/eltviewer/ui/workbench.js
elt build tools/eltviewer/ui/color-tool.jsx -o tools/eltviewer/ui/color-tool.js
```

运行时使用锁定的 React 官方生产源码。解析器来源与许可证见 [第三方依赖](../3rdparty/COMPILER.md)。默认构建不下载这些源码。
