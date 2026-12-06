/* expense.h — Expenses (expense.c). */
#ifndef PDA_APPS_EXPENSE_H
#define PDA_APPS_EXPENSE_H

#include "os/os.h"

extern const os_app_t expense_app;
void expense_qr_setup(void); /* scanned codes (docs/qr.md) */

#endif
