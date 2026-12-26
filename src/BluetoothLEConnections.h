#pragma once

#include "Array.h"
#include <zephyr/bluetooth/bluetooth.h>

namespace ZCore
{

inline Array<bt_conn*, CONFIG_BT_MAX_CONN> BluetoothLEConnections;

}
