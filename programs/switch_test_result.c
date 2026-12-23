#include <switch.h>
#include <stdio.h>
#include <sys/stat.h>

void
switch_test_report_result(const char *name, int result)
{
    char message[256];
    char path[256];
    int length;
    FILE *file;

    length = snprintf(message, sizeof(message),
                      "USRSCTP_TEST_RESULT %s %s %d\n",
                      name, result == 0 ? "PASS" : "FAIL", result);
    if (length > 0) {
        size_t written = (size_t)length;
        if (written >= sizeof(message)) {
            written = sizeof(message) - 1;
        }
        svcOutputDebugString(message, written);
    }

    if (R_FAILED(fsdevMountSdmc())) {
        return;
    }

    mkdir("sdmc:/usrsctp-results", 0777);
    length = snprintf(path, sizeof(path),
                      "sdmc:/usrsctp-results/%s.result", name);
    if (length < 0 || (size_t)length >= sizeof(path)) {
        return;
    }

    file = fopen(path, "w");
    if (file == NULL) {
        return;
    }
    fprintf(file, "USRSCTP_TEST_RESULT\t%s\t%s\t%d\n",
            name, result == 0 ? "PASS" : "FAIL", result);
    fflush(file);
    fclose(file);
}
