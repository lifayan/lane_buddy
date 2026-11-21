/* lapbuddy bring-up firmware: run the read-only checks at boot and print the report. */
#include "checks.h"

int main(void)
{
	checks_run_all(true, report_out_printk, NULL);
	return 0;
}
