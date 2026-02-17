server: LinuxTinyServer.cpp Plugin.h
	g++ --std=c++17 -g -fpermissive -Wall -Werror LinuxTinyServer.cpp -pthread -o server


client: client.cpp
	g++ --std=c++17 client.cpp -o client


all: server client


clean: 
	rm -f server client