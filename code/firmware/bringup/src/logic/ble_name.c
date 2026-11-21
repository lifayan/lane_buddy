#include <stdio.h>

#include "ble_name.h"

int ble_name_format(char *out, size_t len, const char *prefix, const uint8_t addr[6])
{
	return snprintf(out, len, "%s-%02X%02X", prefix, addr[1], addr[0]);
}
