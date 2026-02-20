# Qualcomm 8155 Android DRM DP Driver Skeleton

该仓库提供一个针对高通 8155（SA8155/SM8150 系列）单 Android 场景的 **DRM DisplayPort 驱动骨架**实现：

- 平台驱动 probe/remove
- Component bind/unbind
- DRM bridge 接入（detect/enable/disable）
- HPD 中断线程处理
- DP AUX 传输回调骨架
- Runtime PM 电源管理

> 说明：该文件是可移植的基础模板，寄存器定义、PHY 初始化、链路训练、音频与 HDCP 仍需按具体硬件文档补齐。

## 文件

- `qcom_8155_drm_dp.c`：驱动主体。

## 典型移植步骤

1. 将驱动放入内核树（如 `drivers/gpu/drm/msm/`）。
2. 补充 Kconfig/Makefile。
3. 添加 dtsi 节点（reg/interrupts/clocks/resets/ports）。
4. 实现 `TODO` 标注区域：
   - DP 控制器寄存器读写
   - AUX 事务与超时
   - Lane/PHY 训练流程
   - EDID/DPCD 读写完善
5. 与现有 DPU/DSI/eDP pipeline 做 bridge/encoder 链路联调。

## 注意事项

- 8155 平台在不同项目中时钟与 reset 命名可能不同。
- HPD 极性和中断触发方式需要按板级电路确认。
- Android 用户空间通常通过 SurfaceFlinger/HWC 间接驱动，内核侧仍遵循标准 DRM/KMS 流程。
