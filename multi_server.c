#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <ctype.h>

#define MAX_CLIENTS 20
#define BUFFER_SIZE 1024
#define LARGE_BUFFER 65536
#define NAME_SIZE 32
#define ADMIN_PASSWORD "1234"
#define HISTORY_FILE "chat_history.txt"

// mute_until: 0 = not muted, -1 = muted forever, otherwise unix timestamp
typedef struct {
    int fd;
    char name[NAME_SIZE];
    int is_admin;
    long mute_until;
} Client;

Client clients[MAX_CLIENTS];

void trim_newline(char *s) {
    s[strcspn(s, "\r\n")] = '\0';
}

void now_string(char *out, size_t size) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(out, size, "%Y-%m-%d %H:%M:%S", t);
}

void save_history(const char *message) {
    FILE *fp = fopen(HISTORY_FILE, "a");
    if (!fp) {
        perror("open history failed");
        return;
    }
    char ts[32];
    now_string(ts, sizeof(ts));
    fprintf(fp, "[%s] %s\n", ts, message);
    fclose(fp);
}

void send_to_fd(int fd, const char *message) {
    if (fd > 0 && message != NULL) {
        send(fd, message, strlen(message), 0);
    }
}

void broadcast_message(const char *message) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd > 0) {
            send_to_fd(clients[i].fd, message);
        }
    }
}

int find_client_index_by_name(const char *name) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd > 0 && strcmp(clients[i].name, name) == 0) return i;
    }
    return -1;
}

void remove_client(int idx) {
    if (idx < 0 || idx >= MAX_CLIENTS || clients[idx].fd <= 0) return;

    char msg[BUFFER_SIZE];
    snprintf(msg, sizeof(msg), "[系統] %s 已離開聊天室\n", clients[idx].name);
    printf("%s", msg);
    save_history(msg);

    close(clients[idx].fd);
    clients[idx].fd = 0;
    clients[idx].name[0] = '\0';
    clients[idx].is_admin = 0;
    clients[idx].mute_until = 0;

    broadcast_message(msg);
}

void send_history(int fd, int last_n) {
    FILE *fp = fopen(HISTORY_FILE, "r");
    if (!fp) {
        send_to_fd(fd, "[系統] 目前沒有歷史訊息。\n");
        return;
    }

    char lines[100][BUFFER_SIZE];
    int count = 0;
    char line[BUFFER_SIZE];
    while (fgets(line, sizeof(line), fp)) {
        strncpy(lines[count % 100], line, BUFFER_SIZE - 1);
        lines[count % 100][BUFFER_SIZE - 1] = '\0';
        count++;
    }
    fclose(fp);

    int start = count > last_n ? count - last_n : 0;
    send_to_fd(fd, "========== 最近歷史訊息 ==========\n");
    for (int i = start; i < count; i++) {
        send_to_fd(fd, lines[i % 100]);
    }
    send_to_fd(fd, "==================================\n");
}

void create_snapshot(int fd) {
    char ts[32];
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(ts, sizeof(ts), "%Y%m%d_%H%M%S", t);

    char filename[64];
    snprintf(filename, sizeof(filename), "snapshot_%s.txt", ts);

    FILE *in = fopen(HISTORY_FILE, "r");
    FILE *out = fopen(filename, "w");
    if (!out) {
        send_to_fd(fd, "[系統] 建立截圖快照失敗。\n");
        if (in) fclose(in);
        return;
    }

    fprintf(out, "聊天室文字截圖 / 快照\n產生時間：%s\n\n", ts);
    if (in) {
        char line[BUFFER_SIZE];
        while (fgets(line, sizeof(line), in)) {
            fputs(line, out);
        }
        fclose(in);
    } else {
        fprintf(out, "目前尚無聊天紀錄。\n");
    }
    fclose(out);

    char msg[BUFFER_SIZE];
    snprintf(msg, sizeof(msg), "[系統] 已建立聊天截圖快照：%s\n", filename);
    send_to_fd(fd, msg);
}

