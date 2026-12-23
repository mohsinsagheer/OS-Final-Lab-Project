CXX      := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -pthread -Iinclude -MMD -MP
LDFLAGS  := -pthread

BUILD_DIR := build
BIN_DIR   := bin

TARGET      := $(BIN_DIR)/search_engine
TEST_TARGET := $(BIN_DIR)/test_suite

SRCS := src/main.cpp \
        src/thread_pool.cpp \
        src/result_collector.cpp \
        src/file_filter.cpp \
        src/file_index.cpp \
        src/search_engine.cpp \
        src/metrics.cpp \
        src/terminal_ui.cpp

CORE_SRCS := $(filter-out src/main.cpp, $(SRCS))

OBJS      := $(patsubst src/%.cpp,$(BUILD_DIR)/%.o,$(SRCS))
CORE_OBJS := $(patsubst src/%.cpp,$(BUILD_DIR)/%.o,$(CORE_SRCS))
TEST_OBJ  := $(BUILD_DIR)/test_suite.o
DEPS      := $(OBJS:.o=.d) $(TEST_OBJ:.o=.d)

.PHONY: all release debug test sample benchmark clean

all: release

release: CXXFLAGS += -O2 -DNDEBUG
release: $(TARGET)

debug: CXXFLAGS += -g -O0 -fsanitize=thread
debug: LDFLAGS += -fsanitize=thread
debug: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(BIN_DIR)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS)
	@echo "Built $(TARGET)"

$(BUILD_DIR)/%.o: src/%.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TEST_TARGET): $(CORE_OBJS) $(TEST_OBJ)
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CORE_OBJS) $(TEST_OBJ) -o $@ $(LDFLAGS)

$(TEST_OBJ): tests/test_suite.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -O2 -c $< -o $@

test: CXXFLAGS += -O2
test: $(TEST_TARGET) sample
	./$(TEST_TARGET)

sample:
	@mkdir -p sample_data/docs sample_data/src_samples sample_data/logs sample_data/nested/level1/level2
	@echo "# Multithreaded File Search Engine" > sample_data/docs/overview.md
	@echo "Uses POSIX pthreads, mutexes, condition variables, and semaphores." >> sample_data/docs/overview.md
	@echo "Thread pools avoid repeated pthread_create overhead." >> sample_data/docs/architecture.txt
	@echo "Background indexing uses pthread_rwlock_t for concurrent readers." >> sample_data/docs/architecture.txt
	@printf '#include <pthread.h>\nint main() { /* thread pool worker */ return 0; }\n' > sample_data/src_samples/worker.cpp
	@printf '#ifndef CONFIG_H\n#define CONFIG_H\n// pthread mutex and semaphore config\n#endif\n' > sample_data/src_samples/config.h
	@printf '{"threads": 4, "mode": "both", "engine": "pthread"}\n' > sample_data/src_samples/config.json
	@for i in 1 2 3 4 5; do \
		printf "2026-12-18 INFO Worker %d initialized pthread_mutex_t\n" $$i > sample_data/logs/worker_$$i.log; \
	done
	@echo "Deeply nested pthread semaphore sample file" > sample_data/nested/level1/level2/deep_notes.txt
	@printf 'ELF\x00\x01\x02\x03BINARY_BLOB' > sample_data/nested/binary_sample.bin
	@echo "Sample test files generated in sample_data/"

benchmark: release sample
	./$(TARGET) --dir sample_data --query pthread --benchmark --bench-threads 1,2,4,8

clean:
	rm -rf $(BUILD_DIR) $(BIN_DIR)

-include $(DEPS)
