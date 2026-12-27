// Copyright 2026, the PowerMesh contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fake MeshCore radio for the release tests (release/test-plan.md): listens
// on every interface and logs each command it receives.
//
//   build/fixture [PORT [LOG]]      default port 5000, log to stdout

#include <stdlib.h>
#include <unistd.h>

#include <cstdio>

#include "MockDevice.h"

using namespace meshy;

int main(int argc, char** argv)
{
    int port = argc > 1 ? atoi(argv[1]) : 5000;
    FILE* log = argc > 2 ? fopen(argv[2], "a") : stdout;
    if (log == NULL) {
        perror(argv[2]);
        return 1;
    }
    MockDevice device;
    device.SetLog(log);
    if (!device.Start(true, port)) {
        perror("fixture: cannot listen");
        return 1;
    }
    fprintf(log, "LISTENING %d\n", device.Port());
    fflush(log);
    for (;;)
        pause();
}
