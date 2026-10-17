/* Standard-input and single-colon path characterization through STR_FILE. */
#include "stream_test_support.h"

static char directory[] = "/tmp/mrtk-stream-XXXXXX";

static void cleanup(void) {
    char path[256];
    snprintf(path, sizeof(path), "%s/C:/x.ubx.tag", directory);
    unlink(path);
    snprintf(path, sizeof(path), "%s/C:/x.ubx", directory);
    unlink(path);
    snprintf(path, sizeof(path), "%s/C:/plain.ubx.tag", directory);
    unlink(path);
    snprintf(path, sizeof(path), "%s/C:/plain.ubx", directory);
    unlink(path);
    snprintf(path, sizeof(path), "%s/C:", directory);
    rmdir(path);
    rmdir(directory);
}

static void stdin_pipe(void) {
    stream_t stream;
    int fds[2], saved = dup(STDIN_FILENO), i;
    uint8_t byte;
    double start;
    activity_t activity;
    CHECK(saved >= 0 && pipe(fds) == 0);
    CHECK(dup2(fds[0], STDIN_FILENO) == STDIN_FILENO);
    close(fds[0]);
    strinit(&stream);
    CHECK(stropen(&stream, STR_FILE, STR_MODE_R, ""));
    connected_status(&stream, NULL, "", NULL);
    start = now_ms();
    for (i = 0; i < 10; i++) CHECK(strread(&stream, &byte, 1) == 0);
    CHECK(now_ms() - start < 1000);
    CHECK(write(fds[1], "stdin\r\n\032", 8) == 8);
    activity = stream_bytes(&stream, "stdin\r\n\032", 8);
    connected_status(&stream, &activity, "", NULL);
    close(fds[1]);
    start = now_ms();
    /* pinned current behaviour (kept, standard input is a stream that does
     * not end): pipe EOF reads 0 forever, with no "end" message; the stdin
     * branch bypasses the regular file's feof handling. */
    for (i = 0; i < 100; i++) CHECK(strread(&stream, &byte, 1) == 0);
    CHECK(now_ms() - start < 1000);
    connected_status(&stream, &activity, "", NULL);
    strclose(&stream); /* Currently fclose(stdin), including descriptor zero. */
    CHECK(dup2(saved, STDIN_FILENO) == STDIN_FILENO);
    close(saved);
}

static void stdin_invalid(void) {
    stream_t stream;
    int saved = dup(STDIN_FILENO);
    uint8_t byte;
    CHECK(saved >= 0);
    strinit(&stream);
    CHECK(stropen(&stream, STR_FILE, STR_MODE_R, ""));
    connected_status(&stream, NULL, "", NULL);
    CHECK(close(STDIN_FILENO) == 0);
    /* pinned current behaviour, fixed separately: an invalid standard input
     * reads as no data and leaves the stream connected, with no error message. */
    CHECK(strread(&stream, &byte, 1) == 0);
    connected_status(&stream, NULL, "", NULL);
    strclose(&stream);
    CHECK(dup2(saved, STDIN_FILENO) == STDIN_FILENO);
    close(saved);
}

static void colon(void) {
    stream_t stream;
    char path[256], options[272], tag[260], extended[4096];
    struct stat info;
    uint8_t byte;
    int tagged, attempt;
    activity_t activity;
    CHECK(mkdtemp(directory));
    CHECK(atexit(cleanup) == 0);
    strinit(&stream);
    for (tagged = 0; tagged <= 1; tagged++) {
        snprintf(path, sizeof(path), "%s/C:/%s", directory, tagged ? "x.ubx" : "plain.ubx");
        snprintf(options, sizeof(options), "%s%s", path, tagged ? "::T" : "");
        snprintf(tag, sizeof(tag), "%s.tag", path);
        CHECK(stropen(&stream, STR_FILE, STR_MODE_W, options));
        connected_status(&stream, tagged ? &activity : NULL, "", NULL);
        /* pinned current behaviour (kept, display only): close/open retains
         * the previous I/O time; a slow reopen cannot tell it from a reset. */
        for (attempt = 0; attempt < 5; attempt++) {
            activity = timed_write(&stream, "colon path", 10);
            strclose(&stream);
            CHECK(stropen(&stream, STR_FILE, STR_MODE_R, options));
            if (recent_reopen_status(&stream, &activity, NULL, extended)) break;
            if (attempt < 4) {
                strclose(&stream);
                CHECK(stropen(&stream, STR_FILE, STR_MODE_W, options));
            }
        }
        require_recent_reopen(attempt);
        CHECK(stat(path, &info) == 0 && info.st_size == 10);
        if (tagged) {
            FILE* fp;
            char header[8];
            CHECK(stat(tag, &info) == 0 && info.st_size == 84);
            fp = fopen(tag, "rb");
            CHECK(fp && fread(header, 1, sizeof(header), fp) == sizeof(header));
            CHECK(memcmp(header, "TIMETAG ", sizeof(header)) == 0);
            fclose(fp);
        } else {
            CHECK(stat(tag, &info) == -1 && errno == ENOENT);
        }
        CHECK(strstr(extended, tagged ? "timetag = 1\n" : "timetag = 0\n"));
        CHECK(strstr(extended, path));
        activity = stream_bytes(&stream, "colon path", 10);
        {
            /* The replay reports "end" once its clock passes the last time
             * tag, which can be a read or two after the data arrived. */
            char message[MAXSTRMSG];
            double end = now_ms() + 5000;
            while (1) {
                CHECK(strread(&stream, &byte, 1) == 0);
                strstat(&stream, message);
                if (!strcmp(message, "end")) break;
                poll_pause(end);
            }
        }
        connected_status(&stream, &activity, "end", NULL);
        strclose(&stream);
    }
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    strinitcom();
    if (!strcmp(argv[1], "stdin"))
        stdin_pipe();
    else if (!strcmp(argv[1], "colon"))
        colon();
    else if (!strcmp(argv[1], "stdin_invalid"))
        stdin_invalid();
    else
        CHECK(0);
    report_metrics();
    return 0;
}
