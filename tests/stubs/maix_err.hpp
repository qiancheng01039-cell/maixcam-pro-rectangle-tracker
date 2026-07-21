#pragma once

// 仅用于电脑主机测试的最小 Maix 错误接口替身，不会被真机 Release 编译使用。

#include <stdexcept>
#include <string>

namespace maix::err {

using Err = int;
constexpr Err ERR_NONE = 0;

inline void check_raise(Err error, const std::string &message)
{
    if (error != ERR_NONE) {
        throw std::runtime_error(message);
    }
}

} // namespace maix::err
