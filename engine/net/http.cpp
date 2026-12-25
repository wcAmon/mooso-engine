#include "http.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>

#include "../world/recipe.h"       // base64

namespace mo {
namespace {
f64 nowSec() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (f64)ts.tv_sec + ts.tv_nsec * 1e-9; }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32); return s; }
std::string trim(const std::string& s) { size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t\r"); return a == std::string::npos ? std::string() : s.substr(a, b - a + 1); }
const char* statusText(int s) {
    switch (s) {
    case 101: return "Switching Protocols"; case 200: return "OK"; case 204: return "No Content"; case 304: return "Not Modified";
    case 400: return "Bad Request"; case 403: return "Forbidden"; case 404: return "Not Found"; case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large"; case 429: return "Too Many Requests"; case 431: return "Request Header Fields Too Large"; case 503: return "Service Unavailable";
    default: return "Error";
    }
}
u32 rol(u32 v, int n) { return (v << n) | (v >> (32 - n)); }
}  // namespace

std::string sha1(const std::string& s) {
    u32 h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string m = s;
    u64 bits = (u64)s.size() * 8;
    m.push_back((char)0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; i--) m.push_back((char)(bits >> (i * 8)));
    for (size_t o = 0; o < m.size(); o += 64) {
        u32 w[80];
        for (int i = 0; i < 16; i++) w[i] = (u32)(u8)m[o + i * 4] << 24 | (u32)(u8)m[o + i * 4 + 1] << 16 | (u32)(u8)m[o + i * 4 + 2] << 8 | (u32)(u8)m[o + i * 4 + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            u32 f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; } else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; } else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            u32 t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string out(20, 0);
    for (int i = 0; i < 5; i++) for (int k = 0; k < 4; k++) out[(size_t)i * 4 + k] = (char)(h[i] >> (24 - k * 8));
    return out;
}
std::string httpDate() {
    char buf[64]; time_t t = time(nullptr); tm g; gmtime_r(&t, &g);
    strftime(buf, sizeof buf, "%a, %d %b %Y %H:%M:%S GMT", &g);
    return buf;
}
const char* mimeType(const std::string& path) {
    size_t dot = path.rfind('.');
    std::string e = dot == std::string::npos ? "" : lower(path.substr(dot + 1));
    static const struct { const char* ext; const char* type; } T[] = {
        {"html", "text/html; charset=utf-8"}, {"js", "text/javascript; charset=utf-8"}, {"mjs", "text/javascript; charset=utf-8"}, {"css", "text/css; charset=utf-8"},
        {"json", "application/json; charset=utf-8"}, {"txt", "text/plain; charset=utf-8"}, {"wasm", "application/wasm"}, {"png", "image/png"}, {"jpg", "image/jpeg"},
        {"jpeg", "image/jpeg"}, {"webp", "image/webp"}, {"svg", "image/svg+xml"}, {"ico", "image/x-icon"}, {"mp3", "audio/mpeg"}, {"ogg", "audio/ogg"}, {"wav", "audio/wav"},
        {"woff2", "font/woff2"}, {"glb", "model/gltf-binary"}};
    for (auto& t : T) if (e == t.ext) return t.type;
    return "application/octet-stream";
}