void list_users(int fd) {
    send_to_fd(fd, "========== 線上使用者 ==========\n");
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd > 0) {
            char line[BUFFER_SIZE];
            char status[128] = "";
            if (clients[i].is_admin) strcat(status, " 管理員");
            if (clients[i].mute_until == -1) strcat(status, " 永久禁言");
            else if (clients[i].mute_until > time(NULL)) strcat(status, " 暫時禁言");
            snprintf(line, sizeof(line), "- %s%s\n", clients[i].name, status);
            send_to_fd(fd, line);
        }
    }
    send_to_fd(fd, "===============================\n");
}

int run_command_capture(const char *cmd, char *response, size_t response_size) {
    FILE *fp = popen(cmd, "r");
    if (fp == NULL) return 0;

    response[0] = '\0';
    char buffer[2048];
    while (fgets(buffer, sizeof(buffer), fp) != NULL) {
        strncat(response, buffer, response_size - strlen(response) - 1);
    }

    int status = pclose(fp);
    return status != -1 && strlen(response) > 0;
}

int json_get_number_after_key(const char *json, const char *key, double *value) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    char *pos = strstr(json, pattern);
    if (!pos) return 0;
    pos += strlen(pattern);
    while (*pos == ' ' || *pos == '\t') pos++;
    return sscanf(pos, "%lf", value) == 1;
}

int json_get_string_after_pattern(const char *json, const char *pattern, char *out, size_t out_size) {
    char *pos = strstr(json, pattern);
    if (!pos) return 0;
    pos += strlen(pattern);
    char *end = strchr(pos, '"');
    if (!end) return 0;
    size_t len = (size_t)(end - pos);
    if (len >= out_size) len = out_size - 1;
    strncpy(out, pos, len);
    out[len] = '\0';
    return 1;
}

void query_weather(int fd) {
    FILE *fp;
    char buffer[1024];
    char response[8192] = "";

    /*
      使用 Open-Meteo RESTful API
      current=temperature_2m,wind_speed_10m
      比 current_weather=true 更好解析
    */
    const char *cmd =
        "curl -s \"https://api.open-meteo.com/v1/forecast?"
        "latitude=25.0330&longitude=121.5654"
        "&current=temperature_2m,wind_speed_10m"
        "&timezone=Asia%2FTaipei\"";

    fp = popen(cmd, "r");
    if (fp == NULL) {
        send_to_fd(fd, "[天氣查詢] API 呼叫失敗，請確認主機可以連上網路。\n");
        return;
    }

    while (fgets(buffer, sizeof(buffer), fp) != NULL) {
        strncat(response, buffer, sizeof(response) - strlen(response) - 1);
    }

    pclose(fp);

    if (strlen(response) == 0) {
        send_to_fd(fd, "[天氣查詢] 沒有取得天氣資料。\n");
        return;
    }

    char *current_pos = strstr(response, "\"current\":");
if (current_pos == NULL) {
    send_to_fd(fd, "[天氣查詢] 找不到 current 天氣資料。\n");
    return;
}

char *temp_pos = strstr(current_pos, "\"temperature_2m\":");
char *wind_pos = strstr(current_pos, "\"wind_speed_10m\":");

    if (temp_pos == NULL || wind_pos == NULL) {
        char error_msg[BUFFER_SIZE];
        snprintf(error_msg, sizeof(error_msg),
                 "[天氣查詢] 解析天氣資料失敗。\n"
                 "API 回傳資料：%.300s\n",
                 response);
        send_to_fd(fd, error_msg);
        return;
    }

    double temperature = 0.0;
    double windspeed = 0.0;

    if (sscanf(temp_pos, "\"temperature_2m\":%lf", &temperature) != 1 ||
    sscanf(wind_pos, "\"wind_speed_10m\":%lf", &windspeed) != 1) {
    send_to_fd(fd, "[天氣查詢] 數值解析失敗。\n");
    return;
}

    char result[BUFFER_SIZE];
    snprintf(result, sizeof(result),
             "[天氣查詢] Taipei 即時天氣\n"
             "溫度：%.1f °C\n"
             "風速：%.1f km/h\n",
             temperature, windspeed);

    send_to_fd(fd, result);
}

