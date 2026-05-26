#pragma once

enum class DsResult { NONE, SAVED, CANCELLED };

void     displaySettingsOpen();
DsResult displaySettingsPoll();
