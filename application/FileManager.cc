#include "FileManager.h"
#include "base/Logging.h"
#include <random>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <unistd.h>

FileManager::FileManager(std::shared_ptr<DatabaseManager> dbManager_,
             const std::string& uploadDir)
        : dbManager_(dbManager_), uploadDir_(uploadDir)
{
    if(!dbManager_){
        throw std::runtime_error("DatabaseManager is null");
    }
    // 确保上传目录存在
    if (!createUploadDir()) {
        throw std::runtime_error("Failed to create upload directory: " + uploadDir_);
    }
}

// 上传文件保存
UploadResult FileManager::saveFile(int userId, const std::string& originalName, const std::string& tempFilePath){

    try{
        // 检查临时文件是否存在
        if(!fs::exists(tempFilePath)){
            LOG_ERROR << "临时文件不存在: " << tempFilePath;
            return UploadResult(false, "临时文件不存在: " + tempFilePath);
        }

        uintmax_t fileSize = getFileSize(tempFilePath);
        if(fileSize == 0){
            LOG_ERROR << "文件大小为0，上传失败: " << tempFilePath;
            return UploadResult(false, "文件大小为0，上传失败");
        }

        // 生成服务器保存文件名
        std::string serverFilename = generateServerFilename(originalName);
        std::string filepath = uploadDir_ + "/" + serverFilename;

        // 移动文件到上传目录
        if(!moveFile(tempFilePath, filepath)){  // 为什么需要移动？？
            LOG_ERROR << "移动文件失败: " << tempFilePath << " 到 " << filepath;
            return UploadResult(false, "移动文件失败: " + tempFilePath);
        }

        std::string fileType = detectFileType(originalName);

        std::string query =  "INSERT INTO files (filename, original_filename, file_size, file_type, user_id) VALUES ('" +
                              dbManager_->escapeString(serverFilename) + "', '" +
                              dbManager_->escapeString(originalName) + "', " +
                              std::to_string(fileSize) + ", '" +
                              dbManager_->escapeString(fileType) + "', " +
                              std::to_string(userId) + ")";

        if (!dbManager_->executeQuery(query)) {
            LOG_ERROR << "保存文件信息到数据库失败";
            return UploadResult(false, "保存文件信息到数据库失败");
        }

        // 获取新插入的文件ID
        int fileId = static_cast<int> (dbManager_->getLastInsertId());  // 无论插入表均返回最近操作条目？？

        UploadResult result(true, "文件上传成功");
        result.fileId = fileId;
        result.serverFilename = serverFilename;
        result.originalName = originalName;
        result.filesize = fileSize;

        LOG_INFO << "文件上传成功: " << originalName << ", 文件ID: " << fileId;
        return result;
    }
    catch (const std::exception& e) {
        LOG_ERROR << "上传文件失败: " << e.what();
        return UploadResult(false, "上传文件失败: " + std::string(e.what()));
    }
}

// 文件列表
std::vector<FileInfo> FileManager::getUserFiles(int userId){
    std::vector<FileInfo> files;

    std::string query = "SELECT f.id, f.filename, f.original_filename, f.file_size, f.file_type, "
                    "f.created_at, 1 as is_owner FROM files f WHERE f.user_id = " + std::to_string(userId);
    

    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    if(!result){
        LOG_ERROR << "查询用户文件失败: " << dbManager_->getLastError();
        return files;
    }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        FileInfo fileInfo;
        fileInfo.id = std::stoi(row[0]);
        fileInfo.filename = row[1];
        fileInfo.originalName = row[2];
        fileInfo.filesize = std::stoull(row[3]);
        fileInfo.fileType = row[4];
        fileInfo.created_at = row[5];
        fileInfo.isOwner = (std::stoi(row[6]) == 1);
        fileInfo.userId = userId; // 设置上传用户ID
        
        files.push_back(fileInfo);
    }
    mysql_free_result(result);
    LOG_INFO << "查询用户文件成功, 用户ID: " << userId << ", 文件数量: " << files.size();
    return files;
}

