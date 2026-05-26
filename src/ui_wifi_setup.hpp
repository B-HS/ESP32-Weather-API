#pragma once

enum class WsResult { NONE, CONNECTED, CANCELLED };

void     wifiSetupOpen();
WsResult wifiSetupPoll();
