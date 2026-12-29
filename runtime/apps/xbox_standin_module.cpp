// SPDX-License-Identifier: GPL-3.0-or-later
// CI only, never run: an empty module table in place of one lifted library, to test the Xbox game's link and packaging.
#include <nxrecomp/ctx.h>
#define NX_CAT_(a, b) a##b
#define NX_CAT(a, b) NX_CAT_(a, b)
extern "C" {
extern const NxModule NX_CAT(nxmod_, STANDIN)= {};
extern const uint32_t NX_CAT(NX_CAT(nxmod_, STANDIN), _abi) = 0;
}
