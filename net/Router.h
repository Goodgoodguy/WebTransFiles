// Router.h
#pragma once
#include "net/HttpRequest.h"
#include "net/HttpResponse.h"
#include "net/TcpConnection.h"
#include "RouteHandler.h"
#include <regex>
#include <vector>
#include <unordered_map>

using namespace mymuduo;
using namespace mymuduo::net;

class Router {

public:
    void addRoute(const std::string& pattern, HttpRequest::Method method,
                    std::shared_ptr<RouteHandler> handler);

    void Router::addRoute(const std::string& pattern, HttpRequest::Method method, 
                std::shared_ptr<RouteHandler> handler, const std::vector<std::string>& paramNames);
    
    // 有http请求到达时调用;遍历路由表，查找匹配的路由并调用处理函数
    bool route(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp);

    void initRoutes();

private:
    struct Route {
        std::regex regexPattern;              // 正则表达式模式
        std::vector<std::string> params;      // 路径参数名列表
        std::shared_ptr<RouteHandler> handler;          // 处理函数
        HttpRequest::Method method;      // HTTP方法
    };
    // 路由表存储队列
    std::vector<Route> routes_;
};
