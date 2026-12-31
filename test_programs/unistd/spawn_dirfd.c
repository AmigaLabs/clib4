/*
 * What a child gets of the open descriptors (issue #580): a file, but not a
 * directory or an O_PATH descriptor, which hold a lock and no file handle.
 * The child tells what it has with its return code.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define SEEN 64 /* the child ran */

static int
run(const char **args) {
    int status = -1, got, pid;

    pid = spawnvpe(args[0], args, NULL, NULL, 0, 1, 2);
    if (pid < 0 || waitpid(pid, &status, 0) != pid) {
        perror("spawnvpe");
        return 1;
    }
    got = WEXITSTATUS(status);
    printf("the child %s: file %d (1), directory %d (0), O_PATH %d (0)\n", got & SEEN ? "ran" : "did not run",
           got & 1, (got >> 1) & 1, (got >> 2) & 1);
    return got != (SEEN | 1);
}

int main(int argc, char **argv) {
    char file[8], dir[8], path[8];
    const char *args[] = { argv[0], "child", file, dir, path, NULL };
    int f, d, p, bad;

    if (argc == 5)
        return SEEN | (fcntl(atoi(argv[2]), F_GETFD) >= 0) |
               (fcntl(atoi(argv[3]), F_GETFD) >= 0) << 1 | (fcntl(atoi(argv[4]), F_GETFD) >= 0) << 2;

    f = open("RAM:sdf_file", O_RDWR | O_CREAT, 0644);
    d = open("RAM:", O_RDONLY | O_DIRECTORY);
    p = open("RAM:sdf_file", O_RDONLY | O_PATH);
    if (f < 0 || d < 0 || p < 0) {
        printf("open: %d %d %d\n", f, d, p);
        return 20;
    }
    snprintf(file, sizeof(file), "%d", f);
    snprintf(dir, sizeof(dir), "%d", d);
    snprintf(path, sizeof(path), "%d", p);

    bad = run(args);

    close(p);
    close(d);
    close(f);
    unlink("RAM:sdf_file");
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 10 : 0;
}
