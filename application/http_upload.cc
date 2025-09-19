#include "net/HttpServer.h"
#include "net/HttpRequest.h"
#include "net/HttpResponse.h"
#include "net/EventLoop.h"
#include "net/HttpContext.h"
#include "base/ThreadPool.h"
#include "base/Logging.h"
#include "DatabaseManager.h"
#include "FileManager.h"
#include "ShareManager.h"
#include "AuthManager.h"
#include <nlohmann/json.hpp>

#include <iostream>
#include <map>
#include <string>
#include <memory>
#include <mutex>
#include <functional>
#include <unordered_map>
#include <fstream>
#include <experimental/filesystem>
#include <regex>
#include <random>
#include <atomic>
#include <vector>
#include <cstdio>
#include <unistd.h>
#include <sstream>
#include <fcntl.h>
#include <sys/sendfile.h>

using namespace mymuduo;
using namespace mymuduo::net;
using json = nlohmann::json;
namespace fs = std::experimental::filesystem;

// 文件上传上下文
class FileUploadContext {
public:
    enum class State {
        kExpectHeaders,    // 等待头部
        kExpectContent,    // 等待文件内容
        kExpectBoundary,   // 等待边界
        kComplete         // 上传完成
    };

    FileUploadContext(const std::string& filename, const std::string& originalFilename)
        : filename_(filename)
        , originalFilename_(originalFilename)
        , totalBytes_(0)
        , state_(State::kExpectHeaders)
        , boundary_("")
        , totalSize_(0)
    {
        // 确保目录存在
        fs::path filePath(filename_);
        fs::path dir = filePath.parent_path();
        if (!dir.empty() && !fs::exists(dir)) {
            fs::create_directories(dir);
        }

        // 打开文件
        file_.open(filename_, std::ios::binary | std::ios::out);
        if (!file_.is_open()) {
            LOG_ERROR << "Failed to open file: " << filename;
            throw std::runtime_error("Failed to open file: " + filename);
        }
        LOG_INFO << "Creating file: " << filename << ", original name: " << originalFilename;
    }

    ~FileUploadContext() {
        if (file_.is_open()) {
            file_.close();
        }
    }
    // fileUpload::
    void writeData(const char* data, size_t len) {
        if (!file_.is_open()) {
            throw std::runtime_error("File is not open: " + filename_);
        }
        
        if (!file_.write(data, len)) {
            throw std::runtime_error("Failed to write to file: " + filename_);
        }
        
        file_.flush();  // 确保数据写入磁盘
        totalBytes_ += len;
        // LOG_INFO << "Wrote " << len << " bytes, total: " << totalBytes_;
    }

    uintmax_t getTotalBytes() const { return totalBytes_; }
    const std::string& getFilename() const { return filename_; }
    const std::string& getOriginalFilename() const { return originalFilename_; }

    void setBoundary(const std::string& boundary) { boundary_ = boundary; }
    State getState() const { return state_; }
    void setState(State state) { state_ = state; }
    const std::string& getBoundary() const { return boundary_; }

    // 获取上传进度（百分比）
    double getUploadProgress() const {
        if (totalSize_ == 0) return 0.0;
        return static_cast<double>(totalBytes_) / static_cast<double>(totalSize_) * 100.0;
    }

    // 设置文件总大小
    void setTotalSize(uintmax_t size) { totalSize_ = size; }

    // 暂停上传
    void pauseUpload() { isPaused_ = true; }

    // 恢复上传
    void resumeUpload() { isPaused_ = false; }

    // 检查是否暂停
    bool isUploadPaused() const { return isPaused_; }

private:
    std::string filename_;        // 保存在服务器上的文件名
    std::string originalFilename_; // 原始文件名
    std::ofstream file_;
    uintmax_t totalBytes_;
    State state_;                 // 当前状态
    std::string boundary_;        // multipart边界
    uintmax_t totalSize_;
    bool isPaused_ = false;       // 上传是否暂停
};

// 文件下载上下文
class FileDownContext {
public:
    FileDownContext(const std::string& filepath, const std::string& originalFilename)
        : filepath_(filepath)
        , originalFilename_(originalFilename)
        , fileSize_(0)
        , currentPosition_(0)
        , isComplete_(false)
    {
        // 获取文件大小
        fileSize_ = fs::file_size(filepath_);
        
        // 打开文件
        file_.open(filepath_, std::ios::binary | std::ios::in);
        if (!file_.is_open()) {
            LOG_ERROR << "Failed to open file: " << filepath_;
            throw std::runtime_error("Failed to open file: " + filepath_);
        }
        LOG_INFO << "Opening file for download: " << filepath_ << ", size: " << fileSize_;
    }

    ~FileDownContext() {
        if (file_.is_open()) {
            file_.close();
        }
    }

    void seekTo(uintmax_t position) {
        if (!file_.is_open()) {
            throw std::runtime_error("File is not open: " + filepath_);
        }
        file_.seekg(position);
        currentPosition_ = position;
        isComplete_ = false;
    }

    bool readNextChunk(std::string& chunk) {
        if (!file_.is_open() || isComplete_) {
            return false;
        }

        const uintmax_t chunkSize = 1024 * 1024; // 1MB
        uintmax_t remainingBytes = fileSize_ - currentPosition_;
        uintmax_t bytesToRead = std::min(chunkSize, remainingBytes);

        if (bytesToRead == 0) {
            isComplete_ = true;
            return false;
        }

        std::vector<char> buffer(bytesToRead);
        file_.read(buffer.data(), bytesToRead);
        chunk.assign(buffer.data(), bytesToRead);
        currentPosition_ += bytesToRead;

        LOG_INFO << "Read chunk of " << bytesToRead << " bytes, current position: " 
                 << currentPosition_ << "/" << fileSize_;
        return true;
    }

    bool readNextChunk() {
        if (!file_.is_open() || isComplete_) {
            return false;
        }
        if(currentPosition_ >= fileSize_) {
            isComplete_ = true;
            return false;
        }
        LOG_INFO << "Current position: " 
                 << currentPosition_ << "/" << fileSize_;
        return true;
    }

    void updateCurrentPosition(ssize_t bytesSend) {
        currentPosition_ += bytesSend;
        isComplete_ = false;
        if (currentPosition_ >= fileSize_) {
            isComplete_ = true;
        }
    }

    bool isComplete() const { return isComplete_; }
    uintmax_t getCurrentPosition() const { return currentPosition_; }
    uintmax_t getFileSize() const { return fileSize_; }
    const std::string& getOriginalFilename() const { return originalFilename_; }
    const std::string& getFilePath() const { return filepath_; }

private:
    std::string filepath_;        // 文件路径
    std::string originalFilename_; // 原始文件名
    std::ifstream file_;          // 文件流
    uintmax_t fileSize_;          // 文件总大小，使用 uintmax_t 替代 size_t
    uintmax_t currentPosition_;   // 当前读取位置，使用 uintmax_t 替代 size_t
    bool isComplete_;             // 是否完成
};

// 主控制器
class HttpUploadHandler {
private:
    ThreadPool threadPool_;              // 线程池
    std::string uploadDir_;             // 上传目录
    std::string mappingFile_;           // 文件名映射文件
    std::atomic<int> activeRequests_;   // 活跃请求计数-->和数据库连接池是否有关
    std::mutex mappingMutex_;           // 保护文件名映射的互斥锁
    std::map<std::string, std::string> filenameMapping_;  // 文件名映射 <服务器文件名, 原始文件名>

    std::shared_ptr<DatabaseManager> dbManager_;
    std::shared_ptr<AuthManager> authManager_;
    std::shared_ptr<FileManager> fileManager_;
    std::shared_ptr<ShareManager> shareManager_;

    // 定义处理函数类型
    using RequestHandler = bool (HttpUploadHandler::*)(const TcpConnectionPtr&, HttpRequest&, HttpResponse*);
    
    // 路由模式结构
    struct RoutePattern {
        std::regex pattern;              // 正则表达式模式
        std::vector<std::string> params; // 路径参数名列表
        RequestHandler handler;          // 处理函数
        HttpRequest::Method method;      // HTTP方法

        RoutePattern(const std::string& pattern_str, 
                    const std::vector<std::string>& param_names,
                    RequestHandler h,
                    HttpRequest::Method m)
            : pattern(pattern_str)
            , params(param_names)
            , handler(h)
            , method(m)
        {}
    };

