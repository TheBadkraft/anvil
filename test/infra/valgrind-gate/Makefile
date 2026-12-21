# Self-test of the valgrind gate (BR-2612-anvl-tooling-006): three tiny binaries run through the same
# run_test_bin recipe the unit suites use. `make test_clean val` must exit 0; `make test_leak val` and
# `make test_error val` must exit nonzero. scripts/check-valgrind-gate.sh asserts exactly that.
CC  = gcc
ANVL = ../../..
BIN = bin
VALGRIND_LOG = $(BIN)/valgrind_test.log

include $(ANVL)/test/infra/valgrind-gate/run_test_bin.mk

.PHONY: val build test_clean test_leak test_error clean
val build:
	@:

$(BIN)/%: %.c
	@mkdir -p $(BIN)
	$(CC) -g -O0 -Wall $< -o $@

test_clean: $(BIN)/test_clean
	$(call run_test_bin,test_clean)

test_leak: $(BIN)/test_leak
	$(call run_test_bin,test_leak)

test_error: $(BIN)/test_error
	$(call run_test_bin,test_error)

clean:
	rm -rf $(BIN)
