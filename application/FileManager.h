#ifndef FILE_MANAGER_H
#define FILE_MANAGER_H

#include "DatabaseManager.h"
#include <string>
#include <memory>
#include <fstream>
#include <experimental/filesystem>

namespace fs = std::experimental::filesystem;

struct FileInfo{
    int id;
    std::string filename;  // 服务器存储文件名
    std::string originalName; // 用户上传的原始文件名
    uintmax_t filesize; // 文件大小
    std::string fileType; // 文件类型
    int userId; // 上传用户ID
    std::string created_at; // 上传时间
    bool isOwner;
    
    FileInfo() : id(0), filesize(0), userId(0), isOwner(false) {}
};

struct UploadResult{
    bool success; // 上传是否成功
    std::string message; // 上传结果消息
    int fileId; // 文件ID
    std::string serverFilename;
    std::string originalName;
    uintmax_t filesize; // 文件大小
    
    UploadResult(bool s = false, const std::string& msg = "")
             : success(s), message(msg), fileId(0), filesize(0) {}
};

class FileManager{
public:
    FileManager(std::shared_ptr<DatabaseManager> dbManager_, const std::string& uploadDir = "uploads");
    ~FileManager() = default;
    

    // 上传文件
    UploadResult saveFile(int userId, const std::string& originalName, const std::string& filePath);

    // 文件列表
    std::vector<FileInfo> getUserFiles(int userId);
    std::vector<FileInfo> getShareFiles(int userId);
    std::vector<FileInfo> getAllAccessiblrFiles(int userId);

    // 文件操作
    bool deleteFile(int userId, int fileId);
    bool fileExists(int fileId);
    bool hasFilePermission(int fileId, int userId);
    FileInfo getFileInfo(int fileId);
    FileInfo getFileInfoByFilename(const std::string& filename);

    // 文件路径
    std::string getFilePath(std::string& filename);
    std::string getUploadDir () const { return uploadDir_; };

    // 文件类型检测
    std::string detectFileType (const std::string& originalName);

    std::string generateServerFilename(const std::string& originalName = "upload");

    bool createUploadDir();

private:
    std::shared_ptr<DatabaseManager> dbManager_; // 数据库管理器
    std::string uploadDir_; // 文件上传目录

    bool moveFile(const std::string& sourcePath, const std::string& destPath);
    uintmax_t getFileSize(const std::string& filePath);
};

#endif // FILE_MANAGER_H
