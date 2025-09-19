// RouteHandler.h
#pragma once
#pragma once
#include "net/TcpConnection.h"
#include "net/HttpRequest.h"
#include "net/HttpResponse.h"

using namespace mymuduo;
using namespace mymuduo::net;


class RouteHandler {
public:
    // ´¿Ðéº¯Êý
    virtual bool handle(const mymuduo::net::TcpConnectionPtr& conn,
                        mymuduo::net::HttpRequest& req,
                        mymuduo::net::HttpResponse* resp) = 0;
    virtual ~RouteHandler() = default;
};