void url_encode_simple(const char *src, char *dest, int dest_size) {
    int j = 0;

    for (int i = 0; src[i] != '\0' && j < dest_size - 1; i++) {
        if (src[i] == ' ') {
            if (j + 3 < dest_size) {
                dest[j++] = '%';
                dest[j++] = '2';
                dest[j++] = '0';
            }
        } else {
            dest[j++] = src[i];
        }
    }

    dest[j] = '\0';
}

void query_weather_by_city(int fd, const char *city) {
    FILE *fp;
    char buffer[2048];
    char response[20000] = "";
    char encoded_city[256];

    url_encode_simple(city, encoded_city, sizeof(encoded_city));

    // Step 1：用 Open-Meteo Geocoding API 查城市經緯度
    char geo_cmd[1024];
    snprintf(geo_cmd, sizeof(geo_cmd),
        "curl -s \"https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1&language=en&format=json\"",
        encoded_city
    );

    fp = popen(geo_cmd, "r");
    if (fp == NULL) {
        send_to_fd(fd, "[天氣查詢] 城市查詢 API 呼叫失敗。\n");
        return;
    }

    while (fgets(buffer, sizeof(buffer), fp) != NULL) {
        strncat(response, buffer, sizeof(response) - strlen(response) - 1);
    }

    pclose(fp);

    if (strlen(response) == 0 || strstr(response, "\"results\"") == NULL) {
        send_to_fd(fd, "[天氣查詢] 找不到城市資料，請確認城市英文名稱。\n");
        return;
    }

    char *lat_pos = strstr(response, "\"latitude\":");
    char *lon_pos = strstr(response, "\"longitude\":");
    char *name_pos = strstr(response, "\"name\":\"");
    char *country_pos = strstr(response, "\"country\":\"");

    if (lat_pos == NULL || lon_pos == NULL) {
        send_to_fd(fd, "[天氣查詢] 城市經緯度解析失敗。\n");
        return;
    }

    double latitude = 0.0;
    double longitude = 0.0;
    char city_name[128] = "";
    char country[128] = "";

    sscanf(lat_pos, "\"latitude\":%lf", &latitude);
    sscanf(lon_pos, "\"longitude\":%lf", &longitude);

    if (name_pos != NULL) {
        name_pos += strlen("\"name\":\"");
        char *end = strchr(name_pos, '"');
        if (end != NULL) {
            size_t len = (size_t)(end - name_pos);
            if (len >= sizeof(city_name)) len = sizeof(city_name) - 1;
            strncpy(city_name, name_pos, len);
            city_name[len] = '\0';
        }
    }

    if (country_pos != NULL) {
        country_pos += strlen("\"country\":\"");
        char *end = strchr(country_pos, '"');
        if (end != NULL) {
            size_t len = (size_t)(end - country_pos);
            if (len >= sizeof(country)) len = sizeof(country) - 1;
            strncpy(country, country_pos, len);
            country[len] = '\0';
        }
    }

    // Step 2：用經緯度查天氣
    char weather_response[20000] = "";
    char weather_cmd[2048];

    snprintf(weather_cmd, sizeof(weather_cmd),
        "curl -s \"https://api.open-meteo.com/v1/forecast?"
        "latitude=%.4f&longitude=%.4f"
        "&current=temperature_2m,wind_speed_10m"
        "&timezone=auto\"",
        latitude,
        longitude
    );

    fp = popen(weather_cmd, "r");
    if (fp == NULL) {
        send_to_fd(fd, "[天氣查詢] 天氣 API 呼叫失敗。\n");
        return;
    }

    while (fgets(buffer, sizeof(buffer), fp) != NULL) {
        strncat(weather_response, buffer, sizeof(weather_response) - strlen(weather_response) - 1);
    }

    pclose(fp);

    char *current_pos = strstr(weather_response, "\"current\":");
    if (current_pos == NULL) {
        send_to_fd(fd, "[天氣查詢] 找不到 current 天氣資料。\n");
        return;
    }

    char *temp_pos = strstr(current_pos, "\"temperature_2m\":");
    char *wind_pos = strstr(current_pos, "\"wind_speed_10m\":");

    if (temp_pos == NULL || wind_pos == NULL) {
        send_to_fd(fd, "[天氣查詢] 解析天氣資料失敗。\n");
        return;
    }

    double temperature = 0.0;
    double windspeed = 0.0;

    if (sscanf(temp_pos, "\"temperature_2m\":%lf", &temperature) != 1 ||
        sscanf(wind_pos, "\"wind_speed_10m\":%lf", &windspeed) != 1) {
        send_to_fd(fd, "[天氣查詢] 數值解析失敗。\n");
        return;
    }

    char result[BUFFER_SIZE];
    snprintf(result, sizeof(result),
        "[天氣查詢] %s, %s 即時天氣\n"
        "緯度：%.4f\n"
        "經度：%.4f\n"
        "溫度：%.1f °C\n"
        "風速：%.1f km/h\n",
        strlen(city_name) > 0 ? city_name : city,
        strlen(country) > 0 ? country : "Unknown",
        latitude,
        longitude,
        temperature,
        windspeed
    );

    send_to_fd(fd, result);
}