bool NetServer::listen(const std::string& host, int port, std::string* err) {
    signal(SIGPIPE, SIG_IGN);
    lfd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd_ < 0) { if (err) *err = "開不了 socket"; return false; }
    int one = 1; setsockopt(lfd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons((u16)port);
    if (host.empty() || host == "0.0.0.0" || host == "*") a.sin_addr.s_addr = htonl(INADDR_ANY);
    else if (host == "localhost") a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    else if (inet_pton(AF_INET, host.c_str(), &a.sin_addr) != 1) { if (err) *err = "位址要寫成數字（例如 127.0.0.1）：" + host; ::close(lfd_); lfd_ = -1; return false; }
    if (bind(lfd_, (sockaddr*)&a, sizeof a) < 0) { if (err) *err = "埠 " + std::to_string(port) + " 綁不上（" + strerror(errno) + "）"; ::close(lfd_); lfd_ = -1; return false; }
    if (::listen(lfd_, 128) < 0) { if (err) *err = "listen 失敗"; ::close(lfd_); lfd_ = -1; return false; }
    fcntl(lfd_, F_SETFL, fcntl(lfd_, F_GETFL, 0) | O_NONBLOCK);
    socklen_t len = sizeof a; getsockname(lfd_, (sockaddr*)&a, &len);
    port_ = ntohs(a.sin_port);
    return true;
}
void NetServer::shutdown() {
    for (auto& c : conns_) if (c.fd >= 0) ::close(c.fd);
    conns_.clear();
    if (lfd_ >= 0) ::close(lfd_);
    lfd_ = -1;
}
NetServer::Conn* NetServer::find(int id) { for (auto& c : conns_) if (c.id == id && !c.dead) return &c; return nullptr; }
size_t NetServer::wsCount() const { size_t n = 0; for (auto& c : conns_) if (c.ws && !c.dead) n++; return n; }
void NetServer::drop(Conn& c) {
    if (c.dead) return;
    c.dead = true;
    if (c.fd >= 0) { ::close(c.fd); c.fd = -1; }
    if (c.ws && onWsClose) onWsClose(c.id);
}
void NetServer::closeConn(int id) { if (Conn* c = find(id)) { c->closing = true; if (c->out.empty()) drop(*c); } }
void NetServer::flush(Conn& c) {
    while (!c.out.empty() && !c.dead) {
        ssize_t n = send(c.fd, c.out.data(), c.out.size(), MSG_NOSIGNAL);
        if (n > 0) c.out.erase(0, (size_t)n);
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        else { drop(c); return; }
    }
    if (c.out.empty() && c.closing) drop(c);
}
bool NetServer::wsSend(int id, const void* data, size_t n, bool text) {
    Conn* c = find(id);
    if (!c || !c->ws || c->closing) return false;
    if (c->out.size() + n > maxOut) { drop(*c); return false; }          // 對方收得太慢：斷線，不讓記憶體一直長
    u8 h[10]; size_t hn = 2;
    h[0] = (u8)(0x80 | (text ? 1 : 2));
    if (n < 126) h[1] = (u8)n;
    else if (n < 65536) { h[1] = 126; h[2] = (u8)(n >> 8); h[3] = (u8)n; hn = 4; }
    else { h[1] = 127; for (int i = 0; i < 8; i++) h[2 + i] = (u8)((u64)n >> (56 - i * 8)); hn = 10; }
    c->out.append((const char*)h, hn);
    c->out.append((const char*)data, n);
    flush(*c);
    return true;
}
void NetServer::handleHttp(Conn& c) {
    for (;;) {
        size_t end = c.in.find("\r\n\r\n");
        if (end == std::string::npos) { if (c.in.size() > 16384) { c.out += "HTTP/1.1 431 Request Header Fields Too Large\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"; c.closing = true; flush(c); } return; }
        HttpRequest rq; rq.conn = c.id; rq.peer = c.peer;
        size_t ls = 0, le = c.in.find("\r\n");
        std::string line = c.in.substr(0, le);
        size_t s1 = line.find(' '), s2 = line.rfind(' ');
        bool bad = s1 == std::string::npos || s2 == s1;
        if (!bad) {
            rq.method = line.substr(0, s1);
            std::string target = line.substr(s1 + 1, s2 - s1 - 1);
            size_t q = target.find('?');
            rq.path = q == std::string::npos ? target : target.substr(0, q);
            rq.query = q == std::string::npos ? "" : target.substr(q + 1);
        }
        ls = le + 2;
        while (ls < end) {
            le = c.in.find("\r\n", ls);
            if (le == std::string::npos || le > end) le = end;
            std::string h = c.in.substr(ls, le - ls);
            size_t colon = h.find(':');
            if (colon != std::string::npos) rq.headers[lower(trim(h.substr(0, colon)))] = trim(h.substr(colon + 1));
            ls = le + 2;
        }
        size_t need = 0;
        std::string cl = rq.header("content-length");
        if (!cl.empty()) need = (size_t)strtoull(cl.c_str(), nullptr, 10);
        if (need > maxBody) { c.out += "HTTP/1.1 413 Payload Too Large\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"; c.closing = true; flush(c); return; }
        if (c.in.size() < end + 4 + need) return;          // 內容還沒到齊
        rq.body = c.in.substr(end + 4, need);
        c.in.erase(0, end + 4 + need);
        if (bad) { c.out += "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"; c.closing = true; flush(c); return; }
        // WebSocket 升級
        if (lower(rq.header("upgrade")) == "websocket" && !rq.header("sec-websocket-key").empty()) {
            if (onWsAccept && onWsAccept(rq)) {
                std::string acc = sha1(rq.header("sec-websocket-key") + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
                c.out += "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + base64((const u8*)acc.data(), acc.size()) + "\r\n\r\n";
                c.ws = true;
                flush(c);
                if (!c.dead && onWsOpen) onWsOpen(c.id, rq);
                if (!c.dead && !c.in.empty()) handleWs(c);
                return;
            }
            c.out += "HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"; c.closing = true; flush(c); return;
        }
        HttpResponse rs;
        if (rq.method != "GET" && rq.method != "HEAD" && rq.method != "POST" && rq.method != "OPTIONS") rs.status = 405;
        else if (onHttp) onHttp(rq, rs);
        else rs.status = 404;
        bool close = lower(rq.header("connection")) == "close";
        std::string head = "HTTP/1.1 " + std::to_string(rs.status) + " " + statusText(rs.status) + "\r\nDate: " + httpDate() + "\r\nServer: mooso\r\nContent-Type: " + rs.type +
                           "\r\nContent-Length: " + std::to_string(rs.body.size()) + "\r\nX-Content-Type-Options: nosniff\r\n";
        for (auto& h : rs.headers) head += h.first + ": " + h.second + "\r\n";
        head += close ? "Connection: close\r\n\r\n" : "Connection: keep-alive\r\n\r\n";
        c.out += head;
        if (rq.method != "HEAD") c.out += rs.body;
        if (close) c.closing = true;
        flush(c);
        if (c.dead || c.closing) return;
    }
}
void NetServer::handleWs(Conn& c) {
    for (;;) {
        if (c.in.size() < 2) return;
        const u8* p = (const u8*)c.in.data();
        bool fin = p[0] & 0x80, masked = p[1] & 0x80;
        int op = p[0] & 15;
        u64 n = p[1] & 127; size_t hn = 2;
        if (n == 126) { if (c.in.size() < 4) return; n = (u64)p[2] << 8 | p[3]; hn = 4; }
        else if (n == 127) { if (c.in.size() < 10) return; n = 0; for (int i = 0; i < 8; i++) n = n << 8 | p[2 + i]; hn = 10; }
        if (!masked || n > maxBody) { drop(c); return; }          // 瀏覽器送來的一定有遮罩
        if (c.in.size() < hn + 4 + n) return;
        u8 mask[4]; memcpy(mask, p + hn, 4);
        std::string payload = c.in.substr(hn + 4, (size_t)n);
        for (size_t i = 0; i < payload.size(); i++) payload[i] = (char)((u8)payload[i] ^ mask[i & 3]);
        c.in.erase(0, hn + 4 + (size_t)n);
        if (op == 8) { u8 r[2] = {0x88, 0}; c.out.append((const char*)r, 2); c.closing = true; flush(c); if (!c.dead) drop(c); return; }
        if (op == 9) { u8 h[2] = {0x8A, (u8)mmin((size_t)125, payload.size())}; c.out.append((const char*)h, 2); c.out.append(payload.data(), h[1]); flush(c); if (c.dead) return; continue; }
        if (op == 10) continue;
        if (op == 1 || op == 2) { c.frag.clear(); c.fragOp = op; }
        if (c.frag.size() + payload.size() > maxBody) { drop(c); return; }
        c.frag += payload;
        if (fin) {
            std::string msg; msg.swap(c.frag);
            if (onWsMessage) onWsMessage(c.id, (const u8*)msg.data(), msg.size(), c.fragOp == 1);
            if (c.dead) return;
        }
    }
}
void NetServer::poll(int timeoutMs) {
    std::vector<pollfd> fds;
    std::vector<size_t> idx;          // fds[k+1] 是 conns_ 的第幾個（這一輪裡 conns_ 只會從後面加，不會刪）
    fds.push_back({lfd_, POLLIN, 0});
    for (size_t i = 0; i < conns_.size(); i++) if (!conns_[i].dead) { fds.push_back({conns_[i].fd, (short)(POLLIN | (conns_[i].out.empty() ? 0 : POLLOUT)), 0}); idx.push_back(i); }
    int r = ::poll(fds.data(), fds.size(), timeoutMs);
    f64 now = nowSec();
    if (r > 0) {
        if (fds[0].revents & POLLIN) for (;;) {
            sockaddr_in a; socklen_t len = sizeof a;
            int fd = accept(lfd_, (sockaddr*)&a, &len);
            if (fd < 0) break;
            size_t live = 0; for (auto& c : conns_) if (!c.dead) live++;
            if (live >= maxConns) { ::close(fd); continue; }
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
            int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            Conn c; c.fd = fd; c.id = nextId_++; c.born = c.active = now;
            char ip[64] = "?"; inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip); c.peer = ip;
            conns_.push_back(std::move(c));
        }
        for (size_t k = 0; k < idx.size(); k++) {
            const pollfd f = fds[k + 1];
            if (!f.revents || conns_[idx[k]].dead) continue;          // 可能在這一輪稍早被別的回呼關掉
            if ((f.revents & (POLLERR | POLLHUP | POLLNVAL)) && !(f.revents & POLLIN)) { drop(conns_[idx[k]]); continue; }
            if (f.revents & POLLOUT) flush(conns_[idx[k]]);
            if (conns_[idx[k]].dead || !(f.revents & POLLIN)) continue;
            Conn& c = conns_[idx[k]];
            char buf[65536];
            for (;;) {
                ssize_t n = recv(c.fd, buf, sizeof buf, 0);
                if (n > 0) { c.in.append(buf, (size_t)n); c.active = now; if (c.in.size() > maxBody + 65536) { drop(c); break; } if ((size_t)n < sizeof buf) break; }
                else if (n == 0) { drop(c); break; }
                else { if (errno != EAGAIN && errno != EWOULDBLOCK) drop(c); break; }
            }
            if (c.dead) continue;
            if (c.ws) handleWs(c); else handleHttp(c);
        }
    }
    // 逾時：HTTP 連線 30 秒沒動靜就關；送不完標頭的 10 秒
    for (auto& c : conns_) if (!c.dead && !c.ws && (now - c.active > 30 || (!c.in.empty() && now - c.born > 10 && c.in.find("\r\n\r\n") == std::string::npos && now - c.active > 10))) drop(c);
    conns_.erase(std::remove_if(conns_.begin(), conns_.end(), [](const Conn& c) { return c.dead; }), conns_.end());
}

}  // namespace mo
