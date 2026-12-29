/* The saved swim reports (logic/report_store.h) on the `report` partition of the external
 * flash.
 */
#ifndef REPORT_FLASH_H
#define REPORT_FLASH_H

#include "report_store.h"

/* The store, mounted at boot; NULL when there is no partition or the mount failed (reports are
 * then not saved, nothing else changes). The store does no locking of its own.
 */
struct report_store *report_store_get(void);

#endif