    // 路由表
    std::vector<RoutePattern> routes_;

public:
    HttpUploadHandler(int numThreads, 
                     const std::string& dbHost = "localhost",
                     const std::string& dbUser = "root",
                     const std::string& dbPassword = "5822112",
                     const std::string& dbName = "file_manager",
                     unsigned int dbPort = 3306)
        : threadPool_("UploadHandler")
        , uploadDir_("uploads")
        , mappingFile_("uploads/filename_mapping.json")
        , activeRequests_(0)
    {
        threadPool_.start(numThreads);
        

        // 初始化数据库连接
        try{
            dbManager_ = std::make_shared<DatabaseManager>(dbHost, dbUser, dbPassword, dbName, dbPort);
        } catch (const std::exception& e) {
            LOG_ERROR << "数据库初始化失败，系统可能无法正常工作";
            throw std::runtime_error("Failed to initialize DatabaseManager: " + std::string(e.what()));
        }
        if(dbManager_->init()){
            LOG_INFO << "数据库连接初始化成功";
        }
        else {
            LOG_ERROR << "数据库连接初始化失败，系统可能无法正常工作";
            throw std::runtime_error("Failed to initialize DatabaseManager");
        }

        // 用户认证管理器初始化
        try{
            authManager_ = std::make_shared<AuthManager>(dbManager_);
            LOG_INFO << "认证管理器初始化成功";
        } catch (const std::exception& e) {
            LOG_ERROR << "认证管理器初始化失败，系统可能无法正常工作";
            throw std::runtime_error("Failed to initialize AuthManager: " + std::string(e.what()));
        }

        // 文件管理器初始化
        fileManager_ = std::make_shared<FileManager>(dbManager_, uploadDir_);
        // 创建上传目录
        if (!fileManager_->createUploadDir()) {
            LOG_ERROR << "目录创建失败";
        }

        // 文件分享管理器初始化
        shareManager_ = std::make_shared<ShareManager>(dbManager_, fileManager_);

        // 加载文件名映射
        loadFilenameMapping();
        
        // 初始化路由表
        initRoutes();
    }

    ~HttpUploadHandler() {
        threadPool_.stop();
        // 保存文件名映射
        saveFilenameMapping();
        dbManager_->close();
    }

    void onConnection(const TcpConnectionPtr& conn) {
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
    bool onRequest(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        std::string path = req.path();
        LOG_INFO << "Headers " << req.methodString() << " " << path;
        LOG_INFO << "Content-Type: " << req.getHeader("Content-Type");
        LOG_INFO << "Body size: " << req.body().size();

        try {
            // 查找匹配的路由
            for (const auto& route : routes_) {
                if (route.method != req.method()) {
                    LOG_INFO << "Method mismatch: expected " << route.method << ", got " << req.method();
                    continue;
                }

                std::smatch matches;
                if (std::regex_match(path, matches, route.pattern)) {
                    LOG_INFO << "Found matching route: " << path;
                    // 提取路径参数
                    std::unordered_map<std::string, std::string> params;
                    for (size_t i = 0; i < route.params.size() && i + 1 < matches.size(); ++i) {
                        params[route.params[i]] = matches[i + 1];
                    }

                    // 将参数存储到请求对象中
                    req.setPathParams(params);

                    // 调用处理函数
                    return (this->*route.handler)(conn, req, resp);
                }
            }

            // 未找到匹配的路由，返回404
            LOG_WARN << "No matching route found for " << path;
            return handleNotFound(conn, resp);
        }
        catch (const std::exception& e) {
            LOG_ERROR << "Error processing request: " << e.what();
            sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

private:
    bool handleIndex(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        
        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("text/html; charset=utf-8");
        
        // 获取请求的路径
        std::string path = req.path();
        std::string filePath;
        
        LOG_INFO << "path = " << path;
        // 编译时获取当前文件目录
        std::string currentDir = __FILE__;  // __FILE__内置宏定义，返回当前文件地址
        std::string::size_type pos = currentDir.find_last_of("/");
        std::string projectRoot = currentDir.substr(0, pos);
        LOG_INFO << "projectRoot = " << projectRoot;
        // 根据请求路径选择不同的HTML文件
        if (path == "/register.html") {
            filePath = projectRoot + "/register.html";
        } else if (path == "/share.html" || path.find("/share/") == 0) {
            filePath = projectRoot + "/share.html";
        } else {
            filePath = projectRoot + "/index.html";
        }
        
        // 从文件中读取 HTML 内容
        std::ifstream file(filePath);
        if (!file.is_open()) {
            LOG_ERROR << "Failed to open " << filePath;
            sendError(resp, "Failed to open " + filePath, HttpResponse::k500InternalServerError, conn);
            return true;
        }
        // string变量html的构造函数(迭代器1：输入流, 迭代器2：默认构造表输入流结束)
        std::string html((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        file.close();
        // 写响应报文
        resp->addHeader("Connection", "close");  // 响应报文头
        resp->setBody(html);  // 响应报文体
        
        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });  // 因为WriteCompleteCallback(const TcpConnectionPtr& connection) 设置写完回调函数，并没有执行：参数列表TcpConnectionPtr& connection
        return true;
    }

    bool handleFileUpload(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 验证会话：判断用户是否登录或会话是否已过期
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId;
        std::string usernameFromSession;

        
        if (!authManager_->validateSession(sessionId, userId, usernameFromSession)) {
            sendError(resp, "未登录或会话已过期", HttpResponse::k401Unauthorized, conn);
            return true;
        }
        
        // 获取 HttpContext：httpContext存储为任意类型，static_pointer_cast指针类型转换
        auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
        if (!httpContext) {
            LOG_ERROR << "HttpContext is null";
            sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
            return true;
        }
        LOG_INFO << "body.size() = " << req.body().size();
        // 尝试获取已存在的上传上下文-->文件暂停上传时存放位置
        std::shared_ptr<FileUploadContext> uploadContext = httpContext->getContext<FileUploadContext>();
        // 新文件上传
        if (!uploadContext) {
            // 解析 multipart/form-data 边界
            std::string contentType = req.getHeader("Content-Type");
            if (contentType.empty()) {
                sendError(resp, "Content-Type header is missing", HttpResponse::k400BadRequest, conn);
                return true;
            }
            
            std::regex boundaryRegex("boundary=(.+)$");
            std::smatch matches;
            if (!std::regex_search(contentType, matches, boundaryRegex)) {  // 在contentType字符串中查找boundaryRegex为边界的字符，存入matches中
                sendError(resp, "Invalid Content-Type", HttpResponse::k400BadRequest, conn);
                return true;
            }
            std::string boundary = "--" + matches[1].str();
            LOG_INFO << "Boundary: " << boundary;

            try {
                // 获取原始文件名
                std::string originalFilename;
                
                // 首先尝试从X-File-Name头部获取文件名
                std::string headerFilename = req.getHeader("X-File-Name");
                if (!headerFilename.empty()) {
                    originalFilename = urlDecode(headerFilename);
                    LOG_INFO << "Got filename from X-File-Name header: " << originalFilename;
                } else {
                    // 从Content-Disposition头中获取文件名
                    std::string body = req.body();
                    if (body.empty()) {
                        sendError(resp, "Request body is empty", HttpResponse::k400BadRequest, conn);
                        return true;
                    }
                    
                    std::regex filenameRegex("Content-Disposition:.*filename=\"([^\"]+)\"");
                    if (std::regex_search(body, matches, filenameRegex) && matches[1].matched) {
                        originalFilename = matches[1].str();
                        LOG_INFO << "Got filename from Content-Disposition: " << originalFilename;
                    } else {
                        originalFilename = "unknown_file";
                        LOG_INFO << "Using default filename: " << originalFilename;
                    }
                }

                // 生成服务器端文件名
                std::string filename = fileManager_->generateServerFilename("upload");
                std::string filepath = uploadDir_ + "/" + filename;
                
                // 创建上传上下文
                uploadContext = std::make_shared<FileUploadContext>(filepath, originalFilename);  // 标识为文件存储地址和文件原始名称
                httpContext->setContext(uploadContext);  // http上下文设置为文件数据上下文

                // 获取文件总大小
                std::string contentLengthHeader = req.getHeader("Content-Length");
                uintmax_t totalSize = 0;
                if (!contentLengthHeader.empty()) {
                    totalSize = std::stoull(contentLengthHeader);
                }
                uploadContext->setTotalSize(totalSize);
                
                // 设置边界
                uploadContext->setBoundary(boundary);  // 文件上传的边界信息记录
                
                // 解析body中的文件内容
                std::string body = req.body();
                size_t pos = body.find("\r\n\r\n");
                if (pos != std::string::npos) {
                    // 跳过头部信息，获取文件内容
                    pos += 4;
                    
                    // 检查是否是结束边界
                    std::string endBoundary = boundary + "--";
                    size_t endPos = body.find(endBoundary);
                    if (endPos != std::string::npos) {
                        LOG_INFO << "Found end boundary";
                        // 先写入边界之前的内容
                        if (endPos > 0) {
                            uploadContext->writeData(body.data() + pos, endPos - pos);
                            LOG_INFO << "Wrote " << endPos - pos << " bytes before end boundary, total: " << uploadContext->getTotalBytes();
                        }
                        // 找到结束边界，上传完成
                        uploadContext->setState(FileUploadContext::State::kComplete);
                    } else {
                        // 直接写入从pos开始的所有内容
                        if (pos < body.size()) {
                            uploadContext->writeData(body.data() + pos, body.size() - pos);
                            LOG_INFO << "Wrote " << body.size() - pos << " bytes, total: " << uploadContext->getTotalBytes();
                        }
                        uploadContext->setState(FileUploadContext::State::kExpectBoundary);
                    }
                }
                
                req.setBody(""); // 清空请求体
                LOG_INFO << "Created upload context for file: " << filepath;
            } catch (const std::exception& e) {
                LOG_ERROR << "Failed to create upload context: " << e.what();
                sendError(resp, "Failed to create file", HttpResponse::k500InternalServerError, conn);
                return true;
            }
        } else {  // 已上传部分的文件
            try {
                // 处理后续的数据块
                std::string body = req.body();
                if (!body.empty()) {
                    LOG_INFO << "uploadContext->getState() = " << static_cast<int>(uploadContext->getState());
                    switch (uploadContext->getState()) {
                        case FileUploadContext::State::kExpectBoundary: {
                            // 检查是否是结束边界 格式为：--boundary--
                            std::string endBoundary = uploadContext->getBoundary() + "--";
                            size_t endPos = body.find(endBoundary);
                            if (endPos != std::string::npos) {
                                // 在这里添加写入边界之前的内容
                                if (endPos > 0) {
                                    uploadContext->writeData(body.data(), endPos);
                                    LOG_INFO << "Wrote " << endPos << " bytes before end boundary, total: " << uploadContext->getTotalBytes();
                                }
                                LOG_INFO << "Found end boundary";
                                // 找到结束边界，上传完成
                                uploadContext->setState(FileUploadContext::State::kComplete);
                                break;
                            }
                            // 检查是否是普通边界 格式为：--boundary
                            size_t boundaryPos = body.find(uploadContext->getBoundary());
                            LOG_INFO << "检查是否是普通边界 boundaryPos:" << boundaryPos;
                            if (boundaryPos != std::string::npos) {
                                // 找到新边界的开始，跳过边界和头部
                                size_t contentStart = body.find("\r\n\r\n", boundaryPos);
                                if (contentStart != std::string::npos) {
                                    contentStart += 4;
                                    // 写入边界之前的内容
                                    if (boundaryPos > 0) {
                                        uploadContext->writeData(body.data(), boundaryPos);
                                        LOG_INFO << "Wrote " << boundaryPos << " bytes, total: " << uploadContext->getTotalBytes();
                                    }
                                    // 更新状态
                                    uploadContext->setState(FileUploadContext::State::kExpectContent);
                                }
                            } else {
                                // 没有找到边界，写入所有内容
                                uploadContext->writeData(body.data(), body.size());
                                
                                LOG_INFO << "Wrote " << body.size() << " bytes, total: " << uploadContext->getTotalBytes();
                            }
                            break;
                        }
                        
                        case FileUploadContext::State::kExpectContent: {
                            // 检查是否包含下一个边界
                            size_t boundaryPos = body.find(uploadContext->getBoundary());
                            if (boundaryPos != std::string::npos) {
                                // 写入边界之前的内容
                                uploadContext->writeData(body.data(), boundaryPos);
                                LOG_INFO << "Wrote " << boundaryPos << " bytes, total: " << uploadContext->getTotalBytes();
                                // 更新状态
                                uploadContext->setState(FileUploadContext::State::kExpectBoundary);
                            } else {
                                // 没有找到边界，写入所有内容
                                uploadContext->writeData(body.data(), body.size());
                                LOG_INFO << "Wrote " << body.size() << " bytes, total: " << uploadContext->getTotalBytes();
                            }
                            break;
                        }
                        
                        case FileUploadContext::State::kComplete:
                            // 上传已完成，忽略后续数据
                            break;
                            
                        default:
                            LOG_INFO << "Unknown state: " << static_cast<int>(uploadContext->getState());
                            break;
                    }
                    
                    // 更新总处理字节数
                    // uploadContext->addProcessedBytes(body.size());
                }
            } catch (const std::exception& e) {
                LOG_ERROR << "Error processing data chunk: " << e.what();
                sendError(resp, "Failed to process data", HttpResponse::k500InternalServerError, conn);
                return true;
            }
        }
        req.setBody(""); // 清空请求体

        // 检查是否完成
        if (uploadContext->getState() == FileUploadContext::State::kComplete || httpContext->gotAll()) {
            // 上传完成，准备响应

            std::string serverFilename = uploadContext->getFilename();
            std::string originalFilename = uploadContext->getOriginalFilename();

            auto result = fileManager_->saveFile(userId, originalFilename, serverFilename);
            
            json response = {
                {"code", 0},
                {"message", "上传成功"},
                {"fileId", result.fileId},
                {"filename", serverFilename},
                {"originalFilename", originalFilename},
                {"size", result.filesize}
            };

            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setStatusMessage("OK");
            resp->setContentType("application/json");
            resp->addHeader("Connection", "close");
            resp->setBody(response.dump());

            // 清理上下文
            httpContext->setContext(nullptr);

            conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                LOG_INFO << "Upload complete, closing connection";
                connection->shutdown();
                return true;
            });

            return true;
        } else {
            LOG_INFO << "Waiting for more data, current state: " 
                     << static_cast<int>(uploadContext->getState());
            return false;
        }
    }

    bool handleListFiles(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 验证会话
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId;
        std::string usernameFromSession;
        
        if (!authManager_->validateSession(sessionId, userId, usernameFromSession)) {
            sendError(resp, "未登录或会话已过期", HttpResponse::k401Unauthorized, conn);
            return true;
        }
        
        // 获取文件列表类型，默认只显示自己的文件
        std::string listType = req.getQuery("type", "my");  // "my", "shared", "all"
        
        std::vector<FileInfo> files;

        if (listType == "my") {
            // 获取自己的文件selec
            files = fileManager_->getUserFiles(userId);
        } else if (listType == "shared") {
            // 获取分享给自己的文件
            files = fileManager_->getShareFiles(userId);
        } else if (listType == "all") {
            files = fileManager_->getAllAccessiblrFiles(userId);
        }
        
        json response;
        response["code"] = 0;
        response["message"] = "Success";
        json filesArray = json::array();
        
        for(const auto& fileInfo : files) {
            json fileJson = {
                {"id", fileInfo.id},
                {"name", fileInfo.filename},
                {"originalName", fileInfo.originalName},
                {"size", fileInfo.filesize},
                {"type", fileInfo.fileType},
                {"createdAt",fileInfo.created_at},
                {"isOwner", fileInfo.isOwner}
            };
            
            // 如果是文件所有者，获取分享信息
            if (fileInfo.isOwner) {
                auto shares = shareManager_->getFileShares(fileInfo.id);
                if(!shares.empty()){
                    const auto& share = shares[0];

                    fileJson["shareInfo"] = {
                        {"type", ShareManager::shareTypeToString(share.sharedType)},
                        {"shareCode", share.shareCode}
                    };


                    if (share.sharedType == ShareType::PROTECTED) {
                        fileJson["shareInfo"]["extractCode"] = share.extractCode;
                    }

                    if (share.sharedType == ShareType::USER) {
                        fileJson["shareInfo"]["sharedWithId"] = share.sharedWithId;
                    }
                    
                    if (share.expireTime.empty()) {
                        fileJson["shareInfo"]["expireTime"] = share.expireTime;
                    }
                }
            }            
            filesArray.push_back(fileJson);
        }

        response["files"] = filesArray;

        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        // 设置写完成回调以关闭连接
        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            LOG_INFO << "List files complete, closing connection";
            connection->shutdown();
            return true;
        });

