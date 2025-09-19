// HttpServerWrapper.h
#pragma once
#include "net/HttpServer.h"
#include "net/Router.h"
#include "upload/FileUploadContext.h"

using namespace mymuduo;
using namespace mymuduo::net;

class HttpServerWrapper {
public:
    HttpServerWrapper(EventLoop* loop, int port, int threadNum);
    void start();
    void registerRoutes(std::shared_ptr<Router> router);

private:
    std::unique_ptr<HttpServer> server_;
    std::shared_ptr<Router> router_;

    void onConnection(const TcpConnectionPtr& conn);
    bool onRequest(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp);
};
