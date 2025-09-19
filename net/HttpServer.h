#pragma once

#include "TcpServer.h"
#include "HttpContext.h"
#include "HttpRequest.h"
#include "HttpResponse.h"

#include <functional>

namespace mymuduo {
namespace net {

class HttpServer {
public:
    using HttpCallback = std::function<bool (const TcpConnectionPtr&, HttpRequest&, HttpResponse*)>;
    // 一个http连接由tcp连接和http上下文组成
    HttpServer(EventLoop* loop,
              const InetAddress& listenAddr,
              const std::string& name);

    void setHttpCallback(const HttpCallback& cb) { httpCallback_ = cb; }
    void setConnectionCallback(const ConnectionCallback& cb) { server_.setConnectionCallback(cb); }
    void setThreadNum(int numThreads) { server_.setThreadNum(numThreads); }
    void start() { server_.start(); }

private:
    void onConnection(const TcpConnectionPtr& conn);
    void onMessage(const TcpConnectionPtr& conn,
                  Buffer* buf,
                  Timestamp receiveTime);
    bool onRequest(const TcpConnectionPtr&, HttpRequest&);

    TcpServer server_;
    HttpCallback httpCallback_;
}; // class HttpServer

} // namespace net
} // namespace mymuduo 