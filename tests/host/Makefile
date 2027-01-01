# Tests of the parts of clib4 that need no AmigaOS, on the computer that builds it: make -C tests/host
# Fuzzing, with clang: make -C tests/host fuzz SECONDS=60

CC       = cc
CFLAGS   = -std=c99 -g -O1 -Wall -Wextra -Werror
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=all
SECONDS  = 60
OUT      = build
TESTS    = guard_heap leak_table sample_table

guard_heap_SOURCE = ../../library/wmem/guard_heap.c
leak_table_SOURCE = ../../library/stdlib/leak_table.c
sample_table_SOURCE = ../../library/debug/sample_table.c

test: $(TESTS:%=run-%)
fuzz: $(TESTS:%=fuzz-%)

run-%: %_test.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(SANITIZE) -o $(OUT)/$* $< $($*_SOURCE)
	$(OUT)/$*

fuzz-%: %_test.c
	@mkdir -p $(OUT)/corpus-$*
	clang $(CFLAGS) -Wno-unused-function $(SANITIZE) -fsanitize=fuzzer -DFUZZ -o $(OUT)/fuzz-$* $< $($*_SOURCE)
	$(OUT)/fuzz-$* $(OUT)/corpus-$* -max_total_time=$(SECONDS)

clean:
	rm -rf $(OUT)

.PHONY: test fuzz clean