int get_tdx_token(char *token, int token_size) {
    char *client_id = getenv("TDX_CLIENT_ID");
    char *client_secret = getenv("TDX_CLIENT_SECRET");

    if (client_id == NULL || client_secret == NULL || strlen(client_id) == 0 || strlen(client_secret) == 0) {
        return 0;
    }

    char cmd[8192];
    char response[LARGE_BUFFER];

    snprintf(cmd, sizeof(cmd),
        "curl -s --max-time 10 -X POST \"https://tdx.transportdata.tw/auth/realms/TDXConnect/protocol/openid-connect/token\" "
        "-H \"content-type: application/x-www-form-urlencoded\" "
        "-d \"grant_type=client_credentials&client_id=%s&client_secret=%s\"",
        client_id, client_secret);

    if (!run_command_capture(cmd, response, sizeof(response))) return 0;

    return json_get_string_after_pattern(response, "\"access_token\":\"", token, token_size);
}

void query_bus(int fd, const char *city, const char *route) {
    char token[4096];
    char response[LARGE_BUFFER];

    if (!get_tdx_token(token, sizeof(token))) {
        send_to_fd(fd,
            "[公車查詢] 無法取得 TDX Token。\n"
            "請先設定環境變數：\n"
            "export TDX_CLIENT_ID=\"你的ClientId\"\n"
            "export TDX_CLIENT_SECRET=\"你的ClientSecret\"\n"
            "Docker 執行時也要用 -e 帶入。\n");
        return;
    }

    char cmd[12000];
    snprintf(cmd, sizeof(cmd),
    "curl -s "
    "-H \"Authorization: Bearer %s\" "
    "\"https://tdx.transportdata.tw/api/basic/v2/Bus/EstimatedTimeOfArrival/City/%s/%s?\\$top=10&\\$format=JSON\"",
    token,
    city,
    route
);

    if (!run_command_capture(cmd, response, sizeof(response))) {
        send_to_fd(fd, "[公車查詢] API 呼叫失敗，請確認網路或 TDX 金鑰。\n");
        return;
    }

    if (strstr(response, "error") || strstr(response, "Unauthorized")) {
        send_to_fd(fd, "[公車查詢] TDX 回傳錯誤，請確認 ClientId / ClientSecret 是否正確。\n");
        return;
    }

    char *stop_pos = strstr(response, "\"StopName\"");
    if (!stop_pos) {
        send_to_fd(fd, "[公車查詢] 查無站牌資料，請確認城市與路線名稱。\n");
        return;
    }

    char stop_name[128] = "未知站牌";
    char *zh_pos = strstr(stop_pos, "\"Zh_tw\":\"");
    if (zh_pos) {
        zh_pos += strlen("\"Zh_tw\":\"");
        char *end = strchr(zh_pos, '"');
        if (end) {
            size_t len = (size_t)(end - zh_pos);
            if (len >= sizeof(stop_name)) len = sizeof(stop_name) - 1;
            strncpy(stop_name, zh_pos, len);
            stop_name[len] = '\0';
        }
    }

    int estimate_time = -1;
    char *estimate_pos = strstr(stop_pos, "\"EstimateTime\":");
    if (estimate_pos) {
        sscanf(estimate_pos, "\"EstimateTime\":%d", &estimate_time);
    }

    int stop_status = -1;
    char *status_pos = strstr(stop_pos, "\"StopStatus\":");
    if (status_pos) {
        sscanf(status_pos, "\"StopStatus\":%d", &stop_status);
    }

    char result[BUFFER_SIZE];
    if (estimate_time >= 0) {
        snprintf(result, sizeof(result),
            "[公車到站查詢] %s %s\n"
            "站牌：%s\n"
            "預估到站：約 %d 分鐘\n",
            city, route, stop_name, estimate_time / 60);
    } else {
        snprintf(result, sizeof(result),
            "[公車到站查詢] %s %s\n"
            "站牌：%s\n"
            "目前狀態：未提供預估時間，StopStatus=%d，可能尚未發車、末班已過或資料未更新。\n",
            city, route, stop_name, stop_status);
    }

    send_to_fd(fd, result);
}

