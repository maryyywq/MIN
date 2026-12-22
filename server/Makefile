CC = gcc
CFLAGS = -Wall -Wextra -pthread -I/usr/include/postgresql -D_GNU_SOURCE
LDFLAGS = -lpq -lpthread -lcrypt -lwebsockets -lsodium

SRCDIR = src
OBJDIR = obj

# Main server sources
SOURCES = $(filter-out $(SRCDIR)/tests.c, $(wildcard $(SRCDIR)/*.c))
OBJECTS = $(patsubst $(SRCDIR)/%.c, $(OBJDIR)/%.o, $(SOURCES))
TARGET = server

# Test suite sources (exclude main.c)
TEST_SOURCES = $(filter-out $(SRCDIR)/main.c, $(SOURCES))
TEST_OBJECTS = $(patsubst $(SRCDIR)/%.c, $(OBJDIR)/%.o, $(TEST_SOURCES))
TEST_TARGET = run_tests

all: $(TARGET)

$(TARGET): $(OBJECTS)
	$(CC) $^ -o $@ $(LDFLAGS)

$(OBJDIR)/%.o: $(SRCDIR)/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR):
	mkdir -p $(OBJDIR)

# Testing target
$(TEST_TARGET): $(TEST_OBJECTS) $(OBJDIR)/tests.o
	$(CC) $^ -o $@ $(LDFLAGS)

test: $(TEST_TARGET)
	./$(TEST_TARGET)

clean:
	rm -rf $(OBJDIR) $(TARGET) $(TEST_TARGET)

.PHONY: all clean test

# Rebuild objects when the headers they include change
-include $(wildcard $(OBJDIR)/*.d)
