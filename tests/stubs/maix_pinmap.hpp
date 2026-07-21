#pragma once

// 主机测试没有真实引脚，本替身总是返回成功，使测试聚焦控制协议和安全状态机。

#include "maix_err.hpp"

#include <string>

namespace maix::peripheral::pinmap {

inline maix::err::Err set_pin_function(
    const std::string &,
    const std::string &)
{
    return maix::err::ERR_NONE;
}

} // namespace maix::peripheral::pinmap
