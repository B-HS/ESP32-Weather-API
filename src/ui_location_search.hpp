#pragma once

enum class LsResult { NONE, SAVED, CANCELLED };

void     locationSearchOpen();
LsResult locationSearchPoll();
