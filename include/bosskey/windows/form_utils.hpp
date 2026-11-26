#pragma once
#ifndef _WIN32
#error "bosskey/windows/form_utils.hpp is Windows-only"
#endif

#include "bosskey/windows/win_utils.hpp"

namespace bosskey::ui::win::form_utils {

using bosskey::win::to_wide;
using bosskey::win::to_utf8;
using bosskey::win::query_monitor_dpi;
using bosskey::win::activate_window_foreground;
using bosskey::win::restore_window_foreground;

} // namespace bosskey::ui::win::form_utils
