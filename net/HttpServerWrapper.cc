#include "HttpServerWrapper.h"
HttpServerWrapper::HttpServerWrapper(mymuduo::net::EventLoop* loop, int port, int threadNum){
    server_ = std::make_unique<HttpServer>(loop, InetAddress(port), "HttpServer");
    server_->setThreadNum(threadNum);
    server_->setConnectionCallback(
        [this](const TcpConnectionPtr& conn){
            this->onConnection(conn);
        }
    );
    server_->setHttpCallback(
        [this](const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp){
            return this->onRequest(conn, req, resp);
        }
    );
    // 设置消息回调函数，收到消息时的回调函数？？
    // server_.setMessageCallback([this](const TcpConnectionPtr& conn, Buffer* buf, Timestamp receiveTime){
    //     this->onMessage(conn, buf, receiveTime);
    // });
}
void HttpServerWrapper::start() { server_->start(); }
void HttpServerWrapper::registerRoutes(std::shared_ptr<Router> router) {
    router_ = router;
}


void HttpServerWrapper::onConnection(const TcpConnectionPtr& conn) {
    if (conn->connected()) {
        LOG_INFO << "New connection from " << conn->peerAddress().toIpPort();
        // 为每个新连接创建一个 HttpContext
        conn->setContext(std::make_shared<HttpContext>());  // 传入连接对象/上下文指针
    } else {
        LOG_INFO << "Connection closed from " << conn->peerAddress().toIpPort();
        // 清理上下文
        if (auto context = std::static_pointer_cast<HttpContext>(conn->getContext())) {
            if (auto uploadContext = context->getContext<FileUploadContext>()) {
                LOG_INFO << "Cleaning up upload context for file: " << uploadContext->getFilename();
            }
        }
        conn->setContext(std::shared_ptr<void>());
    }
}

// 返回 true 表示同步处理完成，false 表示异步处理
bool HttpServerWrapper::onRequest(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
    std::string path = req.path();
    LOG_INFO << "Headers " << req.methodString() << " " << path;
    LOG_INFO << "Content-Type: " << req.getHeader("Content-Type");
    LOG_INFO << "Body size: " << req.body().size();
    // std::vector<Router> routes_ = *router_;

    router_->route(conn, req, resp);

}