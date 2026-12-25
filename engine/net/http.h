// 很小的 HTTP/1.1＋WebSocket 伺服器：單一執行緒、poll()，只用 POSIX，不依賴任何函式庫。
// 給 mooso serve 用：靜態檔、世界節點、排行榜走 HTTP；多人連線走 WebSocket。
// 設計給「放在反向代理（nginx、Caddy）後面，或內部網路直接用」：沒有 TLS，要 https／wss 請讓代理處理。
#pragma once
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../core/base.h"

namespace mo {

struct HttpRequest {
    std::string method, path, query, body, peer;
    std::unordered_map<std::string, std::string> headers;      // 名稱一律小寫
    int conn = 0;
    std::string header(const char* name) const { auto it = headers.find(name); return it == headers.end() ? std::string() : it->second; }
};
struct HttpResponse {
    int status = 200;
    std::string type = "text/plain; charset=utf-8", body;
    std::vector<std::pair<std::string, std::string>> headers;
};

struct NetServer {
    std::function<void(const HttpRequest&, HttpResponse&)> onHttp;
    std::function<bool(const HttpRequest&)> onWsAccept;                          // 回 true 才升級成 WebSocket
    std::function<void(int conn, const HttpRequest&)> onWsOpen;
    std::function<void(int conn)> onWsClose;
    std::function<void(int conn, const u8* data, size_t n, bool text)> onWsMessage;
    size_t maxBody = 1 << 20, maxConns = 1024, maxOut = 8 << 20;

    bool listen(const std::string& host, int port, std::string* err);
    void poll(int timeoutMs);                                                    // 處理一輪網路事件；回呼都在這裡面被呼叫
    bool wsSend(int conn, const void* data, size_t n, bool text = false);
    void closeConn(int conn);
    int port() const { return port_; }
    size_t wsCount() const;
    void shutdown();
    ~NetServer() { shutdown(); }

    // ---- 內部 ----
    struct Conn { int fd = -1, id = 0; bool ws = false, closing = false, dead = false; std::string in, out, frag, peer; int fragOp = 0; f64 born = 0, active = 0; };
    std::vector<Conn> conns_;
    int lfd_ = -1, port_ = 0, nextId_ = 1;
    Conn* find(int id);
    void handleHttp(Conn& c);
    void handleWs(Conn& c);
    void flush(Conn& c);
    void drop(Conn& c);
};

std::string sha1(const std::string& s);            // 20 個位元組
std::string httpDate();
const char* mimeType(const std::string& path);

}  // namespace mo
