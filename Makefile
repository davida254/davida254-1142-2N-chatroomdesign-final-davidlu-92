CC=gcc
CFLAGS=-Wall -Wextra -std=gnu11
IMAGE_NAME=chatroom-davidlu-92
PORT=8888

all: server client

server: multi_server.c
	$(CC) $(CFLAGS) multi_server.c -o server

client: multi_client.c
	$(CC) $(CFLAGS) multi_client.c -o client

clean:
	rm -f server client chat_history.txt snapshot_*.txt

docker-build:
	docker build -t $(IMAGE_NAME) .

docker-run-server:
	docker run --rm -it -p $(PORT):$(PORT) \
		-e TDX_CLIENT_ID=$$TDX_CLIENT_ID \
		-e TDX_CLIENT_SECRET=$$TDX_CLIENT_SECRET \
		$(IMAGE_NAME)

docker-run-client:
	docker run --rm -it --network host $(IMAGE_NAME) ./client 127.0.0.1 $(PORT) DockerClient