std::vector<FileInfo> FileManager::getShareFiles(int userId){
    std::vector<FileInfo> files;

    std::string query = "SELECT f.id, f.filename, f.original_filename, f.file_size, f.file_type, "
                    "f.created_at, 0 as is_owner FROM files f "
                    "JOIN file_shares fs ON f.id = fs.file_id "
                    "WHERE (fs.shared_with_id = " + std::to_string(userId) + " OR fs.share_type = 'public') "
                    "AND f.user_id != " + std::to_string(userId);

    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    if(!result){
        LOG_ERROR << "查询分享文件失败: " << dbManager_->getLastError();
        return files;
    }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        FileInfo fileInfo;
        fileInfo.id = std::stoi(row[0]);
        fileInfo.filename = row[1];
        fileInfo.originalName = row[2];
        fileInfo.filesize = std::stoull(row[3]);
        fileInfo.fileType = row[4];
        fileInfo.created_at = row[5];
        fileInfo.isOwner = (std::stoi(row[6]) == 1);
        fileInfo.userId = userId; // 设置上传用户ID
        
        files.push_back(fileInfo);
    }

    mysql_free_result(result);
    LOG_INFO << "查询分享文件成功, 用户ID: " << userId << ", 文件数量: " << files.size();
    return files;
}

std::vector<FileInfo> FileManager::getAllAccessiblrFiles(int userId){
        std::vector<FileInfo> files;

    std::string query = "SELECT f.id, f.filename, f.original_filename, f.file_size, f.file_type, "
                    "f.created_at, CASE WHEN f.user_id = " + std::to_string(userId) + " THEN 1 ELSE 0 END as is_owner "
                    "FROM files f "
                    "LEFT JOIN file_shares fs ON f.id = fs.file_id "
                    "WHERE f.user_id = " + std::to_string(userId) + " OR "
                    "fs.shared_with_id = " + std::to_string(userId) + " OR fs.share_type = 'public'";

    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    if(!result){
        LOG_ERROR << "查询全部类型文件失败: " << dbManager_->getLastError();
        return files;
    }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result))) {
        FileInfo fileInfo;
        fileInfo.id = std::stoi(row[0]);
        fileInfo.filename = row[1];
        fileInfo.originalName = row[2];
        fileInfo.filesize = std::stoull(row[3]);
        fileInfo.fileType = row[4];
        fileInfo.created_at = row[5];
        fileInfo.isOwner = (std::stoi(row[6]) == 1);
        fileInfo.userId = userId; // 设置上传用户ID
        
        files.push_back(fileInfo);
    }
    mysql_free_result(result);
    LOG_INFO << "查询全部类型文件成功, 用户ID: " << userId << ", 文件数量: " << files.size();
    return files;
}

// 文件操作
bool FileManager::deleteFile(int userId, int fileId){

    try{
        // 检查文件所有权
        if (!hasFilePermission(fileId, userId)) {
            LOG_WARN << "用户 " << userId << " 无权限删除文件 ID: " << fileId;
            return false;
        }

        FileInfo fileInfo = getFileInfo(fileId);
        if (fileInfo.id == 0) {
            LOG_WARN << "文件 ID: " << fileId << " 不存在或已被删除";
            return false;
        }
    
        // 删除文件分享记录
        std::string deleteSharesQuery = "DELETE FROM file_shares WHERE file_id = " + std::to_string(fileId);
        if (!dbManager_->executeQuery(deleteSharesQuery)) {
            LOG_ERROR << "删除文件分享记录失败";
        }
        
        // 删除文件记录
        std::string deleteFileQuery = "DELETE FROM files WHERE id = " + std::to_string(fileId);
        if (!dbManager_->executeQuery(deleteFileQuery)) {
            LOG_ERROR << "删除文件记录失败";
            return true;
        }
        
        // 删除物理文件
        std::string filepath = getFilePath(fileInfo.filename);
        if (fs::exists(filepath) == false) {
            LOG_WARN << filepath << " not found";
        } else {
            // 删除文件
            if (std::remove(filepath.c_str()) != 0) {
                LOG_WARN << "Failed to delete file: " << filepath << ", error: " << strerror(errno);
            }
        }
        LOG_INFO << "文件删除成功: " << fileInfo.originalName << ", 文件ID: " << fileId;
        return true;
    }
    catch (const std::exception& e) {
        LOG_ERROR << "删除文件失败: " << e.what();
        return false;
    }
}


bool FileManager::fileExists(int fileId){
    std::string query = "SELECT 1 FROM files WHERE id = '" + std::to_string(fileId);
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);

    bool exists = result && (mysql_num_rows(result) > 0);

    if(result){
        mysql_free_result(result);
    }

    return exists;
}

