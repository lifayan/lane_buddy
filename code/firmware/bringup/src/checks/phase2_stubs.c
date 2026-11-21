/* SWIM-only checks, not written yet. Phase 2 replaces each stub with its own file in
 * src/checks/, whose present() is keyed off that part's devicetree node (nordic,npm1300,
 * jedec,spi-nor, sharp,ls0xx, the motor PWM, and so on), and deletes the line here.
 */
#include <stdio.h>

#include "checks.h"

#define PHASE2_STUB(n)                                                                             \
	bool check_##n##_present(void)                                                             \
	{                                                                                          \
		return false;                                                                      \
	}                                                                                          \
	enum check_result check_##n##_run(char *detail, size_t len)                                \
	{                                                                                          \
		snprintf(detail, len, "not implemented until Phase 2");                            \
		return CHECK_SKIP;                                                                 \
	}

PHASE2_STUB(pmic)
PHASE2_STUB(vio)
PHASE2_STUB(lfxo)
PHASE2_STUB(battery)
PHASE2_STUB(flash)
PHASE2_STUB(display)
PHASE2_STUB(motor)
PHASE2_STUB(button)
