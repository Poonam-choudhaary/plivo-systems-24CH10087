# CC ?= cc
# CFLAGS ?= -O2 -Wall

# all: sender receiver

# sender: sender.c
# 	$(CC) $(CFLAGS) -o sender sender.c

# receiver: receiver.c
# 	$(CC) $(CFLAGS) -o receiver receiver.c

# clean:
# 	rm -f sender receiver

CXX = g++
CXXFLAGS = -O3 -Wall -std=c++17 -pthread

all: sender receiver

sender: sender.c
	$(CXX) $(CXXFLAGS) sender.c -o sender

receiver: receiver.c
	$(CXX) $(CXXFLAGS) receiver.c -o receiver

clean:
	rm -f sender receiver