bool FileManager::hasFilePermission(int fileId, int userId){

    std::string query = "SELECT 1 FROM files WHERE id = '"
                         + std::to_string(fileId) + "' AND user_id = '"
                         + std::to_string(userId) + "'";
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    bool hasPermission = result && (mysql_num_rows(result) > 0);
    if(result){
        mysql_free_result(result);
    }

    return hasPermission;
}
FileInfo FileManager::getFileInfo(int fileId){
    std::string query = "SELECT * FROM files WHERE id = '" + std::to_string(fileId);
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    FileInfo fileInfo;

    if(!result || mysql_num_rows(result) == 0){
        if(result){
            mysql_free_result(result);
        }
        return fileInfo;
    }

    MYSQL_ROW row = mysql_fetch_row(result);

    fileInfo.id = std::stoi(row[0]);
    fileInfo.filename = row[1];
    fileInfo.originalName = row[2];
    fileInfo.filesize = std::stoull(row[3]);
    fileInfo.fileType = row[4];
    fileInfo.userId = std::stoi(row[5]);
    fileInfo.created_at = row[6];

    mysql_free_result(result);

    return fileInfo;
}
FileInfo FileManager::getFileInfoByFilename(const std::string& filename){
    std::string query = "SELECT * FROM files WHERE filename = '" + dbManager_->escapeString(filename);
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    FileInfo fileInfo;

    if(!result || mysql_num_rows(result) == 0){
        if(result){
            mysql_free_result(result);
        }
        return fileInfo;
    }

    MYSQL_ROW row = mysql_fetch_row(result);

    fileInfo.id = std::stoi(row[0]);
    fileInfo.filename = row[1];
    fileInfo.originalName = row[2];
    fileInfo.filesize = std::stoull(row[3]);
    fileInfo.fileType = row[4];
    fileInfo.userId = std::stoi(row[5]);
    fileInfo.created_at = row[6];

    mysql_free_result(result);

    return fileInfo;
}

// 文件路径
std::string FileManager::getFilePath(std::string& filename){
    return uploadDir_ + "/" + filename;
}
std::string FileManager::detectFileType(const std::string& filename){
    size_t dotPos = filename.find_last_of('.');
    if (dotPos != std::string::npos && dotPos < filename.length() - 1) {
        std::string extension = filename.substr(dotPos + 1);
        std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);
        
        // 根据扩展名判断文件类型
        if (extension == "jpg" || extension == "jpeg" || extension == "png" || extension == "gif") {
            return "image";
        } else if (extension == "mp4" || extension == "avi" || extension == "mov" || extension == "wmv") {
            return "video";
        } else if (extension == "pdf") {
            return "pdf";
        } else if (extension == "doc" || extension == "docx") {
            return "word";
        } else if (extension == "xls" || extension == "xlsx") {
            return "excel";
        } else if (extension == "ppt" || extension == "pptx") {
            return "powerpoint";
        } else if (extension == "txt" || extension == "csv") {
            return "text";
        } else {
            return "other";
        }
    }
    return "unknown";
}

// 内部方法：生成服务器存储的文件名
std::string FileManager::generateServerFilename(const std::string& originalName){
    auto now = std::chrono::system_clock::now();
    auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(1000, 9999);
    
    return originalName + "_" + std::to_string(timestamp) + "_" + 
            std::to_string(dis(gen));
}

bool FileManager::createUploadDir(){
    try{
        // 创建上传目录
        if (!fs::exists(uploadDir_)) {
            fs::create_directory(uploadDir_);
        }
        return true;
    }
    catch(const std::exception& e){
        LOG_ERROR << "Failed to create upload directory: " << e.what();
        return false;
    }
}
bool FileManager::moveFile(const std::string& sourcePath, const std::string& destPath){
    try{
        fs::rename(sourcePath, destPath);
        return true;
    }
    catch(const std::exception& e){
        LOG_ERROR << "Failed to move the file" << e.what();
        return false;
    }
}
uintmax_t FileManager::getFileSize(const std::string& filePath){
    try{
        uintmax_t fileSize;
        if (!fs::exists(filePath) || !fs::is_regular_file(filePath)) {
            LOG_ERROR << "File not found";
            return -1;
        }
        // 获取文件大小
        fileSize = fs::file_size(filePath);
        return fileSize;
    }
    catch(const std::exception& e){
        LOG_ERROR << "Failed to get File Size" << e.what();
        return 0;
    }
}
