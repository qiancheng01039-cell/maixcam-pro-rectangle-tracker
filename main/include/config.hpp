#pragma once

// 配置聚合入口。业务代码只包含本文件即可获得视觉、控制和硬件协议参数；
// 三类配置拆开维护，防止调视觉门限时误改电机或 UART 安全参数。
#include "control_config.hpp"
#include "platform_config.hpp"
#include "vision_config.hpp"
