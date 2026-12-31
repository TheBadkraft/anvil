# Where testbit is, for every test Makefile (BR-2612-anvl-tooling-021). Set ANVL before including this.
#
# TESTBIT given on the make command line or in the environment wins (a relative path is taken from the
# test directory). Else the checkout beside this one, else the one beside the main checkout, which is how
# a git worktree (anvil.worktrees/<name>) finds it.
ifeq ($(strip $(TESTBIT)),)
  ANVL_MAIN_PARENT := $(shell d=$$(git -C $(ANVL) rev-parse --git-common-dir 2>/dev/null) && cd $(ANVL) && cd "$$d/../.." 2>/dev/null && pwd)
  TESTBIT := $(patsubst %/src/testbit.c,%,$(firstword $(wildcard $(ANVL)/../testbit/src/testbit.c \
                $(if $(ANVL_MAIN_PARENT),$(ANVL_MAIN_PARENT)/testbit/src/testbit.c))))
endif
ifeq ($(strip $(TESTBIT)),)
  TESTBIT := $(ANVL)/../testbit
endif

TESTBIT_SRC = $(TESTBIT)/src/testbit.c

# Runs only when the file is missing: say how to fix it instead of "No rule to make target".
# This rule must not become the including Makefile's default goal.
ANVL_SAVED_GOAL := $(.DEFAULT_GOAL)
$(TESTBIT_SRC):
	@echo "testbit not found: no $@. Give its path with TESTBIT=/path/to/testbit (make variable or environment)," \
	      "or check testbit out beside the anvil checkout." >&2; exit 1
.DEFAULT_GOAL := $(ANVL_SAVED_GOAL)