void show_help(int fd) {
    const char *help =
        "可用指令：\n"
        "/help 查看指令\n"
        "/history 查看最近歷史訊息\n"
        "/snapshot 建立聊天文字截圖快照\n"
        "/users 查看線上使用者\n"
        "/weather [City] 查詢指定城市天氣，例如 /weather Taipei\n"
        "/bus 查詢預設公車到站時刻：Taipei 307\n"
        "/bus City Route 查詢指定城市與路線，例如 /bus Taipei 307\n"
        "/admin 1234 取得管理員權限\n"
        "/mute 名稱 秒數 禁言指定秒數，例如 /mute David 60\n"
        "/mute 名稱 forever 永久禁言，但仍可留在聊天室觀看\n"
        "/unmute 名稱 解除禁言\n"
        "/kick 名稱 踢出使用者\n"
        "exit 離開聊天室\n";
    send_to_fd(fd, help);
}

void handle_command(int idx, char *buffer) {
    char cmd[64], arg1[NAME_SIZE], arg2[64];
    cmd[0] = arg1[0] = arg2[0] = '\0';
    sscanf(buffer, "%63s %31s %63s", cmd, arg1, arg2);

    if (strcmp(cmd, "/help") == 0) {
        show_help(clients[idx].fd);
    } else if (strcmp(cmd, "/history") == 0) {
        send_history(clients[idx].fd, 20);
    } else if (strcmp(cmd, "/snapshot") == 0) {
        create_snapshot(clients[idx].fd);
    } else if (strcmp(cmd, "/users") == 0) {
        list_users(clients[idx].fd);
    } else if (strncmp(buffer, "/weather", 8) == 0) {
        char city[128] = "Taipei";

        // /weather 後面有輸入城市才讀取，例如：/weather Keelung
        if (strlen(buffer) > 9) {
            sscanf(buffer + 9, "%127[^\n]", city);
        }

        query_weather_by_city(clients[idx].fd, city);
    } else if (strcmp(cmd, "/bus") == 0) {
        const char *city = arg1[0] ? arg1 : "Taipei";
        const char *route = arg2[0] ? arg2 : "307";
        query_bus(clients[idx].fd, city, route);
    } else if (strcmp(cmd, "/admin") == 0) {
        if (strcmp(arg1, ADMIN_PASSWORD) == 0) {
            clients[idx].is_admin = 1;
            send_to_fd(clients[idx].fd, "[系統] 你已取得管理員權限。\n");
        } else {
            send_to_fd(clients[idx].fd, "[系統] 管理員密碼錯誤。\n");
        }
    } else if (strcmp(cmd, "/mute") == 0) {
        if (!clients[idx].is_admin) {
            send_to_fd(clients[idx].fd, "[系統] 權限不足，只有管理員可以禁言。\n");
            return;
        }
        if (arg1[0] == '\0' || arg2[0] == '\0') {
            send_to_fd(clients[idx].fd, "用法：/mute 名稱 秒數 或 /mute 名稱 forever\n");
            return;
        }
        int target = find_client_index_by_name(arg1);
        if (target < 0) {
            send_to_fd(clients[idx].fd, "[系統] 找不到該使用者。\n");
            return;
        }
        if (strcmp(arg2, "forever") == 0) {
            clients[target].mute_until = -1;
        } else {
            int seconds = atoi(arg2);
            if (seconds <= 0) {
                send_to_fd(clients[idx].fd, "[系統] 禁言秒數必須大於 0。\n");
                return;
            }
            clients[target].mute_until = time(NULL) + seconds;
        }
        char msg[BUFFER_SIZE];
        snprintf(msg, sizeof(msg), "[系統] %s 已被管理員禁言：%s\n", clients[target].name, arg2);
        printf("%s", msg);
        save_history(msg);
        broadcast_message(msg);
    } else if (strcmp(cmd, "/unmute") == 0) {
        if (!clients[idx].is_admin) {
            send_to_fd(clients[idx].fd, "[系統] 權限不足，只有管理員可以解除禁言。\n");
            return;
        }
        int target = find_client_index_by_name(arg1);
        if (target < 0) {
            send_to_fd(clients[idx].fd, "[系統] 找不到該使用者。\n");
            return;
        }
        clients[target].mute_until = 0;
        char msg[BUFFER_SIZE];
        snprintf(msg, sizeof(msg), "[系統] %s 已被解除禁言。\n", clients[target].name);
        printf("%s", msg);
        save_history(msg);
        broadcast_message(msg);
    } else if (strcmp(cmd, "/kick") == 0) {
        if (!clients[idx].is_admin) {
            send_to_fd(clients[idx].fd, "[系統] 權限不足，只有管理員可以踢人。\n");
            return;
        }
        int target = find_client_index_by_name(arg1);
        if (target < 0) {
            send_to_fd(clients[idx].fd, "[系統] 找不到該使用者。\n");
            return;
        }
        char msg[BUFFER_SIZE];
        snprintf(msg, sizeof(msg), "[系統] %s 已被管理員踢出聊天室。\n", clients[target].name);
        send_to_fd(clients[target].fd, "[系統] 你已被管理員踢出聊天室。\n");
        printf("%s", msg);
        save_history(msg);
        close(clients[target].fd);
        clients[target].fd = 0;
        clients[target].name[0] = '\0';
        clients[target].is_admin = 0;
        clients[target].mute_until = 0;
        broadcast_message(msg);
    } else {
        send_to_fd(clients[idx].fd, "[系統] 未知指令，輸入 /help 查看指令。\n");
    }
}

