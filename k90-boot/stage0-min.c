/* Minimal miro stage0: mount md1 at /annibale and print via serial/console.
 * Built as an arm64 Mach-O iOS binary with xcrun clang -isysroot <iPhoneOS SDK>.
 */
#include <sys/mount.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

static void msg(const char *s) { write(2, s, strlen(s)); }

int main(void) {
    mkdir("/annibale", 0755);
    if (mount("devfs", "/dev", 0, NULL) != 0) msg("stage0: devfs mount failed\n");
    if (mount("md1", "/annibale", 0, NULL) != 0) msg("stage0: md1 mount failed\n");
    else msg("stage0: md1 mounted at /annibale\n");
    msg("stage0: done\n");
    for (;;) sleep(3600);
    return 0;
}
