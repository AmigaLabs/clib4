/*
 * The lock order checker (CLIB4_LOCK_CHECK, see lock_check.c) with the locks of
 * C++: std::mutex in the constructors before main(), std::scoped_lock, and
 * mutexes that come and go in the same memory without a pthread_mutex_destroy().
 * With a compiler that has more than one thread model: -athread=pthread.
 */
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unistd.h>

static const char caught[] = "T:lock_check_cxx.txt";
static int mode, failed, saved_stderr;
static char text[32768];

static void catch_stderr() {
    int fd = open(caught, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    dup2(fd, STDERR_FILENO);
    close(fd);
}

static void expect(int reports, const char *part, const char *what) {
    dup2(saved_stderr, STDERR_FILENO);
    int fd = open(caught, O_RDONLY), n = 0;
    const ssize_t length = read(fd, text, sizeof(text) - 1);

    close(fd);
    text[length > 0 ? length : 0] = '\0';
    for (const char *at = text; (at = std::strstr(at, "[clib4] lock check: ")) != nullptr; at++)
        n++;
    if (mode == 0)
        reports = 0;
    const bool good = n == reports && (reports == 0 || std::strstr(text, part) != nullptr);
    std::printf("%s: %s\n", good ? "ok" : "FAIL", what);
    if (!good) {
        std::printf("expected %d, got %d:\n%s", reports, n, text);
        failed++;
    }
    catch_stderr();
}

/* Locks before main() and after it */
struct Early {
    std::mutex one, two;

    void both() {
        std::lock_guard<std::mutex> first(one), second(two);
    }
    Early() {
        const char *value = std::getenv("CLIB4_LOCK_CHECK");

        mode = value != nullptr ? std::atoi(value) : 0;
        both();
    }
    ~Early() {
        both();
        std::printf("ok: locked in the destructor after main()\n");
    }
};

static Early early;

int main() {
    std::mutex a, b;
    std::shared_mutex shared;

    std::printf("CLIB4_LOCK_CHECK is %d\n", mode);
    saved_stderr = dup(STDERR_FILENO);
    catch_stderr();
    early.both();
    expect(0, "", "the same order before main() and in it");

    /* scoped_lock takes one and tries the others, so its order is free */
    std::thread([&] { for (int i = 0; i < 100; i++) std::scoped_lock both(a, b); }).join();
    std::thread([&] { for (int i = 0; i < 100; i++) std::scoped_lock both(b, a); }).join();
    expect(0, "", "std::scoped_lock in both orders");

    for (int i = 0; i < 20; i++) {
        std::mutex *one = new std::mutex, *two = new std::mutex;

        if (i & 1)
            std::swap(one, two);
        one->lock();
        two->lock();
        two->unlock();
        one->unlock();
        delete one;
        delete two;
    }
    expect(0, "", "mutexes that come and go in the same memory");

    {
        std::recursive_mutex again;
        std::lock_guard<std::recursive_mutex> first(again), second(again);
        std::shared_lock<std::shared_mutex> read(shared);
    }
    {
        std::condition_variable ready;
        bool set = false;
        std::thread waiter([&] { std::unique_lock<std::mutex> l(a); ready.wait(l, [&] { return set; }); });
        {
            std::lock_guard<std::mutex> l(a);
            set = true;
        }
        ready.notify_one();
        waiter.join();
    }
    expect(0, "", "a recursive and a shared mutex, and a condition variable");

    if (mode < 2) {
        std::thread([&] { std::lock_guard<std::mutex> x(a), y(b); }).join();
        std::thread([&] { std::lock_guard<std::mutex> y(b), x(a); }).join();
        expect(1, "possible deadlock, 2 locks", "std::lock_guard in both orders");
        std::thread([&] { a.lock(); }).join();
        expect(1, "has ended and still holds", "a std::thread that ends with a lock");
    }

    dup2(saved_stderr, STDERR_FILENO);
    unlink(caught);
    std::printf("%d failed\n", failed);
    return failed != 0;
}
