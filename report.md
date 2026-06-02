# 多人管理聊天室系統延伸報告

## 一、專案簡介

本專案以課程期中作業的聊天室伺服器為基礎，使用 C 語言 TCP Socket 實作多人聊天室。原本系統已具備多人同步聊天、歷史訊息保存、文字截圖快照、管理員登入、禁言、永久禁言、解除禁言、踢人與線上使用者查詢等功能。本次延伸作業依照需求新增 Docker 容器化與 RESTful API 互動功能，使聊天室不只可以傳遞訊息，也能與外部網路服務整合。

## 二、原有功能整合

原本聊天室的主要功能包含多人 TCP 連線、Server 廣播公告、歷史紀錄保存與管理員控制。使用者進入聊天室後，Server 會保存聊天訊息到 `chat_history.txt`，並可透過 `/history` 查看最近紀錄。使用者也可以輸入 `/snapshot`，將目前聊天歷史輸出成文字快照檔。管理員可透過 `/admin 1234` 取得權限，並使用 `/mute`、`/unmute`、`/kick` 等指令管理聊天室秩序。

## 三、新增功能一：Docker 容器化

本次延伸新增 `Dockerfile`，將聊天室 Server 包裝成 Docker 容器。Docker image 以 `gcc:13` 為基礎環境，並安裝 `curl`，讓容器內的 C 程式可以呼叫 RESTful API。建立 image 時會自動執行 `make` 編譯 `server` 與 `client`，容器啟動後會自動執行：

```bash
./server 8888
```

使用者可以透過以下指令建立與啟動容器：

```bash
make docker-build
make docker-run-server
```

也可以使用 script：

```bash
./docker-build.sh
./docker-run-server.sh
```

容器化的優點是可以降低不同電腦環境造成的問題，例如 gcc 版本不同、curl 是否安裝、Linux 套件是否完整等。只要執行環境支援 Docker，就能以相同方式啟動聊天室伺服器。

## 四、新增功能二：天氣 RESTful API 查詢

本次新增 `/weather` 指令。使用者在聊天室輸入 `/weather` 後，Server 會使用 `curl` 呼叫 Open-Meteo RESTful API，查詢台北目前天氣資料。API 回傳 JSON 格式資料後，Server 會解析其中的溫度與風速，再將結果回傳給使用者。

範例：

```text
/weather
```

回傳：

```text
[天氣查詢] Taipei 台北目前天氣
溫度：28.3 °C
風速：12.5 km/h
```

此功能展示聊天室 Server 可以根據特定字串指令觸發外部 RESTful API，並將即時資料整合到聊天室中。

## 五、新增功能三：公車到站時刻 RESTful API 查詢

本次新增 `/bus` 指令。使用者可以輸入：

```text
/bus
```

預設查詢台北市 307 公車，也可以輸入：

```text
/bus Taipei 307
```

指定城市與路線。Server 收到指令後，會先透過 TDX 驗證 API 取得 access token，再使用 token 呼叫 TDX 公車預估到站 API。API 回傳 JSON 後，Server 會解析站牌名稱與預估到站秒數，並轉換成分鐘顯示給使用者。

範例回傳：

```text
[公車到站查詢] Taipei 307
站牌：捷運善導寺站
預估到站：約 5 分鐘
```

由於 TDX API 需要 Client ID 與 Client Secret，因此程式使用環境變數讀取金鑰：

```bash
export TDX_CLIENT_ID="你的ClientId"
export TDX_CLIENT_SECRET="你的ClientSecret"
```

這樣可以避免把金鑰寫死在程式碼中，也比較符合安全性原則。

## 六、系統整合方式

本專案的指令解析集中在 `handle_command()` 函式。當使用者輸入 `/weather` 時，Server 會呼叫 `query_weather()`；當使用者輸入 `/bus` 時，Server 會呼叫 `query_bus()`。因此新功能與舊有的 `/history`、`/snapshot`、`/users`、`/admin`、`/mute`、`/kick` 等功能使用相同的指令架構，整體設計一致。

## 七、結論

本次延伸作業完成兩項主要需求：第一，將聊天室伺服器容器化，提供 Dockerfile、Makefile 與 script 讓使用者快速建立與執行容器；第二，導入 RESTful API 互動功能，提供天氣查詢與公車到站時刻查詢。透過這些新增功能，原本的多人聊天室從單純的 Socket 傳訊系統，延伸成可以與外部資料服務互動的網路應用程式。
