/*
 * open() and soft links (issue #572): O_CREAT | O_EXCL and O_NOFOLLOW look at
 * the name itself and refuse a link, also one without a target. A link in the
 * middle of the path is followed, as are links without these flags.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static int bad;

static void
check(const char *what, const char *path, int flags, int want) {
    int fd, err;

    errno = 0;
    fd = open(path, flags, 0644);
    err = fd < 0 ? errno : 0;
    if (fd >= 0)
        close(fd);
    printf("%s: %s (errno %d, expected %d)\n", err == want ? "PASS" : "FAIL", what, err, want);
    if (err != want)
        bad = 1;
}

static void
no_target(const char *what) {
    int there = access("RAM:onf_target", F_OK) == 0;

    printf("%s: %s made no target\n", there ? "FAIL" : "PASS", what);
    if (there) {
        bad = 1;
        unlink("RAM:onf_target");
    }
}

int main(void) {
    unlink("RAM:onf_link");
    unlink("RAM:onf_target");
    unlink("RAM:onf_dirlink");
    unlink("RAM:onf_dir/new");
    mkdir("RAM:onf_dir", 0755);
    if (symlink("RAM:onf_target", "RAM:onf_link") != 0 || symlink("RAM:onf_dir", "RAM:onf_dirlink") != 0) {
        perror("symlink");
        return 20;
    }

    check("O_CREAT|O_EXCL, link without a target", "RAM:onf_link", O_WRONLY | O_CREAT | O_EXCL, EEXIST);
    no_target("O_EXCL");
    check("O_CREAT|O_NOFOLLOW, link without a target", "RAM:onf_link", O_WRONLY | O_CREAT | O_NOFOLLOW, ELOOP);
    no_target("O_NOFOLLOW");
    check("all three", "RAM:onf_link", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, EEXIST);
    check("O_EXCL, new file", "RAM:onf_target", O_WRONLY | O_CREAT | O_EXCL, 0);
    check("O_EXCL, file that exists", "RAM:onf_target", O_WRONLY | O_CREAT | O_EXCL, EEXIST);
    check("O_CREAT|O_EXCL, link to a file", "RAM:onf_link", O_WRONLY | O_CREAT | O_EXCL, EEXIST);
    check("O_NOFOLLOW, link to a file", "RAM:onf_link", O_RDONLY | O_NOFOLLOW, ELOOP);
    check("no flag, link to a file", "RAM:onf_link", O_RDONLY, 0);
    check("O_NOFOLLOW, plain file", "RAM:onf_target", O_RDONLY | O_NOFOLLOW, 0);
    check("O_NOFOLLOW, no such file", "RAM:onf_nothing", O_RDONLY | O_NOFOLLOW, ENOENT);
    check("O_NOFOLLOW, link to a directory", "RAM:onf_dirlink", O_RDONLY | O_NOFOLLOW, ELOOP);
    check("O_EXCL, link in the middle", "RAM:onf_dirlink/new", O_WRONLY | O_CREAT | O_EXCL, 0);
    check("O_NOFOLLOW, link in the middle", "RAM:onf_dirlink/new", O_RDONLY | O_NOFOLLOW, 0);
    check("O_NOFOLLOW, NIL:", "NIL:", O_RDWR | O_NOFOLLOW, 0);
    if (chdir("RAM:") == 0) {
        check("O_EXCL, link by a relative name", "onf_link", O_WRONLY | O_CREAT | O_EXCL, EEXIST);
        check("O_EXCL, relative new file", "onf_dir/new2", O_WRONLY | O_CREAT | O_EXCL, 0);
        unlink("onf_dir/new2");
    }

    unlink("RAM:onf_dir/new");
    unlink("RAM:onf_link");
    unlink("RAM:onf_target");
    unlink("RAM:onf_dirlink");
    rmdir("RAM:onf_dir");
    printf("%s\n", bad ? "FAIL" : "PASS");
    return bad ? 10 : 0;
}
