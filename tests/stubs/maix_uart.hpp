#pragma once

// 主机 UART 替身只模拟打开、完整写入和关闭语义；故障场景由测试注入的 writer 覆盖。

#include "maix_err.hpp"

#include <cstdint>
#include <string>

namespace maix::peripheral::uart {

enum DataBits {
    BITS_8,
};

enum Parity {
    PARITY_NONE,
};

enum StopBits {
    STOP_1,
};

enum FlowControl {
    FLOW_CTRL_NONE,
};

class UART final {
public:
    UART(
        const std::string &,
        int,
        DataBits,
        Parity,
        StopBits,
        FlowControl)
    {
    }

    bool is_open() const noexcept { return open_; }

    int write(const std::uint8_t *, int length)
    {
        return open_ ? length : -1;
    }

    maix::err::Err close() noexcept
    {
        open_ = false;
        return maix::err::ERR_NONE;
    }

private:
    bool open_ = true;
};

} // namespace maix::peripheral::uart
