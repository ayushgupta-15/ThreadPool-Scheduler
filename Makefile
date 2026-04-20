# ================================================================
#  Makefile — ThreadPool Task Scheduler
#  Targets: all  clean  debug  release  test  run  benchmark
# ================================================================

CXX      := g++
STD      := -std=c++17
TARGET   := scheduler
BINDIR   := bin
SRCDIR   := src
INCDIR   := include
OBJDIR   := obj

SRCS := $(wildcard $(SRCDIR)/*.cpp)
OBJS := $(patsubst $(SRCDIR)/%.cpp, $(OBJDIR)/%.o, $(SRCS))

# ── Common flags ──────────────────────────────────────────────
CXXFLAGS_COMMON := $(STD) -I$(INCDIR) -Wall -Wextra -Wpedantic \
                   -Wno-unused-parameter -pthread

# ── Release (default) ─────────────────────────────────────────
CXXFLAGS_REL := $(CXXFLAGS_COMMON) -O3 -DNDEBUG -march=native \
                -funroll-loops -fno-omit-frame-pointer

# ── Debug ─────────────────────────────────────────────────────
CXXFLAGS_DBG := $(CXXFLAGS_COMMON) -O0 -g3 -fsanitize=thread,undefined \
                -DDEBUG

LDFLAGS := -pthread -lstdc++fs

# Detect OS for stdc++fs linking
UNAME := $(shell uname)
ifeq ($(UNAME), Linux)
    LDFLAGS += -latomic
endif

# ── Default target ────────────────────────────────────────────
.PHONY: all
all: release

.PHONY: release
release: CXXFLAGS := $(CXXFLAGS_REL)
release: $(BINDIR)/$(TARGET)
	@echo "✔  Built release → $(BINDIR)/$(TARGET)"

.PHONY: debug
debug: CXXFLAGS := $(CXXFLAGS_DBG)
debug: $(BINDIR)/$(TARGET)-debug
	@echo "✔  Built debug  → $(BINDIR)/$(TARGET)-debug"

# ── Linking ───────────────────────────────────────────────────
$(BINDIR)/$(TARGET): $(OBJS) | $(BINDIR)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

$(BINDIR)/$(TARGET)-debug: $(OBJS) | $(BINDIR)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

# ── Compilation ───────────────────────────────────────────────
$(OBJDIR)/%.o: $(SRCDIR)/%.cpp | $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# ── Directories ───────────────────────────────────────────────
$(BINDIR) $(OBJDIR) output:
	mkdir -p $@

# ── Convenience targets ───────────────────────────────────────
.PHONY: run
run: release | output
	./$(BINDIR)/$(TARGET) --threads 8 --tasks 2000

.PHONY: benchmark
benchmark: release | output
	./$(BINDIR)/$(TARGET) --threads 8 --tasks 3000 --benchmark --export-csv

.PHONY: benchmark-priority
benchmark-priority: release | output
	./$(BINDIR)/$(TARGET) --benchmark --tasks 3000 --policy priority --export-csv

.PHONY: benchmark-io
benchmark-io: release | output
	./$(BINDIR)/$(TARGET) --benchmark --tasks 2000 --task-type io --export-csv

.PHONY: benchmark-mixed
benchmark-mixed: release | output
	./$(BINDIR)/$(TARGET) --benchmark --tasks 2000 --task-type mixed --export-csv

# ── Clean ─────────────────────────────────────────────────────
.PHONY: clean
clean:
	$(RM) -r $(OBJDIR) $(BINDIR)
	@echo "✔  Cleaned build artifacts"

.PHONY: clean-all
clean-all: clean
	$(RM) -r output
	@echo "✔  Cleaned everything"

# ── Dependency generation ─────────────────────────────────────
-include $(OBJS:.o=.d)
$(OBJDIR)/%.d: $(SRCDIR)/%.cpp | $(OBJDIR)
	$(CXX) $(STD) -I$(INCDIR) -MM -MT '$(OBJDIR)/$*.o' $< > $@

.PHONY: test
test: release | output
	$(CXX) $(CXXFLAGS_REL) -I$(INCDIR) tests/test_basic.cpp \
	    $(SRCDIR)/TaskQueue.cpp $(SRCDIR)/ThreadPool.cpp \
	    $(SRCDIR)/Scheduler.cpp $(SRCDIR)/Benchmark.cpp \
	    -o $(BINDIR)/test_basic $(LDFLAGS)
	@echo "✔  Built tests → $(BINDIR)/test_basic"
	@./$(BINDIR)/test_basic
