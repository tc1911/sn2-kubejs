# SN2KubeJS

给《深海迷航 2》做配方扩展的脚本层（SN2Loader 插件）。目标是对齐 Minecraft
KubeJS 的用法：用户/整合包作者写脚本，改现有配方、加新配方。

当前处于 **P2（读写 + 脚本）阶段**：内置 duktape，`mods/kubejs/scripts/*.js`
里的脚本可以读取并修改现有配方的产出、材料与耗时。

## 现状

- `recipes [过滤词]`：列出配方（默认显示前 40 条）。
- `recipe-count`：只打印数量。
- `recipe-probe`：重跑一次带日志的探测，并在插件目录写 `recipes.txt`。
- `recipe-detail [n]`：打印前 n 条配方的产出/材料/耗时。
- 启动后第一次 `UWorld::Tick` 会自动探测一次，结果写入
  `mods/kubejs/recipes.txt`（当前构建约 265 条）。

示例（游戏内控制台，`~` 打开）：

```
recipe-count
recipes Axum
```

## 脚本

脚本放在 `mods/kubejs/scripts/`，启动时在世界加载后运行一次；改完执行
`kubejs reload` 重新运行（写入会叠加）。API：

```js
sn2.log('hello')
sn2.recipeCount()                 // 265
sn2.recipes()                     // 全部配方
sn2.recipes('Graphene')           // 按名称过滤，返回 [{name,time,outputs,requirements}]

sn2.setTime('DA_GrapheneIngot_Processor_Recipe', 30)   // 秒
sn2.setOutput('DA_CookedPneumoRecipe', 0, 2)          // 配方, 产出下标, 数量
sn2.setRequirement('DA_CookedPneumoRecipe', 0, 3)     // 配方, 材料下标, 数量
sn2.removeRecipe('DA_CookedSeaOliveRecipe')           // 从配方列表里移除（按名称过滤）
sn2.addRecipe('DA_CookedPneumoRecipe', 'KubeJS_TestRecipe')  // 克隆现有配方（只进注册表，蓝图页不显示）

// 从零定义配方：未写的字段沿用 template
sn2.addRecipe({
  name: 'KubeJS_PneumoStew',
  displayName: 'KubeJS 炖肺鱼',
  template: 'DA_CookedPneumoRecipe',
  time: 5,
  outputs: [{ item: 'DA_CookedPneumo_ItemType', count: 2 }],
  requirements: [['DA_TarGraphene_ItemType', 2]]
})

sn2.getRecipe('Graphene')          // 单个配方对象（找不到返回 null）
sn2.itemNames()                    // 所有被配方引用的物品名
sn2.setName('DA_CookedPneumoRecipe', '熟肺鱼')
sn2.addOutput('KubeJS_PneumoStew', 'DA_TarGraphene_ItemType', 1)
sn2.addRequirement('KubeJS_PneumoStew', 'DA_TarGraphene_ItemType', 3)

sn2.onTick(fn)                    // 每帧回调（游戏线程）
sn2.onCraftStart(fn(recipe))      // 开始合成时回调
```

> 挂钩 `GetAllCraftingRecipes` 的 detour 必须返回 sret 缓冲指针（调用方依赖
> RAX），否则 `USN2RecipesListViewModel::Initialize` 会拿到 null 并在建房时崩溃。

`removeRecipe` 和 `addRecipe` 都通过挂钩
`USN2AssetRegistry::GetAllCraftingRecipes` 生效：移除是从返回数组里过滤，
新增是把克隆对象追加进去。

新增的克隆对象用 `StaticConstructObject_Internal` 在游戏里注册（`RF_MarkAsRootSet`
防 GC），成员区从模板复制，输入/输出数组深拷贝，UObject 名字由 `name` 指定，
显示名用 `FText::FromString` 写入。`outputs`/`requirements` 里的 `item` 既可以是
完整资产名（`DA_TarGraphene_ItemType`），也可以是唯一子串（`TarGraphene`）；物品
模板从现有配方引用的资产里查找。

**注意：克隆出来的配方进不了蓝图页。** 它只在 `GetAllCraftingRecipes` 的返回值
（控制台 `recipes`）里，`USN2RecipesListViewModel::Initialize` 不会把它排进分组，
换模板/名字/产物都不行。要新增可合成条目，只能**改造一条现有配方**（见下方案例）。

示例见 [`scripts/example.js`](scripts/example.js)。对已有配方调用 `setName` /
`setTime` / `setRequirements` / `setOutputs` 是直接改内存里的配方对象，蓝图页和
合成菜单会立刻采用。

## 案例：远古细菌（[`scripts/ancient-bacteria.js`](scripts/ancient-bacteria.js)）

实测通过的完整流程，也是「为什么不用 `addRecipe`」的答案：

- **运行时克隆的配方进不了合成界面**。`addRecipe` 克隆出来的对象在
  `GetAllCraftingRecipes` 返回值里（控制台 `recipes` 能看到），但
  `USN2RecipesListViewModel::Initialize` 不会把它排进蓝图页的分组。
  换模板、换名字都不行，所以路线改成**改造一条现有配方**。
- 改造目标 `DA_BasicFirstAidKitRecipe`（基础急救包）：`setName` 改成「远古细菌」、
  `setTime` 60 秒、`setRequirements` 塑钢锭 / 阿克苏姆锭 / 传导晶体 / 生物搪瓷
  各 1、`setOutputs` 为 `DA_AxumBioprintCulture_ItemType` ×1。
- **图标和模型沿用原配方的资产**：蓝图页里这条配方仍显示急救包的美术资源，
  只有名字、材料、产出、耗时是新写的（图标未单独验证）。
  但**这不是「没有图标槽位」**：`UUWECraftingRecipe` 有 `Thumbnail` 字段，
  `TSoftObjectPtr<UTexture2D>` 类型，`+0x90`（见 `src/recipe_layout.h`）。
  没改它的原因是脚本 API 没有写这个字段的方法，不是它不存在。
  想换图标，得给 `setThumbnail` 补一条写 `TSoftObjectPtr` 的路径
  （比写 `FText` 麻烦：目标是软指针，要构造 `FSoftObjectPath` 再赋进去）。
- 验证方式：控制台日志只打印 `objectPath()` 末段（`DA_BasicFirstAidKitRecipe`），
  **看不到改名**，不能据此判断失败；正确判据是进游戏打开蓝图页目视确认。
  注意控制台开着会吞掉所有按键（`Tab`/`M` 都失效），先关掉再按 `Tab`。

## 配方结构（自动生成）

`src/recipe_layout.h` 由 `Subnautica2_Loader/tools/pdb_layout.py` 从游戏 PDB 生成：

| 结构 | 字段 |
|---|---|
| `UUWECraftingRecipe` (320B) | `Name` FText@0x70、`Output` TArray@0xD0、`Requirements` TArray@0xE0、`CraftingTime` float@0x108、`Category`@0x110 |
| `FCraftingRecipeOutput` (88B) | `ItemType` TSoftObjectPtr@0x0、`NumItems` int32@0x28 |
| `FCraftingRecipeRequirement` (48B) | `ItemType`@0x0、`NumItems`@0x28 |

读取示例：

```
recipe DA_GrapheneIngot_Processor_Recipe -> .../DA_GrapheneIngot_ItemType x1
       <- .../DA_TarGraphene_ItemType x2 .../DA_Lithium_ItemType x2 .../DA_Lead_ItemType x2 (120.00s)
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
- **P3** 删除配方；新增走「改造现有配方」（克隆对象只在注册表里，蓝图页不显示）。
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
