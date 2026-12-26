// SPDX-License-Identifier: GPL-3.0-only
#pragma once
enum LaunchResult {
    READY = 0, NO_LINK = 20, BAD_LINK, NO_CLIENT, BAD_SIGNATURE,
    START_FAILED, NO_WINDOWS, TIMED_OUT, USAGE_ERROR = 64
};
