# 多人管理聊天室系統：Docker + RESTful API 延伸版

本專案以 C 語言 TCP Socket 實作多人聊天室，保留原本的歷史訊息、文字截圖快照、管理員禁言與踢人功能，並新增：

1. Docker 容器化包裝
2. Open-Meteo 天氣查詢 RESTful API
3. TDX 公車到站時刻 RESTful API

---

## 一、功能列表

### 聊天室舊功能

- 多人 TCP 聊天室
- Server 可廣播公告
- 歷史訊息保存到 `chat_history.txt`
- `/history` 查看最近歷史訊息
- `/snapshot` 建立聊天文字截圖快照 `snapshot_YYYYMMDD_HHMMSS.txt`
- `/users` 查看線上使用者
- `/admin 1234` 取得管理員權限
- `/mute 名稱 秒數` 暫時禁言
- `/mute 名稱 forever` 永久禁言，但使用者仍可留在聊天室觀看訊息
- `/unmute 名稱` 解除禁言
- `/kick 名稱` 踢出使用者

### 新增 RESTful API 功能

- `/weather` 查詢台北目前天氣
- `/bus` 查詢預設公車到站時刻：Taipei 307
- `/bus City Route` 查詢指定城市與路線，例如 `/bus Taipei 307`

### 新增 Docker 功能

- `Dockerfile`
- `docker-build.sh`
- `docker-run-server.sh`
- `Makefile` Docker 指令

---

## 二、編譯方式

```bash
make
```

或手動編譯：

```bash
gcc -Wall -Wextra -std=gnu11 multi_server.c -o server
gcc -Wall -Wextra -std=gnu11 multi_client.c -o client
```

---

## 三、本機執行方式

### 啟動 Server

```bash
./server 8888
```

### 啟動 Client

另開一個終端機：

```bash
./client 127.0.0.1 8888 David
```

可再開更多 Client：

```bash
./client 127.0.0.1 8888 Amy
./client 127.0.0.1 8888 Bob
```

---

## 四、聊天室指令

一般使用者：

```text
/help
/history
/snapshot
/users
/weather
/bus
/bus Taipei 307
exit
```

管理員：

```text
/admin 1234
/mute Bob 60
/mute Bob forever
/unmute Bob
/kick Bob
```

---

## 五、RESTful API：天氣查詢

使用者在聊天室輸入：

```text
/weather
```

Server 會使用 `curl` 呼叫 Open-Meteo RESTful API，查詢台北目前天氣，並回傳溫度與風速。

範例輸出：

```text
[天氣查詢] Taipei 台北目前天氣
溫度：28.3 °C
風速：12.5 km/h
```

此功能不需要 API Key。

---

## 六、RESTful API：公車到站時刻查詢

使用者在聊天室輸入：

```text
/bus
```

預設查詢：

```text
Taipei 307
```

也可以指定城市與路線：

```text
/bus Taipei 307
```

Server 會先向 TDX 取得 access token，再呼叫 TDX 公車預估到站 API，回傳站牌名稱與預估到站分鐘數。

範例輸出：

```text
[公車到站查詢] Taipei 307
站牌：捷運善導寺站
預估到站：約 5 分鐘
```

### TDX 金鑰設定

公車 API 需要 TDX Client ID 與 Client Secret。執行前請設定環境變數：

```bash
export TDX_CLIENT_ID="你的ClientId"
export TDX_CLIENT_SECRET="你的ClientSecret"
```

如果沒有設定，聊天室輸入 `/bus` 時會提示：

```text
[公車查詢] 無法取得 TDX Token。
```

---

## 七、Docker 執行方式

### 建立 Docker image

```bash
make docker-build
```

或：

```bash
./docker-build.sh
```

### 啟動 Server 容器

若只測天氣功能，不需 TDX 金鑰：

```bash
docker run --rm -it -p 8888:8888 chatroom-davidlu-92
```

若要測公車功能，請先設定 TDX 金鑰：

```bash
export TDX_CLIENT_ID="你的ClientId"
export TDX_CLIENT_SECRET="你的ClientSecret"
make docker-run-server
```

或：

```bash
./docker-run-server.sh
```

### Client 連線

Client 可以直接在本機端執行：

```bash
./client 127.0.0.1 8888 David
```

---

## 八、測試流程建議

1. 編譯：

```bash
make clean
make
```

2. 啟動 Server：

```bash
./server 8888
```

3. 啟動 Client：

```bash
./client 127.0.0.1 8888 David
```

4. 測試舊功能：

```text
/users
/history
/snapshot
/admin 1234
/mute David 10
/unmute David
```

5. 測試新功能：

```text
/weather
/bus
/bus Taipei 307
```

6. 測試 Docker：

```bash
make docker-build
make docker-run-server
```

---

## 九、注意事項

- `/weather` 不需要 API Key，但需要主機或容器可以連上網路。
- `/bus` 需要 TDX API 金鑰。
- Docker 版本已安裝 `curl`，所以可以在容器內呼叫 RESTful API。
- `127.0.0.1` 是 localhost，代表在同一台電腦模擬多個 client。
- 如果不同電腦連線，client 端要改成 Server 電腦在區域網路中的 IP。
