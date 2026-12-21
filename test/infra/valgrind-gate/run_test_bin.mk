# The shared "run a test binary" recipe of test/unit/Makefile and test/sigma/Makefile, and of the
# valgrind-gate self-test (test/infra/valgrind-gate/Makefile). $(call run_test_bin,<binary name>)
# needs BIN and VALGRIND_LOG set by the including Makefile. Goals: plain run, `build` (nothing runs),
# `val` (under valgrind). The val branch exits with valgrind's own status (--error-exitcode=42): any memory
# error, and any definite, indirect or possible leak (--errors-for-leak-kinds; by default indirect
# leaks do not count on their own), fails the make. Never join the echo to valgrind with `;` alone.
define run_test_bin
	@if [ -n "$(filter build,$(MAKECMDGOALS))" ]; then \
		echo "-- build only: $(1) --"; \
	elif [ -n "$(filter val,$(MAKECMDGOALS))" ]; then \
		mkdir -p $(BIN); \
		echo "-- valgrind: $(1) --"; \
		valgrind --leak-check=full --show-leak-kinds=definite,indirect,possible \
			--errors-for-leak-kinds=definite,indirect,possible --track-origins=yes \
			--error-exitcode=42 \
			--log-file=$(VALGRIND_LOG) \
			$(BIN)/$(1); \
		rc=$$?; \
		echo "Valgrind log: $(VALGRIND_LOG)"; \
		exit $$rc; \
	else \
		$(BIN)/$(1); \
	fi
endef
