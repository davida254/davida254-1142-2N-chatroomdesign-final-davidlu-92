#!/bin/bash
set -e
docker run --rm -it -p 8888:8888 \
  -e TDX_CLIENT_ID="$TDX_CLIENT_ID" \
  -e TDX_CLIENT_SECRET="$TDX_CLIENT_SECRET" \
  chatroom-davidlu-92
