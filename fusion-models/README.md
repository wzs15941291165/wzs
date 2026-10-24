# Fusion 360 设计归档

从本机 Fusion 360 缓存（Default Project）整理出的 `.f3d` 源文件，可直接用 Fusion 360 打开。

## 文件清单

| 文件 | 原始名称 | 大小 | 修改时间 | 说明 |
|---|---|---|---|---|
| `bitong-2026-10-15-a.f3d` | bitong | 450 KB | 2026-10-15 19:27 | 笔筒早期版本 A |
| `bitong-2026-10-15-b.f3d` | bitong | 448 KB | 2026-10-15 18:28 | 笔筒早期版本 B |
| `bitong_yang-2026-10-16.f3d` | bitong_yang | 2.18 MB | 2026-10-16 18:07 | 笔筒中间版本 |
| `bitong_yang_finally-2026-10-18.f3d` | bitong_yang_finally | 1.98 MB | 2026-10-18 18:38 | 笔筒最终版本 |
| `ring-wzs-2026-10-14.f3d` | ring——wzs | 791 KB | 2026-10-14 19:52 | 戒指设计 |

每个 `.f3d` 旁边的同名 `.png` 是 Fusion 生成的缩略图。

## 打开方式

Fusion 360 → **文件 → 打开** → 选择 `.f3d` 文件；或直接把文件拖进 Fusion 窗口。

## 原始缓存对应关系

| 仓库文件 | 缓存文件名（GUID） |
|---|---|
| `bitong-2026-10-15-a.f3d` | `_bitong.3d2453fe-61e0-4211-a252-e28b6f318b5f.f3d` |
| `bitong-2026-10-15-b.f3d` | `_bitong.71c8a5cd-8cff-4507-8990-1a3abd7a0c3b.f3d` |
| `bitong_yang-2026-10-16.f3d` | `_bitong_yang.429a6792-25b1-4c0f-a59d-393215a45973.f3d` |
| `bitong_yang_finally-2026-10-18.f3d` | `_bitong_yang_finally.5c9ec181-c1ed-41c6-ae6b-996a52c3e525.f3d` |
| `ring-wzs-2026-10-14.f3d` | `_ring——wzs.804f8b0d-53df-4102-b007-19277f0aedbe.f3d` |

缓存路径：

```
%LOCALAPPDATA%\Autodesk\Autodesk Fusion 360\<用户ID>\W.login\F
```

## 说明

- 这些是从本地缓存复制的副本；Fusion 云端文档才是最新版本。
- 打开后如果需要继续修改，建议在 Fusion 里 **另存为** 一个新版本，避免覆盖云端。
- `.f3d` 是 ZIP 容器（Fusion 资产包），不是普通压缩包，请用 Fusion 打开。
