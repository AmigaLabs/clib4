/*
 * rplus_random: random reads, writes and seeks on one "r+" stream, checked
 * against a copy of the file in memory.
 *
 *   rplus_random [FILE [ROUNDS]]
 *
 * A write that follows a read must land where the stream's position is, also
 * when the last fseek() stayed inside the read buffer and did not move the
 * file. Prints how many rounds went wrong; returns 0 when none did.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_SIZE  70000
#define MAX_IO     9000
#define STEPS      150

static unsigned char model[FILE_SIZE], result[FILE_SIZE], buffer[MAX_IO];
static unsigned int state;

/* Our own generator: a round is the same on every system. */
static unsigned int
rnd(unsigned int n) {
    state = state * 1103515245u + 12345u;
    return (state >> 8) % n;
}

/* One round. Returns NULL, or what went wrong; *step is where. */
static const char *
round_trip(const char *name, int seed, int *step) {
    enum { NONE, READ, WRITE } last = NONE;
    const char *why = NULL;
    long pos = 0;
    size_t got;
    FILE *f;
    int i;

    state = seed * 7919u;
    for (i = 0; i < FILE_SIZE; i++)
        model[i] = rnd(256);

    f = fopen(name, "wb");
    if (f == NULL)
        return "fopen wb";
    got = fwrite(model, 1, FILE_SIZE, f);
    if (fclose(f) != 0 || got != FILE_SIZE)
        return "the file could not be written";

    f = fopen(name, "rb+");
    if (f == NULL)
        return "fopen rb+";
    if (seed % 5 == 0)
        setvbuf(f, NULL, _IONBF, 0);

    for (*step = 0; *step < STEPS && why == NULL; (*step)++) {
        int op = rnd(8);
        int n = rnd(4) ? 1 + rnd(300) : 1 + rnd(MAX_IO - 1);

        if (op < 2) {
            pos = rnd(3) ? (pos + rnd(600) + FILE_SIZE - 300) % FILE_SIZE : rnd(FILE_SIZE);
            if (fseek(f, pos, SEEK_SET) != 0)
                why = "fseek SEEK_SET";
            last = NONE;
        } else if (op == 2) {
            long by = (long) rnd(400) - 200;
            if (pos + by < 0 || pos + by > FILE_SIZE)
                by = 0;
            if (fseek(f, by, SEEK_CUR) != 0)
                why = "fseek SEEK_CUR";
            pos += by;
            last = NONE;
        } else if (op < 6) {
            /* ISO C wants a seek or a flush between a write and a read. */
            if (last == WRITE)
                fseek(f, 0, SEEK_CUR);
            last = READ;
            if (n > FILE_SIZE - pos)
                n = FILE_SIZE - pos;
            if (op == 5 && n > 0) {
                n = 1;
                buffer[0] = fgetc(f);
            } else {
                n = fread(buffer, 1, n, f);
            }
            if (memcmp(buffer, model + pos, n) != 0)
                why = "fread";
            pos += n;
        } else {
            if (last == READ)
                fseek(f, 0, SEEK_CUR);
            last = WRITE;
            if (n > FILE_SIZE - pos)
                n = FILE_SIZE - pos;
            for (i = 0; i < n; i++)
                buffer[i] = rnd(256);
            if (rnd(5) == 0 && n > 0) {
                n = 1;
                fputc(buffer[0], f);
            } else if ((int) fwrite(buffer, 1, n, f) != n) {
                why = "fwrite";
            }
            memcpy(model + pos, buffer, n);
            pos += n;
            if (rnd(6) == 0)
                fflush(f);
        }
        if (why == NULL && ftell(f) != pos)
            why = "ftell";
    }
    if (fclose(f) != 0 && why == NULL)
        why = "fclose";
    if (why != NULL)
        return why;

    f = fopen(name, "rb");
    if (f == NULL)
        return "fopen rb";
    got = fread(result, 1, FILE_SIZE, f);
    fclose(f);
    if (got != FILE_SIZE || memcmp(result, model, FILE_SIZE) != 0)
        return "the file is not what was written";
    return NULL;
}

int
main(int argc, char **argv) {
    const char *name = argc > 1 ? argv[1] : "rplus_random.tmp";
    int rounds = argc > 2 ? atoi(argv[2]) : 60;
    int seed, step = 0, wrong = 0;

    for (seed = 1; seed <= rounds; seed++) {
        const char *why = round_trip(name, seed, &step);
        if (why != NULL) {
            if (wrong < 5)
                printf("round %d, step %d: %s\n", seed, step, why);
            wrong++;
        }
    }
    remove(name);
    printf("%d of %d rounds wrong\n", wrong, rounds);
    return wrong ? EXIT_FAILURE : EXIT_SUCCESS;
}
