#pragma once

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
