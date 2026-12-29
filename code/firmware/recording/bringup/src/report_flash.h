/* The saved swim reports (logic/report_store.h) on the `report` partition of the external
 * flash.
 */
#ifndef REPORT_FLASH_H
#define REPORT_FLASH_H

#include <zephyr/kernel.h>

#include "report_store.h"

/* The store, mounted at boot; NULL when there is no partition or the mount failed (reports are
 * then not saved, nothing else changes). The store does no locking of its own: every call is
 * made holding report_store_lock.
 */
struct report_store *report_store_get(void);

/* The one lock over every store call (it may erase a sector: up to about 0.4 s). Never taken
 * while holding rec_lock or swim_run's swim_lock; the swim analysis thread takes swim_lock and
 * imu_dev_lock inside it, briefly. 0, or -EAGAIN / -EBUSY when not taken within wait.
 */
int report_store_lock(k_timeout_t wait);
void report_store_unlock(void);

#endif
