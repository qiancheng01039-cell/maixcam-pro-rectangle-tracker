#pragma once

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
