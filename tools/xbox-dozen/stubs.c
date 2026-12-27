/* SPDX-License-Identifier: GPL-3.0-or-later
 * Desktop-only imports of dzn that UWP does not offer. Every call reports failure.
 * The GDI ones are Mesa's software present path; on-screen output needs a CoreWindow path instead. */
static long long nx_zero(void) { return 0; }
static long nx_efail(void) { return (long)0x80004005L; } /* E_FAIL */

void *__imp_CreateCompatibleDC = (void *)nx_zero;
void *__imp_CreateDIBSection = (void *)nx_zero;
void *__imp_DeleteDC = (void *)nx_zero;
void *__imp_DeleteObject = (void *)nx_zero;
void *__imp_GetClientRect = (void *)nx_zero;
void *__imp_GetDC = (void *)nx_zero;
void *__imp_GetObjectA = (void *)nx_zero;
void *__imp_SelectObject = (void *)nx_zero;
void *__imp_StretchBlt = (void *)nx_zero;
void *__imp_SHGetFolderPathA = (void *)nx_efail;
