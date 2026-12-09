# SN2KubeJS

给《深海迷航 2》做配方扩展的脚本层（SN2Loader 插件）。目标是对齐 Minecraft
KubeJS 的用法：用户/整合包作者写脚本，改现有配方、加新配方。

当前处于 **P0（配方探测）**：能枚举游戏里的全部合成配方，为下一步的读写 API
摸清数据结构。

## 现状

- `recipes [过滤词]`：列出配方（默认显示前 40 条）。
- `recipe-count`：只打印数量。
- `recipe-probe`：重跑一次带日志的探测，并在插件目录写 `recipes.txt`。
- 启动后第一次 `UWorld::Tick` 会自动探测一次，结果写入
  `mods/kubejs/recipes.txt`（当前构建约 265 条）。

示例（游戏内控制台，`~` 打开）：

```
recipe-count
recipes Axum
```

## 已确认的游戏接口

| 符号 | 用途 |
|---|---|
| `USN2AssetRegistry::GetAllCraftingRecipes` | 返回 `TArray<UUWECraftingRecipe*>`，265 条 |
| `UObject::GetPathName` | 资产路径，如 `/Game/Data/CraftingRecipes/...` |
| `FMemory::Free` | 释放上面返回的数组 |

ABI 细节（MSVC x64）：

- 静态函数返回 `TArray` 用隐藏返回缓冲（RCX）。
- 成员函数返回 `FString` 时 `this` 在 RCX、返回缓冲在 RDX、参数在 R8。

## 安装

1. 安装 [SN2Loader](https://github.com/tc1911/sn2-loader)（`dwmapi.dll`）。
2. 把 `mod.json` 和 `kubejs.dll` 放进 `Binaries/Win64/mods/kubejs/`。
3. 启动游戏，控制台执行 `recipe-count`。

## 构建

```sh
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-ucrt.cmake
cmake --build build
```

产物 `build/kubejs.dll`。

## 路线图

- **P1** 只读 API：脚本里能遍历配方、读输入/输出/时间/分类。
- **P2** 修改现有配方（输入、输出、耗时、解锁条件），脚本热重载。
- **P3** 新增/删除配方（克隆现有资产生成新条目）。
- **P4** 事件：`on_craft_start` / `on_craft_complete`。

脚本语言计划用 **QuickJS**（静态链接），写法对齐 KubeJS：

```js
ServerEvents.recipes(event => {
  event.remove({ output: 'TitaniumIngot' })
  event.shaped('TitaniumIngot', ['XX', 'XX'], { X: 'ScrapMetal' })
})
```

## 许可

MIT，见 [LICENSE](LICENSE)。`sdk/` 是 SN2Loader 的公开头文件副本。
