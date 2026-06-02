FROM gcc:13

WORKDIR /app

RUN apt-get update && apt-get install -y curl && rm -rf /var/lib/apt/lists/*

COPY . .

RUN make

EXPOSE 8888

CMD ["./server", "8888"]
