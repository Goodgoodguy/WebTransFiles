#include "Router.h"
#include "upload/UploadUtils.h"
#include "base/Logging.h"

// 路由handler
#include "upload/UploadHandler.h"
#include "download/DownloadHandler.h"
// #include "upload/FileUploadHandler.h"

// 连接的url匹配和分发
bool Router::route(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp){
    // 查找匹配的路由
    try {
        // 目标url
        std::string path = req.path();
        HttpRequest::Method method = req.method();
        for (const auto& route : routes_) {
            if (route.method != method) {
                LOG_INFO << "Method mismatch: expected " << route.method << ", got " << req.method();
                continue;
            }
            std::smatch matches;
            // path根据regexPattern匹配得到matches
            // /download/test.pdf，【/download/test.pdf】【test.pdf】，/download/([^/]+)
            if (std::regex_match(path, matches, route.regexPattern)) {
                // 
                // 有参数名的情况：route.params[0]="filename",
                if(!route.params.empty()){
                    std::unordered_map<std::string, std::string> params;
                    // route.params注册的路由
                    for(int i = 0; i < route.params.size(); i++){
                        if(i+1 < matches.size()){
                            params[route.params[i]] = matches[i+1];
                        }
                    }
                    req.setPathParams(params);
                }
                LOG_INFO << "Found matching route: " << path;
                return route.handler->handle(conn, req, resp);
            }
        }
        LOG_WARN << "No matching route found for " << path;
        resp->setStatusCode(HttpResponse::k404NotFound);
        resp->setStatusMessage("Not Found");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(R"({"code":404,"message":"Not Found"})");
        resp->setCloseConnection(true);

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection){
            connection->shutdown();
            return true;
        });

        // 未找到匹配的路由，返回404
        
    }
    catch (const std::exception& e) {
        LOG_ERROR << "Error processing request: " << e.what();
        sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
        return true;
    }
}

// 添加精确匹配的路由
void Router::addRoute(const std::string& path, HttpRequest::Method method, std::shared_ptr<RouteHandler> handler) {
    std::string pattern = "^" + escapeRegex(path) + "$";
    routes_.emplace_back(pattern, std::vector<std::string>(), handler, method);
}

// 添加带参数的路由
void Router::addRoute(const std::string& pattern, HttpRequest::Method method, 
                std::shared_ptr<RouteHandler> handler, const std::vector<std::string>& paramNames) {
    routes_.emplace_back(pattern, paramNames, handler, method);
}

void Router::initRoutes() {
    // 不需要会话验证的路由
    addRoute("/favicon.ico", HttpRequest::kGet,  std::shared_ptr<RouteHandler>());
    addRoute("/register", HttpRequest::kPost, std::shared_ptr<RouteHandler>());
    addRoute("/login", HttpRequest::kPost, std::shared_ptr<RouteHandler>());
    addRoute("/", HttpRequest::kGet, std::shared_ptr<RouteHandler>());
    addRoute("/index.html", HttpRequest::kGet, std::shared_ptr<RouteHandler>());
    addRoute("/register.html", HttpRequest::kGet, std::shared_ptr<RouteHandler>());
    addRoute("/share/([^/]+)", HttpRequest::kGet, std::shared_ptr<RouteHandler>(), {"code"});
    addRoute("/share/download/([^/]+)", HttpRequest::kGet, std::shared_ptr<RouteHandler>(), {"filename"});
    addRoute("/share/info/([^/]+)", HttpRequest::kGet, std::shared_ptr<RouteHandler>(), {"code"});
    
    // 需要会话验证的路由
    addRoute("/upload", HttpRequest::kPost, std::make_shared<UploadHandler>());
    addRoute("/files", HttpRequest::kGet, std::shared_ptr<RouteHandler>());
    // addRoute("/download/([^/]+)", HttpRequest::kHead, &RouteHandler::handleDownload, {"filename"});
    addRoute("/download/([^/]+)", HttpRequest::kHead, std::make_shared<DownloadHandler>(), {"filename"});

    // addRoute("/download/([^/]+)", HttpRequest::kGet, &RouteHandler::handleDownload, {"filename"});
    addRoute("/download/([^/]+)", HttpRequest::kGet, std::make_shared<DownloadHandler>(), {"filename"});
    addRoute("/delete/([^/]+)", HttpRequest::kDelete, std::shared_ptr<RouteHandler>(), {"filename"});
    addRoute("/share", HttpRequest::kPost, std::shared_ptr<RouteHandler>());
    addRoute("/users/search", HttpRequest::kGet, std::shared_ptr<RouteHandler>());
    addRoute("/logout", HttpRequest::kPost, std::shared_ptr<RouteHandler>());
    // 添加上传暂停和恢复接口
    addRoute("/upload/pause", HttpRequest::kPost, std::shared_ptr<RouteHandler>());
    addRoute("/upload/resume", HttpRequest::kPost, std::shared_ptr<RouteHandler>());    
    addRoute("/upload/process", HttpRequest::kPost, std::shared_ptr<RouteHandler>());    
}
