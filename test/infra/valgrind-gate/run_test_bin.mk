# The shared "run a test binary" recipe of test/unit/Makefile and test/sigma/Makefile, and of the
# valgrind-gate self-test (test/infra/valgrind-gate/Makefile). $(call run_test_bin,<binary name>)
# needs BIN and VALGRIND_LOG set by the including Makefile. Goals: plain run, `build` (nothing runs),
# `val` (under valgrind).
define run_test_bin
	@if [ -n "$(filter build,$(MAKECMDGOALS))" ]; then \
		echo "-- build only: $(1) --"; \
	elif [ -n "$(filter val,$(MAKECMDGOALS))" ]; then \
		mkdir -p $(BIN); \
		echo "-- valgrind: $(1) --"; \
		valgrind --leak-check=full --track-origins=yes \
			--error-exitcode=42 \
			--log-file=$(VALGRIND_LOG) \
			$(BIN)/$(1); \
		echo "Valgrind log: $(VALGRIND_LOG)"; \
	else \
		$(BIN)/$(1); \
	fi
endef