int is_muted(int idx) {
    if (clients[idx].mute_until == 0) return 0;
    if (clients[idx].mute_until == -1) return 1;
    if (time(NULL) < clients[idx].mute_until) return 1;

    clients[idx].mute_until = 0;
    send_to_fd(clients[idx].fd, "[系統] 你的禁言時間已結束。\n");
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <port>\n", argv[0]);
        return 1;
    }

    int server_fd, new_socket, max_fd;
    struct sockaddr_in server_addr, client_addr;
    socklen_t addrlen = sizeof(client_addr);
    char buffer[BUFFER_SIZE];

    memset(clients, 0, sizeof(clients));

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket failed");
        return 1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(atoi(argv[1]));

    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind failed");
        return 1;
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen failed");
        return 1;
    }

    printf("多人管理聊天室 Server 已啟動，Port: %s\n", argv[1]);
    printf("Server 可直接輸入公告，輸入 exit 關閉。\n");

    while (1) {
        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(server_fd, &readfds);
        FD_SET(STDIN_FILENO, &readfds);
        max_fd = server_fd;

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd > 0) {
                FD_SET(clients[i].fd, &readfds);
                if (clients[i].fd > max_fd) max_fd = clients[i].fd;
            }
        }

        if (select(max_fd + 1, &readfds, NULL, NULL, NULL) < 0) {
            perror("select failed");
            break;
        }

        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            memset(buffer, 0, BUFFER_SIZE);
            if (fgets(buffer, BUFFER_SIZE, stdin) == NULL) continue;
            trim_newline(buffer);

            if (strcmp(buffer, "exit") == 0) {
                broadcast_message("[系統] Server 即將關閉。\n");
                break;
            }

            char msg[BUFFER_SIZE + 64];
            snprintf(msg, sizeof(msg), "[Server公告] %s\n", buffer);
            printf("%s", msg);
            save_history(msg);
            broadcast_message(msg);
        }

        if (FD_ISSET(server_fd, &readfds)) {
            new_socket = accept(server_fd, (struct sockaddr *)&client_addr, &addrlen);
            if (new_socket < 0) continue;

            int added = 0;
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (clients[i].fd == 0) {
                    clients[i].fd = new_socket;
                    snprintf(clients[i].name, NAME_SIZE, "Client%d", new_socket);
                    clients[i].is_admin = 0;
                    clients[i].mute_until = 0;
                    added = 1;
                    break;
                }
            }

            if (!added) {
                send_to_fd(new_socket, "[系統] 聊天室人數已滿。\n");
                close(new_socket);
                continue;
            }
        }

        for (int i = 0; i < MAX_CLIENTS; i++) {
            int fd = clients[i].fd;
            if (fd > 0 && FD_ISSET(fd, &readfds)) {
                memset(buffer, 0, BUFFER_SIZE);
                int bytes = recv(fd, buffer, BUFFER_SIZE - 1, 0);
                if (bytes <= 0) {
                    remove_client(i);
                    continue;
                }

                buffer[bytes] = '\0';
                trim_newline(buffer);

                if (strncmp(buffer, "NAME:", 5) == 0) {
                    char newname[NAME_SIZE];
                    strncpy(newname, buffer + 5, NAME_SIZE - 1);
                    newname[NAME_SIZE - 1] = '\0';

                    if (strlen(newname) == 0 || find_client_index_by_name(newname) >= 0) {
                        snprintf(newname, NAME_SIZE, "Client%d", fd);
                    }

                    strncpy(clients[i].name, newname, NAME_SIZE - 1);
                    clients[i].name[NAME_SIZE - 1] = '\0';

                    char msg[BUFFER_SIZE];
                    snprintf(msg, sizeof(msg), "[系統] %s 加入聊天室。\n", clients[i].name);
                    printf("新使用者加入：%s:%d，名稱：%s\n", inet_ntoa(client_addr.sin_addr), ntohs(client_addr.sin_port), clients[i].name);
                    save_history(msg);
                    broadcast_message(msg);
                    show_help(fd);
                    continue;
                }

                if (strcmp(buffer, "exit") == 0) {
                    remove_client(i);
                    continue;
                }

                if (buffer[0] == '/') {
                    handle_command(i, buffer);
                    continue;
                }

                if (is_muted(i)) {
                    send_to_fd(fd, "[系統] 你目前被禁言，不能發送訊息，但仍可觀看聊天室。\n");
                    continue;
                }

                char msg[BUFFER_SIZE + NAME_SIZE + 32];
                snprintf(msg, sizeof(msg), "%s: %s\n", clients[i].name, buffer);
                printf("%s", msg);
                save_history(msg);
                broadcast_message(msg);
            }
        }
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd > 0) close(clients[i].fd);
    }
    close(server_fd);
    return 0;
}