        return true;
    }

    //  文件流分块下载
    bool handleDownload(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        std::string filename = req.getPathParam("filename");
        if (filename.empty()) {
            sendError(resp, "Missing filename", HttpResponse::k400BadRequest, conn);
            return true;
        }
        
        // 检查用户是否已登录
        std::string sessionId = req.getHeader("X-Session-ID");
        // 如果请求头中没有sessionId，尝试从URL查询参数中获取
        if (sessionId.empty()) {
            sessionId = req.getQuery("X-Session-ID", "");
            LOG_INFO << "从URL查询参数获取sessionId: " << sessionId;
        }
        
        int userId = 0;
        std::string usernameFromSession;
        bool isAuthenticated = authManager_->validateSession(sessionId, userId, usernameFromSession);
        
        // 获取分享码(如果有)
        std::string shareCode = req.getQuery("code", "");
        std::string extractCode = req.getQuery("extract_code", "");
        LOG_INFO << "shareCode = " << shareCode << ", extractCode = " << extractCode;
        
        // 查询文件信息和权限
        std::string query;
        if (!shareCode.empty()) {
            // 通过分享链接访问
            query = "SELECT f.id, f.filename, f.original_filename, f.user_id, "
                    "fs.share_type, fs.shared_with_id, fs.extract_code "
                    "FROM files f "
                    "JOIN file_shares fs ON f.id = fs.file_id "
                    "WHERE f.filename = '" + dbManager_->escapeString(filename) + "' "
                    "AND fs.share_code = '" + dbManager_->escapeString(shareCode) + "' "
                    "AND (fs.expire_time IS NULL OR fs.expire_time > NOW())";
        } else {
            // 直接访问(需要登录)
            if (!isAuthenticated) {
                sendError(resp, "请先登录", HttpResponse::k401Unauthorized, conn);
                return true;
            }
            query = "SELECT f.id, f.filename, f.original_filename, f.user_id, "
                    "NULL as share_type, NULL as shared_with_id, NULL as extract_code "
                    "FROM files f WHERE f.filename = '" + dbManager_->escapeString(filename) + "'";
        }
        
        LOG_INFO << "查询文件信息: " << query;
        MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
        
        if (!result || mysql_num_rows(result) == 0) {
            if (result) mysql_free_result(result);
            sendError(resp, "File not found", HttpResponse::k404NotFound, conn);
            return true;
        }
        
        MYSQL_ROW row = mysql_fetch_row(result);
        int fileId = row[0] ? std::stoi(row[0]) : 0;
        std::string serverFilename = row[1] ? row[1] : "";
        std::string originalFilename = row[2] ? row[2] : "";
        int fileOwnerId = row[3] ? std::stoi(row[3]) : 0;
        std::string shareType = row[4] ? row[4] : "";
        int sharedWithId = row[5] ? std::stoi(row[5]) : 0;
        std::string dbExtractCode = row[6] ? row[6] : "";
        mysql_free_result(result);
        
        // 文件访问权限检查
        bool hasPermission = false;
        
        if (isAuthenticated && userId == fileOwnerId) {
            // 文件所有者始终有权限
            hasPermission = true;
        } else if (!shareCode.empty()) {
            // 2. 通过分享链接访问
            if (shareType == "public") {
                // 完全公开
                LOG_INFO << "文件是完全公开的";
                hasPermission = true;
            } else if (shareType == "protected") {
                // 需要提取码
                LOG_INFO << "检查提取码: " << extractCode << " vs " << dbExtractCode;
                if (!extractCode.empty() && extractCode == dbExtractCode) {
                    hasPermission = true;
                }
            } else if (shareType == "user") {
                // 指定用户分享
                LOG_INFO << "检查用户权限: " << userId << " vs " << sharedWithId;
                if (isAuthenticated && userId == sharedWithId) {
                    hasPermission = true;
                }
            }
        } else if (isAuthenticated) {
            // 3. 直接访问(需要是所有者)
            hasPermission = (userId == fileOwnerId);
        }
        
        if (!hasPermission) {
            if (shareType == "protected" && (extractCode.empty() || extractCode != dbExtractCode)) {
                LOG_ERROR << "提取码错误或未提供";
                sendError(resp, "需要正确的提取码", HttpResponse::k403Forbidden, conn);
            } else {
                LOG_ERROR << "权限检查失败 - 用户ID: " << userId << ", 文件ID: " << fileId;
                sendError(resp, "您没有权限访问此文件", HttpResponse::k403Forbidden, conn);
            }
            return true;
        }
        
        LOG_INFO << "权限检查通过，准备下载文件";
        std::string filepath = uploadDir_ + "/" + serverFilename;
        
        try {
            if (!fs::exists(filepath) || !fs::is_regular_file(filepath)) {
                sendError(resp, "File not found", HttpResponse::k404NotFound, conn);
                return true;
            }
            
            // 获取文件大小
            uintmax_t fileSize = fs::file_size(filepath);
            
            // 如果是 HEAD 请求，只返回文件信息
            if (req.method() == HttpRequest::kHead) {
                resp->setStatusCode(HttpResponse::k200Ok);
                resp->setStatusMessage("OK");
                resp->setContentType("application/octet-stream");
                resp->addHeader("Content-Length", std::to_string(fileSize));
                resp->addHeader("Accept-Ranges", "bytes");
                resp->addHeader("Connection", "close");
                conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                    connection->shutdown();
                    return true;
                });
                return true;
            }
            
            // 解析Range头部
            std::string rangeHeader = req.getHeader("Range");
            uintmax_t startPos = 0;
            uintmax_t endPos = fileSize - 1;
            bool isRangeRequest = false;
            
            if (!rangeHeader.empty()) {
                // 解析Range头部，格式为 "bytes=start-end"
                std::regex rangeRegex("bytes=(\\d+)-(\\d*)");
                std::smatch matches;
                if (std::regex_search(rangeHeader, matches, rangeRegex)) {
                    startPos = std::stoull(matches[1]);
                    if (!matches[2].str().empty()) {
                        endPos = std::stoull(matches[2]);
                    }
                    isRangeRequest = true;
                    
                    // 验证范围
                    if (startPos >= fileSize) {
                        sendError(resp, "Range Not Satisfiable", HttpResponse::k416RangeNotSatisfiable, conn);
                        return true;
                    }
                    
                    // 如果endPos未指定或超出文件大小，则使用文件大小-1
                    if (endPos >= fileSize) {
                        endPos = fileSize - 1;
                    }
                }
            }
            //打印 startPos ， endPos
            LOG_INFO << "startPos: " << startPos << ", endPos: " << endPos;
            
            // 获取 HttpContext
            auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
            if (!httpContext) {
                LOG_ERROR << "HttpContext is null";
                sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
                return true;
            }
            
            // 尝试获取已存在的下载上下文
            std::shared_ptr<FileDownContext> downContext = httpContext->getContext<FileDownContext>();
            
            if (!downContext) {
                // 创建新的下载上下文
                downContext = std::make_shared<FileDownContext>(filepath, originalFilename);
                httpContext->setContext(downContext);
                
                // 设置初始响应头
                if (isRangeRequest) {
                    resp->setStatusCode(HttpResponse::k206PartialContent);
                    resp->setStatusMessage("Partial Content");
                    resp->addHeader("Content-Range", 
                                  "bytes " + std::to_string(startPos) + "-" + 
                                  std::to_string(endPos) + "/" + 
                                  std::to_string(fileSize));
                } else {
                    resp->setStatusCode(HttpResponse::k200Ok);
                    resp->setStatusMessage("OK");
                }
                
                resp->setContentType("application/octet-stream");
                resp->addHeader("Content-Disposition", 
                              "attachment; filename=\"" + originalFilename + "\"");
                resp->addHeader("Accept-Ranges", "bytes");
                resp->addHeader("Connection", "keep-alive");
                
                // 设置文件指针到起始位置
                downContext->seekTo(startPos);
            }
            
            // 设置写完成回调，继续发送下一个数据块
            conn->setWriteCompleteCallback([this, downContext](const TcpConnectionPtr& connection) {
                // 读取下一个数据块
                std::string chunk;
                if (downContext->readNextChunk(chunk)) {
                    // 直接发送数据块
                    connection->send(chunk);
                    return true;
                } else {
                    // 下载完成，关闭连接
                    LOG_INFO << "Download complete, closing connection";
                    connection->shutdown();
                    return true;
                }
            });
            
            return true;
        }
        catch (const std::exception& e) {
            LOG_ERROR << "Error during file download: " << e.what();
            sendError(resp, "Download failed", HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

    // 直接在内核态传输
    bool handleDownloadSendfile(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        std::string filename = req.getPathParam("filename");
        if (filename.empty()) {
            sendError(resp, "Missing filename", HttpResponse::k400BadRequest, conn);
            return true;
        }
        
        // 检查用户是否已登录
        std::string sessionId = req.getHeader("X-Session-ID");
        // 如果请求头中没有sessionId，尝试从URL查询参数中获取
        if (sessionId.empty()) {
            sessionId = req.getQuery("X-Session-ID", "");
            LOG_INFO << "从URL查询参数获取sessionId: " << sessionId;
        }
        
        int userId = 0;
        std::string usernameFromSession;
        bool isAuthenticated = authManager_->validateSession(sessionId, userId, usernameFromSession);
        
        // 获取分享码(如果有)
        std::string shareCode = req.getQuery("code", "");
        std::string extractCode = req.getQuery("extract_code", "");
        LOG_INFO << "shareCode = " << shareCode << ", extractCode = " << extractCode;
        
        // 查询文件信息和权限
        std::string query;
        if (!shareCode.empty()) {
            // 通过分享链接访问
            query = "SELECT f.id, f.filename, f.original_filename, f.user_id, "
                    "fs.share_type, fs.shared_with_id, fs.extract_code "
                    "FROM files f "
                    "JOIN file_shares fs ON f.id = fs.file_id "
                    "WHERE f.filename = '" + dbManager_->escapeString(filename) + "' "
                    "AND fs.share_code = '" + dbManager_->escapeString(shareCode) + "' "
                    "AND (fs.expire_time IS NULL OR fs.expire_time > NOW())";
        } else {
            // 直接访问(需要登录)
            if (!isAuthenticated) {
                sendError(resp, "请先登录", HttpResponse::k401Unauthorized, conn);
                return true;
            }
            query = "SELECT f.id, f.filename, f.original_filename, f.user_id, "
                    "NULL as share_type, NULL as shared_with_id, NULL as extract_code "
                    "FROM files f WHERE f.filename = '" + dbManager_->escapeString(filename) + "'";
        }
        
        LOG_INFO << "查询文件信息: " << query;
        MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
        
        if (!result || mysql_num_rows(result) == 0) {
            if (result) mysql_free_result(result);
            sendError(resp, "File not found", HttpResponse::k404NotFound, conn);
            return true;
        }
        
        MYSQL_ROW row = mysql_fetch_row(result);
        int fileId = std::stoi(row[0]);
        std::string serverFilename = row[1];
        std::string originalFilename = row[2];
        int fileOwnerId = std::stoi(row[3]);
        std::string shareType = row[4] ? row[4] : "";
        int sharedWithId = row[5] ? std::stoi(row[5]) : 0;
        std::string dbExtractCode = row[6] ? row[6] : "";
        mysql_free_result(result);
        
        // 检查访问权限
        bool hasPermission = false;
        
        if (isAuthenticated && userId == fileOwnerId) {
            // 文件所有者始终有权限
            hasPermission = true;
        } else if (!shareCode.empty()) {
            // 2. 通过分享链接访问
            if (shareType == "public") {
                // 完全公开
                LOG_INFO << "文件是完全公开的";
                hasPermission = true;
            } else if (shareType == "protected") {
                // 需要提取码
                LOG_INFO << "检查提取码: " << extractCode << " vs " << dbExtractCode;
                if (!extractCode.empty() && extractCode == dbExtractCode) {
                    hasPermission = true;
                }
            } else if (shareType == "user") {
                // 指定用户分享
                LOG_INFO << "检查用户权限: " << userId << " vs " << sharedWithId;
                if (isAuthenticated && userId == sharedWithId) {
                    hasPermission = true;
                }
            }
        } else if (isAuthenticated) {
            // 3. 直接访问(需要是所有者)
            hasPermission = (userId == fileOwnerId);
        }
        
        if (!hasPermission) {
            if (shareType == "protected" && (extractCode.empty() || extractCode != dbExtractCode)) {
                LOG_ERROR << "提取码错误或未提供";
                sendError(resp, "需要正确的提取码", HttpResponse::k403Forbidden, conn);
            } else {
                LOG_ERROR << "权限检查失败 - 用户ID: " << userId << ", 文件ID: " << fileId;
                sendError(resp, "您没有权限访问此文件", HttpResponse::k403Forbidden, conn);
            }
            return true;
        }
        
        LOG_INFO << "权限检查通过，准备下载文件";
        std::string filepath = uploadDir_ + "/" + serverFilename;
        
        try {
            if (!fs::exists(filepath) || !fs::is_regular_file(filepath)) {
                sendError(resp, "File not found", HttpResponse::k404NotFound, conn);
                return true;
            }
            
            // 获取文件大小
            uintmax_t fileSize = fs::file_size(filepath);
            
            // 如果是 HEAD 请求，只返回文件信息
            if (req.method() == HttpRequest::kHead) {
                resp->setStatusCode(HttpResponse::k200Ok);
                resp->setStatusMessage("OK");
                resp->setContentType("application/octet-stream");
                resp->addHeader("Content-Length", std::to_string(fileSize));
                resp->addHeader("Accept-Ranges", "bytes");
                resp->addHeader("Connection", "close");
                conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                    connection->shutdown();
                    return true;
                });
                return true;
            }
            
            // 解析Range头部
            std::string rangeHeader = req.getHeader("Range");
            uintmax_t startPos = 0;
            uintmax_t endPos = fileSize - 1;
            bool isRangeRequest = false;
            
            if (!rangeHeader.empty()) {
                // 解析Range头部，格式为 "bytes=start-end"
                std::regex rangeRegex("bytes=(\\d+)-(\\d*)");
                std::smatch matches;
                if (std::regex_search(rangeHeader, matches, rangeRegex)) {
                    startPos = std::stoull(matches[1]);
                    if (!matches[2].str().empty()) {
                        endPos = std::stoull(matches[2]);
                    }
                    isRangeRequest = true;
                    
                    // 验证范围
                    if (startPos >= fileSize) {
                        sendError(resp, "Range Not Satisfiable", HttpResponse::k416RangeNotSatisfiable, conn);
                        return true;
                    }
                    
                    // 如果endPos未指定或超出文件大小，则使用文件大小-1
                    if (endPos >= fileSize) {
                        endPos = fileSize - 1;
                    }
                }
            }
            //打印 startPos ， endPos
            LOG_INFO << "startPos: " << startPos << ", endPos: " << endPos;
            
            // 获取 HttpContext
            auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
            if (!httpContext) {
                LOG_ERROR << "HttpContext is null";
                sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
                return true;
            }
            
            // 尝试获取已存在的下载上下文
            std::shared_ptr<FileDownContext> downContext = httpContext->getContext<FileDownContext>();
            
            if (!downContext) {
                // 创建新的下载上下文
                downContext = std::make_shared<FileDownContext>(filepath, originalFilename);
                httpContext->setContext(downContext);
                
                // 设置初始响应头
                if (isRangeRequest) {
                    resp->setStatusCode(HttpResponse::k206PartialContent);
                    resp->setStatusMessage("Partial Content");
                    resp->addHeader("Content-Range", 
                                  "bytes " + std::to_string(startPos) + "-" + 
                                  std::to_string(endPos) + "/" + 
                                  std::to_string(fileSize));
                } else {
                    resp->setStatusCode(HttpResponse::k200Ok);
                    resp->setStatusMessage("OK");
                }
                
                resp->setContentType("application/octet-stream");
                resp->addHeader("Content-Disposition", 
                              "attachment; filename=\"" + originalFilename + "\"");
                resp->addHeader("Accept-Ranges", "bytes");
                resp->addHeader("Connection", "keep-alive");
            }
            
            // 设置写完成回调
            conn->setWriteCompleteCallback([this, downContext](const TcpConnectionPtr& connection) {
                // 打开文件，智能指针管理文件描述符
                std::string filepath = downContext->getFilePath();
                std::unique_ptr<int, std::function<void(int*)>> file_fd(
                    new int(open(filepath.c_str(), O_RDONLY)),
                    [](int* fd) { close(*fd); delete fd; }
                );
                if (downContext->readNextChunk()) {  // 检索块位置
                    // 直接发送数据块
                    ssize_t sent = connection->sendFileLoop(downContext->getFilePath(), downContext->getCurrentPosition(), downContext->getFileSize());
                    downContext->updateCurrentPosition(sent);
                    return true;
                } else {
                    // 下载完成，关闭连接
                    LOG_INFO << "Download complete, closing connection";
                    connection->shutdown();
                    return true;
                }
            });
            
            return true;
        }
        catch (const std::exception& e) {
            LOG_ERROR << "Error during file download: " << e.what();
            sendError(resp, "Download failed", HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

    bool handleDelete(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 验证会话
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId;
        std::string usernameFromSession;
        
        if (!authManager_->validateSession(sessionId, userId, usernameFromSession)) {
            sendError(resp, "未登录或会话已过期", HttpResponse::k401Unauthorized, conn);
            return true;
        }

        // 从路径参数中获取文件名
        std::string filename = req.getPathParam("filename");
        if (filename.empty()) {
            sendError(resp, "Missing filename", HttpResponse::k400BadRequest, conn);
            LOG_WARN << "Missing filename";
            return true;
        }
        
        // 构建完整的文件路径
        std::string filepath = uploadDir_ + "/" + filename;
        LOG_INFO << "filepath = " << filepath;

        // 检查文件所有权
        std::string query = "SELECT id FROM files WHERE filename = '" + dbManager_->escapeString(filename) + 
                          "' AND user_id = " + std::to_string(userId);
        MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
        
        if (!result || mysql_num_rows(result) == 0) {
            if (result) mysql_free_result(result);
            sendError(resp, "文件不存在或您没有权限删除此文件", HttpResponse::k403Forbidden, conn);
            return true;
        }
        
        MYSQL_ROW row = mysql_fetch_row(result);
        int fileId = std::stoi(row[0]);
        mysql_free_result(result);
        
        // 删除文件分享记录
        std::string deleteSharesQuery = "DELETE FROM file_shares WHERE file_id = " + std::to_string(fileId);
        if (!dbManager_->executeQuery(deleteSharesQuery)) {
            LOG_ERROR << "删除文件分享记录失败";
        }
        
        // 删除文件记录
        std::string deleteFileQuery = "DELETE FROM files WHERE id = " + std::to_string(fileId);
        if (!dbManager_->executeQuery(deleteFileQuery)) {
            LOG_ERROR << "删除文件记录失败";
            sendError(resp, "删除文件记录失败", HttpResponse::k500InternalServerError, conn);
            return true;
        }
        
        // 检查文件是否存在
        if (access(filepath.c_str(), F_OK) != 0) {
            LOG_WARN << filepath << " not found";
        } else {
            // 删除文件
            if (unlink(filepath.c_str()) != 0) {
                LOG_WARN << "Failed to delete file: " << filepath << ", error: " << strerror(errno);
            }
            LOG_INFO << "delete file success";
        }
        
        // 删除文件名映射记录
        {
            std::lock_guard<std::mutex> lock(mappingMutex_);
            loadFilenameMappingInternal();  // 确保使用最新的映射
            filenameMapping_.erase(filename);
            saveFilenameMappingInternal();
        }

        // 删除成功，返回成功响应
        json response = {
            {"code", 0},
            {"message", "success"}
        };
        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });
        return true;
    }

    bool handleNotFound(const TcpConnectionPtr& conn, HttpResponse* resp) {
        json response = {
            {"code", 404},
            {"message", "Not Found"}
        };
        resp->setStatusCode(HttpResponse::k404NotFound);
        resp->setStatusMessage("Not Found");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([conn](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });
        return true;
    }

    static void sendError(HttpResponse* resp, const std::string& message, 
                  HttpResponse::HttpStatusCode code, const TcpConnectionPtr& conn) {
        json response = {
            {"code", static_cast<int>(code)},
            {"message", message}
        };
        resp->setStatusCode(code);
        resp->setStatusMessage(message);
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        if (conn) {
            conn->setWriteCompleteCallback([conn](const TcpConnectionPtr& connection) {
                connection->shutdown();
                return true;
            });
        }
    }
    // URL解码函数：某些特殊字符会被编码为%后跟两位十六进制数的形式，比如空格会被编码为+或者%20。还原为原始字符
    std::string urlDecode(const std::string& encoded) {
        std::string result;
        char ch;
        size_t i;
        int ii;
        size_t len = encoded.length();

        for (i = 0; i < len; i++) {
            if (encoded[i] != '%') {
                if (encoded[i] == '+')
                    result += ' ';
                else
                    result += encoded[i];
            } else {
                sscanf(encoded.substr(i + 1, 2).c_str(), "%x", &ii);
                ch = static_cast<char>(ii);
                result += ch;
                i = i + 2;
            }
        }
        return result;
    }

    // 加载文件名映射
    void loadFilenameMapping() {
        std::lock_guard<std::mutex> lock(mappingMutex_);
        loadFilenameMappingInternal();
    }

    // 保存文件名映射
    void saveFilenameMapping() {
        std::lock_guard<std::mutex> lock(mappingMutex_);
        saveFilenameMappingInternal();
    }

    // 内部函数，不加锁，调用方需要确保已经获得锁
    void loadFilenameMappingInternal() {
        try {
            if (fs::exists(mappingFile_)) {
                std::ifstream file(mappingFile_);
                filenameMapping_ = json::parse(file).get<std::map<std::string, std::string>>();
            }
        } catch (const std::exception& e) {
            LOG_ERROR << "Failed to load filename mapping: " << e.what();
        }
    }

    // 内部函数，不加锁，调用方需要确保已经获得锁
    void saveFilenameMappingInternal() {
        try {
            std::ofstream file(mappingFile_);
            file << json(filenameMapping_).dump(2);
        } catch (const std::exception& e) {
            LOG_ERROR << "Failed to save filename mapping: " << e.what();
        }
    }

    // 外部接口，带锁保护
    void addFilenameMapping(const std::string& serverFilename, const std::string& originalFilename) {
        std::lock_guard<std::mutex> lock(mappingMutex_);
        loadFilenameMappingInternal();  // 先加载最新的映射
        filenameMapping_[serverFilename] = originalFilename;
        saveFilenameMappingInternal();
    }

    // 外部接口，带锁保护
    std::string getOriginalFilename(const std::string& serverFilename) {
        std::lock_guard<std::mutex> lock(mappingMutex_);
        loadFilenameMappingInternal();  // 确保使用最新的映射
        auto it = filenameMapping_.find(serverFilename);
        return it != filenameMapping_.end() ? it->second : serverFilename;
    }

    // 外部接口，带锁保护
    std::map<std::string, std::string> getAllFileMappings() {
        std::lock_guard<std::mutex> lock(mappingMutex_);
        loadFilenameMappingInternal();
        return filenameMapping_;
    }

    // 用户注册
    bool handleRegister(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        LOG_INFO << "Handling register request";
        LOG_INFO << "Request body: " << req.body();
        
        try {
            json requestData = json::parse(req.body());
            std::string username = requestData["username"];
            std::string password = requestData["password"];
            std::string email = requestData.value("email", "");

            AuthManager::RegisterResult registerresult = authManager_->registerUser(username, password, email);            

            json response;
            if(registerresult.success){
                response = {
                    {"code", 0},
                    {"message", "注册成功"},
                    {"userId", registerresult.userId}
                };
            }
            else {
                response = {
                    {"code", 1},
                    {"message", "注册失败: " + registerresult.message}
                };
            }

            resp->setStatusCode(registerresult.success ? HttpResponse::k200Ok : HttpResponse::k400BadRequest);
            resp->setStatusMessage(registerresult.success ? "OK" : "Bad Request");
            resp->setContentType("application/json");
            resp->addHeader("Connection", "close");
            resp->setBody(response.dump());

            conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                connection->shutdown();
                return true;
            });

            return true;
        }
        catch (const std::exception& e) {
            LOG_ERROR << "用户注册错误: " << e.what();
            sendError(resp, "注册失败: " + std::string(e.what()), HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

    // 用户登录
    bool handleLogin(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        
        try {
            json requestData = json::parse(req.body());
            std::string username = requestData["username"];
            std::string password = requestData["password"];

            AuthManager::LoginResult loginuser = authManager_->loginUser(username, password);

            json response;
            if(loginuser.success){
                response = {
                    {"code", 0},
                    {"message", "登录成功"},
                    // {"X-Session-ID", loginuser.sessionId},
                    {"sessionId", loginuser.sessionId},
                    {"userId", loginuser.userInfo.id},
                    {"username", loginuser.userInfo.username}
                };
            }
            else {
                response = {
                    {"code", 1},
                    {"message", "登录失败: " + loginuser.message}
                };
            }

            resp->setStatusCode(loginuser.success ? HttpResponse::k200Ok : HttpResponse::k400BadRequest);
            resp->setStatusMessage(loginuser.success ? "OK" : "Bad Request");
            resp->setContentType("application/json");
            resp->addHeader("Connection", "close");
            resp->setBody(response.dump());

            conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                connection->shutdown();
                return true;
            });

            return true;
        }
        catch (const std::exception& e) {
            LOG_ERROR << "用户登录错误: " << e.what();
            sendError(resp, "登录失败: " + std::string(e.what()), HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

    // 登出处理
    bool handleLogout(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 获取sessionId
        std::string sessionId = req.getHeader("X-Session-ID");
        authManager_->endSession(sessionId);

        json response = {
            {"code", 0},
            {"message", "Logout successful"}
        };

        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });
        return true;
    }

    // 搜索用户
    bool handleSearchUsers(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 验证会话
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId;
        std::string username;
        
        if (!authManager_->validateSession(sessionId, userId, username)) {
            sendError(resp, "未登录或会话已过期", HttpResponse::k401Unauthorized, conn);
            LOG_WARN << "validateSession failed";
            return true;
        }
        
        // 从查询参数获取关键词
        std::string query = req.query();
        LOG_INFO << "query = " << query;
        std::string keyword;

        // 如果查询字符串以 ? 开头，去掉它
        if (!query.empty() && query[0] == '?') {
            query = query.substr(1);
        }
        
        if (query.find("keyword=") == 0) {
            keyword = urlDecode(query.substr(8));
        } else {
            sendError(resp, "搜索关键词不能为空", HttpResponse::k400BadRequest, conn);
            LOG_WARN << "keyword is empty";
            return true;
        }
        
        if (keyword.empty()) {
            sendError(resp, "搜索关键词不能为空", HttpResponse::k400BadRequest, conn);
            LOG_WARN << "keyword is empty";
            return true;
        }
        
        std::string sqlQuery = "SELECT id, username, email FROM users WHERE username LIKE '%" + 
                            dbManager_->escapeString(keyword) + "%' AND id != " + std::to_string(userId) + 
                            " LIMIT 10";
        LOG_INFO << "sqlQuery = " << sqlQuery;
        MYSQL_RES* result = dbManager_->executeQueryWithResult(sqlQuery);
        
        json response;
        response["code"] = 0;
        response["message"] = "Success";
        json users = json::array();
        
        if (result) {
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(result))) {
                int id = std::stoi(row[0]);
                std::string usernameFromDb = row[1] ? row[1] : "";
                std::string email = row[2] ? row[2] : "";
                
                users.push_back({
                    {"id", id},
                    {"username", usernameFromDb},
                    {"email", email}
                });
            }
            
            mysql_free_result(result);
        }
        
        response["users"] = users;
        
        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());
        LOG_INFO << "response = " << response.dump();
        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });
        
        return true;
    }

    // 文件上传进度处理
    bool handleUploadProcess(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 获取 HttpContext：httpContext存储为任意类型，static_pointer_cast指针类型转换
        auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
        if (!httpContext) {
            LOG_ERROR << "HttpContext is null";
            sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
            return true;
        }
        
        // 尝试获取已存在的上传上下文
        std::shared_ptr<FileUploadContext> uploadContext = httpContext->getContext<FileUploadContext>();
        if (!uploadContext) {
            sendError(resp, "No active upload found", HttpResponse::k404NotFound, conn);
            return true;
        }

        // 获取上传进度
        double progress = uploadContext->getUploadProgress();

        json response = {
            {"code", 0},
            {"message", "success"},
            {"progress", progress}
        };

        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });

        return true;
    }

    bool handleUploadPause(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 获取 HttpContext
        auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
        if (!httpContext) {
            LOG_ERROR << "HttpContext is null";
            sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
            return true;
        }

        // 尝试获取已存在的上传上下文
        std::shared_ptr<FileUploadContext> uploadContext = httpContext->getContext<FileUploadContext>();
        if (!uploadContext) {
            sendError(resp, "No active upload found", HttpResponse::k404NotFound, conn);
            return true;
        }

        // 暂停上传
        uploadContext->pauseUpload();

        json response = {
            {"code", 0},
            {"message", "Upload paused successfully"}
        };

        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });

        return true;
    }

    bool handleUploadResume(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 获取 HttpContext
        auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
        if (!httpContext) {
            LOG_ERROR << "HttpContext is null";
            sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
            return true;
        }
        // 尝试获取已存在的上传上下文
        std::shared_ptr<FileUploadContext> uploadContext = httpContext->getContext<FileUploadContext>();
        if (!uploadContext) {
            sendError(resp, "No active upload found", HttpResponse::k404NotFound, conn);
            return true;
        }

        // 恢复上传
        uploadContext->resumeUpload();

        json response = {
            {"code", 0},
            {"message", "Upload resumed successfully"}
        };

        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });

        return true;
    }

    // path--方法--handler_func一一对应设置   
    void initRoutes() {
        // 不需要会话验证的路由
        // 传入函数-->改为传入
        addRoute("/favicon.ico", HttpRequest::kGet, &HttpUploadHandler::handleFavicon);
        addRoute("/register", HttpRequest::kPost, &HttpUploadHandler::handleRegister);
        addRoute("/login", HttpRequest::kPost, &HttpUploadHandler::handleLogin);
        addRoute("/", HttpRequest::kGet, &HttpUploadHandler::handleIndex);
        addRoute("/index.html", HttpRequest::kGet, &HttpUploadHandler::handleIndex);
        addRoute("/register.html", HttpRequest::kGet, &HttpUploadHandler::handleIndex);
        addRoute("/share/([^/]+)", HttpRequest::kGet, &HttpUploadHandler::handleShareAccess, {"code"});
        addRoute("/share/download/([^/]+)", HttpRequest::kGet, &HttpUploadHandler::handleShareDownload, {"filename"});
        addRoute("/share/info/([^/]+)", HttpRequest::kGet, &HttpUploadHandler::handleShareInfo, {"code"});
        
        // 需要会话验证的路由
        addRoute("/upload", HttpRequest::kPost, &HttpUploadHandler::handleFileUpload);
        addRoute("/files", HttpRequest::kGet, &HttpUploadHandler::handleListFiles);
        addRoute("/download/([^/]+)", HttpRequest::kHead, &HttpUploadHandler::handleDownloadSendfile, {"filename"});

        addRoute("/download/([^/]+)", HttpRequest::kGet, &HttpUploadHandler::handleDownloadSendfile, {"filename"});
        addRoute("/delete/([^/]+)", HttpRequest::kDelete, &HttpUploadHandler::handleDelete, {"filename"});
        addRoute("/share", HttpRequest::kPost, &HttpUploadHandler::handleShareFile);
        addRoute("/users/search", HttpRequest::kGet, &HttpUploadHandler::handleSearchUsers);
        addRoute("/logout", HttpRequest::kPost, &HttpUploadHandler::handleLogout);
        // 添加上传暂停和恢复接口
        addRoute("/upload/pause", HttpRequest::kPost, &HttpUploadHandler::handleUploadPause);
        addRoute("/upload/resume", HttpRequest::kPost, &HttpUploadHandler::handleUploadResume);    
        addRoute("/upload/process", HttpRequest::kPost, &HttpUploadHandler::handleUploadProcess);    
    }

    // 添加精确匹配的路由
    void addRoute(const std::string& path, HttpRequest::Method method, RequestHandler handler) {
        std::string pattern = "^" + escapeRegex(path) + "$";
        routes_.emplace_back(pattern, std::vector<std::string>(), handler, method);
    }

    // 添加带参数的路由
    void addRoute(const std::string& pattern, HttpRequest::Method method, 
                 RequestHandler handler, const std::vector<std::string>& paramNames) {
        routes_.emplace_back(pattern, paramNames, handler, method);
    }

    // 转义正则表达式特殊字符
    std::string escapeRegex(const std::string& str) {
        std::string result;
        for (char c : str) {
            if (c == '.' || c == '+' || c == '*' || c == '?' || c == '^' || 
                c == '$' || c == '(' || c == ')' || c == '[' || c == ']' || 
                c == '{' || c == '}' || c == '|' || c == '\\') {
                result += '\\';
            }
            result += c;
        }
        return result;
    }

    // 文件分享处理函数：创建文件分享
    bool handleShareFile(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 验证会话
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId;
        std::string usernameFromSession;

        if (!authManager_->validateSession(sessionId, userId, usernameFromSession)) {
            sendError(resp, "未登录或会话已过期", HttpResponse::k401Unauthorized, conn);
            return true;
        }
        
        try {
            json requestData = json::parse(req.body());
            int fileId = requestData["fileId"];
            std::string shareTypeStr = requestData["shareType"];  // "private", "public", "protected", "user"
            
            ShareType shareType = ShareManager::getShareType(shareTypeStr);

            int sharedWithId = 0;
            int expireHours = 0;

            if(requestData.contains("sharedWithId") && !requestData["sharedWithId"].is_null()){
                sharedWithId = requestData["sharedWithId"];
            }

            if(requestData.contains("expireTime") && !requestData["expireTime"].is_null()){
                expireHours = requestData["expireTime"];
            }

            ShareManager::ShareResult result = shareManager_->creatShare(fileId, userId, shareType, sharedWithId, expireHours);
            
            json response;
            if(result.success){
                response = {
                    {"code", 0},
                    {"message", result.message},
                    {"shareId", result.sharedId},
                    {"shareType", ShareManager::shareTypeToString(shareType)},
                    {"shareCode", result.shareCode},
                    {"shareLink", result.shareLink}
                };
                
                if (shareType == ShareType::USER) {
                    response["sharedWithId"] = sharedWithId;
                } 
                if (!result.extractCode.empty()) {
                    response["extractCode"] = result.extractCode;  // 去掉引号
                }
            }
            else{
                response = {
                    {"code", 1},
                    {"message", result.message}
                };
            }
            
            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setStatusMessage("OK");
            resp->setContentType("application/json");
            resp->addHeader("Connection", "close");
            resp->setBody(response.dump());
            
            conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                connection->shutdown();
                return true;
            });
            
            return true;
        }
        catch (const std::exception& e) {
            LOG_ERROR << "分享文件错误: " << e.what();
            sendError(resp, "分享失败: " + std::string(e.what()), HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

    // 通过分享码访问文件
    bool handleShareAccess(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        std::string path = req.path();
        std::smatch matches;
        std::regex codeRegex("/share/([^/]+)");
        LOG_INFO << "path = " << path;
        
        if (!std::regex_search(path, matches, codeRegex) || matches.size() < 2) {
            sendError(resp, "无效的分享链接", HttpResponse::k400BadRequest, conn);
            LOG_WARN << "invalid share link";
            return true;
        }

        std::string shareCode = matches[1];
        std::string acceptHeader = req.getHeader("Accept");
        std::string extractCode = req.getQuery("code", "");
        LOG_INFO << "shareCode = " << shareCode << ", extractCode = " << extractCode;
        
        // 检查用户是否已登录
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId = 0;
        std::string username;
        bool isAuthenticated = false;

        // 验证会话是否存在
        if(!sessionId.empty()) {
            isAuthenticated = authManager_->validateSession(sessionId, userId, username);
            if(isAuthenticated){
                LOG_INFO << "用户已登陆：" << userId << " 会话ID：" << sessionId;
            }
        }

        // 验证访问权限
        ShareInfo shareInfo = shareManager_->getShareInfo(shareCode);
        if (shareInfo.sharedType == ShareType::USER) {
            if (!isAuthenticated) {
                sendError(resp, "请先登录", HttpResponse::k401Unauthorized, conn);
                return true;
            }
            if (userId != shareInfo.sharedWithId && userId != shareInfo.ownerId) {
                sendError(resp, "您没有权限访问此文件", HttpResponse::k403Forbidden, conn);
                return true;
            }
        }

        if (shareInfo.id == 0) {
            sendError(resp, "分享链接无效或已过期", HttpResponse::k404NotFound, conn);
            return true;
        }
        
        LOG_INFO << "返回分享页面 share.html";
        // 返回share.html页面，并在响应头中添加分享码
        bool result = handleIndex(conn, req, resp);
        resp->addHeader("X-Share-Code", shareCode);
        resp->addHeader("X-Share-Type", ShareManager::shareTypeToString(shareInfo.sharedType));
        return result;

        // resp->addHeader("Connection", "close");
        // conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
        //     connection->shutdown();
        //     return true;
        // });

        // return true;
    }

    // 处理通过分享链接下载文件
    bool handleShareDownload(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        std::string filename = req.getPathParam("filename");
        if (filename.empty()) {
            sendError(resp, "Missing filename", HttpResponse::k400BadRequest, conn);
            return true;
        }
        
        // 获取分享码和提取码
        std::string shareCode = req.getQuery("code", "");
        std::string extractCode = req.getQuery("extract_code", "");
        LOG_INFO << "shareCode = " << shareCode << ", extractCode = " << extractCode;
        if (shareCode.empty()) {
            sendError(resp, "Missing share code", HttpResponse::k400BadRequest, conn);
            return true;
        }
        
        // 检查用户是否已登录（可选）
        std::string sessionId = req.getHeader("X-Session-ID");
        int userId = 0;
        std::string usernameFromSession;
        bool isAuthenticated = false;

        if(!sessionId.empty()){
            isAuthenticated = authManager_->validateSession(sessionId, userId, usernameFromSession);
            if(isAuthenticated){
                LOG_INFO << "用户已登录，userId = " << userId << ", username = " << usernameFromSession;
            }
        }

        // 验证是否有下载权限
        if(!shareManager_->hasDownloadPermission(filename, shareCode, extractCode, userId)){
            sendError(resp, "您没有权限下载此文件", HttpResponse::k403Forbidden, conn);
            return true;
        }
        ShareAccessInfo accessInfo = shareManager_->validateShareAccess(shareCode, extractCode, userId);
        std::string originalFilename = accessInfo.shareInfo.originalFilename;
        
        // 开始下载文件
        std::string filepath = uploadDir_ + "/" + fileManager_->getFilePath(filename);
        
        try {
            if (!fs::exists(filepath) || !fs::is_regular_file(filepath)) {
                sendError(resp, "File not found", HttpResponse::k404NotFound, conn);
                return true;
            }
            
            // 获取文件大小
            uintmax_t fileSize = fs::file_size(filepath);
            
            // 如果是 HEAD 请求，只返回文件信息
            if (req.method() == HttpRequest::kHead) {
                resp->setStatusCode(HttpResponse::k200Ok);
                resp->setStatusMessage("OK");
                resp->setContentType("application/octet-stream");
                resp->addHeader("Content-Length", std::to_string(fileSize));
                resp->addHeader("Accept-Ranges", "bytes");
                resp->addHeader("Connection", "close");
                conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                    connection->shutdown();
                    return true;
                });
                return true;
            }
            
            // 解析Range头部
            std::string rangeHeader = req.getHeader("Range");
            uintmax_t startPos = 0;
            uintmax_t endPos = fileSize - 1;
            bool isRangeRequest = false;
            
            if (!rangeHeader.empty()) {
                // 解析Range头部，格式为 "bytes=start-end"
                std::regex rangeRegex("bytes=(\\d+)-(\\d*)");
                std::smatch matches;
                if (std::regex_search(rangeHeader, matches, rangeRegex)) {
                    startPos = std::stoull(matches[1]);
                    if (!matches[2].str().empty()) {
                        endPos = std::stoull(matches[2]);
                    }
                    isRangeRequest = true;
                    
                    // 验证范围
                    if (startPos >= fileSize) {
                        sendError(resp, "Range Not Satisfiable", HttpResponse::k416RangeNotSatisfiable, conn);
                        return true;
                    }
                    
                    // 如果endPos未指定或超出文件大小，则使用文件大小-1
                    if (endPos >= fileSize) {
                        endPos = fileSize - 1;
                    }
                }
            }
            
            // 获取 HttpContext
            auto httpContext = std::static_pointer_cast<HttpContext>(conn->getContext());
            if (!httpContext) {
                LOG_ERROR << "HttpContext is null";
                sendError(resp, "Internal Server Error", HttpResponse::k500InternalServerError, conn);
                return true;
            }
            
            // 尝试获取已存在的下载上下文
            std::shared_ptr<FileDownContext> downContext = httpContext->getContext<FileDownContext>();
            
            if (!downContext) {
                // 创建新的下载上下文
                downContext = std::make_shared<FileDownContext>(filepath, originalFilename);
                httpContext->setContext(downContext);
                
                // 设置初始响应头
                if (isRangeRequest) {
                    resp->setStatusCode(HttpResponse::k206PartialContent);
                    resp->setStatusMessage("Partial Content");
                    resp->addHeader("Content-Range", 
                                  "bytes " + std::to_string(startPos) + "-" + 
                                  std::to_string(endPos) + "/" + 
                                  std::to_string(fileSize));
                } else {
                    resp->setStatusCode(HttpResponse::k200Ok);
                    resp->setStatusMessage("OK");
                }
                
                resp->setContentType("application/octet-stream");
                resp->addHeader("Content-Disposition", 
                              "attachment; filename=\"" + originalFilename + "\"");
                resp->addHeader("Accept-Ranges", "bytes");
                resp->addHeader("Connection", "keep-alive");
                
                // 设置文件指针到起始位置
                downContext->seekTo(startPos);
            }
            
            // 设置写完成回调，继续发送下一个数据块
            conn->setWriteCompleteCallback([this, downContext](const TcpConnectionPtr& connection) {
                // 读取下一个数据块
                std::string chunk;
                if (downContext->readNextChunk(chunk)) {
                    // 直接发送数据块
                    connection->send(chunk);
                    return true;
                } else {
                    // 下载完成，关闭连接
                    LOG_INFO << "Download complete, closing connection";
                    connection->shutdown();
                    return true;
                }
            });
            
            return true;
        }
        catch (const std::exception& e) {
            LOG_ERROR << "Error during file download: " << e.what();
            sendError(resp, "Download failed", HttpResponse::k500InternalServerError, conn);
            return true;
        }
    }

    // 获取分享信息
    bool handleShareInfo(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        std::string shareCode = req.getPathParam("code");
        if (shareCode.empty()) {
            sendError(resp, "Missing share code", HttpResponse::k400BadRequest, conn);
            return true;
        }

        // 获取提取码（如果有）
        std::string extractCode = req.getQuery("extract_code", "");
        LOG_INFO << "shareCode = " << shareCode << ", extractCode = " << extractCode;

        std::string sessionId = req.getHeader("X-Session-ID");
        int userId = 0;
        std::string usernameFromSession;
        bool isAuthenticated = false;

        if(!sessionId.empty()){
            isAuthenticated = authManager_->validateSession(sessionId, userId, usernameFromSession);
            if(isAuthenticated){
                LOG_INFO << "用户已登录，userId = " << userId << ", username = " << usernameFromSession;
            }
        }

        ShareInfo shareInfo = shareManager_->getShareInfo(shareCode);

        if (shareInfo.id == 0){
            LOG_ERROR << "分享无效或过期";
            sendError(resp, "分享无效或过期", HttpResponse::k404NotFound, conn);
            return true;
        }

        bool hasPermission = false;
        std::string errorMessage;
        if(isAuthenticated && userId == shareInfo.ownerId){
            hasPermission = true;
        }
        else if(shareInfo.sharedType == ShareType::PUBLIC){
            hasPermission = true;
        }
        else if (shareInfo.sharedType == ShareType::PROTECTED) {
            if (extractCode.empty() || extractCode != shareInfo.extractCode) {
                errorMessage = "提取码错误或未提供";
                
                json errorResponse = {
                {"code", 403},
                {"message", "需要正确提取码"},
                {"shareType", "protected"},
                {"requireExtractCode", true}
                };
                
                resp->setStatusCode(HttpResponse::k403Forbidden);
                resp->setStatusMessage("Forbidden");
                resp->setContentType("application/json");
                resp->addHeader("Connection", "close");
                resp->setBody(errorResponse.dump());
    
                conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
                    connection->shutdown();
                    return true;
                });
                return true;
            }     
            hasPermission = true;
        }   
        else if(shareInfo.sharedType == ShareType::USER) {
            // 验证访问权限
            ShareInfo shareInfo = shareManager_->getShareInfo(shareCode);
            if (shareInfo.sharedType == ShareType::USER) {
                if (!isAuthenticated) {
                    sendError(resp, "请先登录", HttpResponse::k401Unauthorized, conn);
                    return true;
                }
                if (userId != shareInfo.sharedWithId && userId != shareInfo.ownerId) {
                    sendError(resp, "您没有权限访问此文件", HttpResponse::k403Forbidden, conn);
                    return true;
                }
            }
            hasPermission = true;
        }

        if(!hasPermission) {
            sendError(resp, "没有权限访问此文件", HttpResponse::k403Forbidden, conn);
            return true;
        }
        
        json response = {
            {"code", 0},
            {"message", "success"},
            {"shareType", shareInfo.sharedType},
            {"file", {
                {"id", shareInfo.id},
                {"name", shareInfo.fileName},
                {"originalName", shareInfo.originalFilename},
                {"size", shareInfo.fileSize},
                {"type", shareInfo.fileType},
                {"shareTime", shareInfo.createdAt},
                {"expireTime", shareInfo.expireTime}
            }}
        };

        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setStatusMessage("OK");
        resp->setContentType("application/json");
        resp->addHeader("Connection", "close");
        resp->setBody(response.dump());

        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });
        
        return true;
    }

    // 处理 favicon.ico 请求
    bool handleFavicon(const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
        // 获取当前文件目录
        std::string currentDir = __FILE__;
        std::string::size_type pos = currentDir.find_last_of("/");
        std::string projectRoot = currentDir.substr(0, pos);
        std::string faviconPath = projectRoot + "/favicon.ico";
        
        // 读取 favicon.ico 文件
        std::ifstream file(faviconPath, std::ios::binary);
        if (!file.is_open()) {
            LOG_ERROR << "Failed to open favicon.ico";
            resp->setStatusCode(HttpResponse::k404NotFound);
            resp->setStatusMessage("Not Found");
            resp->setContentType("image/x-icon");
            resp->addHeader("Connection", "close");
            resp->setBody("");
        } else {
            std::string iconData((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            file.close();
            
            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setStatusMessage("OK");
            resp->setContentType("image/x-icon");
            resp->addHeader("Connection", "close");
            resp->setBody(iconData);
        }
        
        conn->setWriteCompleteCallback([](const TcpConnectionPtr& connection) {
            connection->shutdown();
            return true;
        });
        return true;
    }
};

int main() {
    Logger::setLogLevel(Logger::INFO);
    EventLoop loop;
    HttpServer server(&loop, InetAddress(8001), "http-upload-test");
    
    // 创建HTTP处理器
    auto handler = std::make_shared<HttpUploadHandler>(4);
    
    // 设置连接回调
    server.setConnectionCallback(
        [handler](const TcpConnectionPtr& conn) {
            handler->onConnection(conn);
        });
    
    // 设置HTTP回调
    server.setHttpCallback(
        [handler](const TcpConnectionPtr& conn, HttpRequest& req, HttpResponse* resp) {
            return handler->onRequest(conn, req, resp);
        });
    
    server.setThreadNum(0);
    server.start();
    std::cout << "HTTP upload server is running on port 8000..." << std::endl;
    std::cout << "Please visit http://localhost:8000" << std::endl;
    loop.loop();
    return 0;
} 