// SPDX-License-Identifier: GPL-3.0-or-later
// CI only, never run on a console: stands in for pkp_stub.cpp and the code lifted from a dump, so that the Xbox game
// startup compiles and links without one.
#include "pkp_rt_api.h"

int pkp_stub_main(int argc, char** argv) { return pkp_rt_main(argc, argv, nullptr); }
