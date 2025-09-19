#include "ShareManager.h"
#include "base/Logging.h"
#include <random>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <unistd.h>


ShareManager::ShareManager(std::shared_ptr<DatabaseManager> dbManager, std::shared_ptr<FileManager> fileManager)
    : dbManager_(dbManager), fileManager_(fileManager), gen_(rd_())
{
    if(!dbManager_){
        throw std::runtime_error("DatabaseManager is null");
    }
    if(!fileManager_){
        throw std::runtime_error("FileManager is null");
    }
    LOG_INFO << "ShareManager initialized"; 
}

// 分享管理
ShareManager::ShareResult ShareManager::creatShare(int fileId, int ownerId, ShareType sharedType, int sharedWithId, int expireHours){

    try{
        if(!fileManager_->hasFilePermission(fileId, ownerId)){
            LOG_WARN << "user " << ownerId << " has no permission to share file " << fileId;
            return ShareResult(false, "用户没有分享权限");
        }
        
        if(sharedType == ShareType::PRIVATE){
            // 当前文件为私有文件，删除文件的所有分享记录
            if(deleteAllFileShares(fileId, ownerId)){
                return ShareResult(true, "文件设置为私有");
            }
            else{
                return ShareResult(false, "文件设置为私有失败");
            }
        }

        // 先删除该文件的所有现有分享记录
        deleteAllFileShares(fileId, ownerId);

        // 生成分享码
        std::string shareCode = generateShareCode();

        // 设置文件分享有效期
        std::string expireStr = "NULL";
        if(expireHours > 0){
            // 到期时间为当前时间+expireHours
            expireStr = "DATE_ADD(NOW(), INTERVAL " + std::to_string(expireHours) + " HOUR)";
        }

        //处理不同分享类型
        std::string sharedWithIdStr = "NULL";  // 需要设置默认值，否则插入数据库会报错
        std::string extractCode = "NULL";
        if(sharedType == ShareType::USER && sharedWithId > 0){
            sharedWithIdStr = std::to_string(sharedWithId);
        }
        else if(sharedType == ShareType::PROTECTED){
            extractCode = generateExtractCode();
        }

        // 插入分享记录
        std::string insertQuery = "INSERT INTO file_shares (file_id, owner_id, shared_with_id, share_type, share_code, extract_code, expire_time) VALUES (" +
                                std::to_string(fileId) + ", " +
                                std::to_string(ownerId) + ", " +
                                sharedWithIdStr + ", '" +
                                dbManager_->escapeString(shareTypeToString(sharedType)) + "', '" +
                                dbManager_->escapeString(shareCode) + "', '" +
                                dbManager_->escapeString(extractCode)+ "', " +
                                expireStr + ")";
        
        if (!dbManager_->executeQuery(insertQuery)) {
            LOG_ERROR << "Failed to creat share record";
            return ShareResult(false, "创建分享失败");
        }

        int shareId = static_cast<int>(dbManager_->getLastInsertId());

        ShareResult result(true, "分享成功");
        result.sharedId = shareId;
        result.sharedType = sharedType;
        result.shareCode = shareCode;
        result.extractCode = extractCode;
        result.shareLink = buildShareLink(shareCode);

        LOG_INFO << "Share created successfully. Share ID: " << shareId
                 << " Share Type: " << shareTypeToString(sharedType)
                 << " Share Code: " << shareCode
                 << " Extract Code: " << extractCode;
        return result;
    }
    catch(const std::exception& e){
        LOG_ERROR << "creatShare error: " << e.what();
        return ShareResult(false, "创建分享失败");
    }
}
bool ShareManager::deleteShare(int shareId, int ownerId){
    try{

        // 检查文件所有权
        std::string query = "SELECT 1 FROM file_shares WHERE id = '" + std::to_string(shareId) 
                          + " AND owner_id = " + std::to_string(ownerId);
        MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
        
        if (!result || mysql_num_rows(result) == 0) {
            if (result) mysql_free_result(result);
            LOG_WARN << "用户 " << ownerId << " 没有权限删除分享记录 " << shareId;
            return false;
        }

        // 删除文件分享记录
        std::string deleteSharesQuery = "DELETE FROM file_shares WHERE id = "
                                         + std::to_string(shareId)
                                         + " AND owner_id = " + std::to_string(ownerId);
        if (!dbManager_->executeQuery(deleteSharesQuery)) {
            LOG_ERROR << "删除文件分享记录失败";
            return false;
        }
        return true;
    }
    catch(const std::exception& e){
        LOG_ERROR << "deleteShare error: " << e.what();
        return false;
    }
}

bool ShareManager::deleteAllFileShares(int fileId, int ownerId){
   
    try{
        // 是否需要再次验证文件所有权？？
        if(!fileManager_->hasFilePermission(fileId, ownerId)){
            LOG_WARN << "user " << ownerId << " has no permission to share file " << fileId;
            return false;
        }

        std::string deleteQuery = "DELETE FROM file_shares WHERE file_id = " + std::to_string(fileId);
        if(dbManager_->executeQuery(deleteQuery)){
            LOG_INFO << "All shares delete for file " << fileId;
            return true;
        }
        return false;
    }
    catch(const std::exception& e){
        LOG_ERROR << "deleteAllFileShares error: " << e.what();
        return false;
    }
}

// 分享访问
ShareAccessInfo ShareManager::validateShareAccess(const std::string& shareCode, const std::string& extractCode,
                                int currentUserId) {
    try
    {
        if(shareCode.empty() || shareCode.size() != 32){
            LOG_ERROR << "分享码无效";
            return ShareAccessInfo(false, "分享码无效");
        }

        if(!std::all_of(shareCode.begin(), shareCode.end(), [](char c){
            return (c <= 'z' && c >= 'a') && (c <= '9' && c >= '0');
        })){
            LOG_ERROR << "分享码包含非法字符";
            return ShareAccessInfo(false, "分享码包含非法字符");
        }

        std::string query = "SELECT fs.id, fs.file_id, fs.owner_id, fs.shared_with_id, "
                            "fs.share_type, fs.share_code, fs.extract_code, fs.created_at, fs.expire_time, "
                            "f.filename, f.original_filename, f.file_size, f.file_type, u.username "
                            "FROM file_shares fs "
                            "JOIN files f ON fs.file_id = f.id "
                            "JOIN users u ON f.user_id = u.id "
                            "WHERE fs.share_code = '" + dbManager_->escapeString(shareCode) + "'"
                            "AND (fs.expire_time IS NULL OR fs.expire_time > NOW())";
        
        MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
        if(!result || mysql_num_rows(result) == 0){
            if(result){
                mysql_free_result(result);
            }
            LOG_ERROR << "没有访问权限";
            return ShareAccessInfo(false, "没有访问权限");
        }    

        MYSQL_ROW row = mysql_fetch_row(result);
        ShareInfo shareInfo = buildShareInfoFromRow(row, 14);
        mysql_free_result(result);

        bool hasPermission = false;
        std::string errorMessage;

        if(vaildateOwnerAccess(currentUserId, shareInfo.ownerId)){
            hasPermission = true;
        }
        else if (shareInfo.sharedType == ShareType::USER)
        {
            hasPermission = vaildateUserAccess(currentUserId, shareInfo.sharedWithId);
            if(!hasPermission){
                errorMessage = "您没有权限访问此文件";
            }
        }
        else if (shareInfo.sharedType == ShareType::PUBLIC)
        {
            hasPermission = vaildatePublicAccess();
        }
        else if (shareInfo.sharedType == ShareType::PROTECTED)
        {
            hasPermission = vaildateProtectedAccess(extractCode, shareInfo.extractCode);
            if(!hasPermission){
                errorMessage = "提取码错误";
            }
        }

        if(!hasPermission){
            return ShareAccessInfo(false, errorMessage.empty() ? "没有权限访问文件" : errorMessage);
        }

        ShareAccessInfo accessInfo(true, "访问成功");
        accessInfo.shareInfo = shareInfo;
        accessInfo.downloadUrl = "/share/download/" + shareInfo.fileName + "?code=" + shareCode;
        if(!extractCode.empty()){
            accessInfo.downloadUrl += "&extractCode" + extractCode;
        }

        return accessInfo;
        }
    catch(const std::exception& e)
    {
        LOG_ERROR << "validaShareAccess error: " << e.what();
        return ShareAccessInfo(false, "验证分享访问权限时发生错误");
    }
    
}

ShareInfo ShareManager::getShareInfo(const std::string& shareCode){
    ShareInfo shareInfo;
    try{
        std::string query = "SELECT fs.id, fs.file_id, fs.owner_id, fs.shared_with_id, "
                            "fs.share_type, fs.share_code, fs.extract_code, fs.created_at, fs.expire_time, "
                            "f.filename, f.original_filename, f.file_size, f.file_type, u.username "
                            "FROM file_shares fs "
                            "JOIN files f ON fs.file_id = f.id "
                            "JOIN users u ON f.user_id = u.id "
                            "WHERE fs.share_code = '" + dbManager_->escapeString(shareCode) + "'";

        MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
        if(!result || mysql_num_rows(result) == 0){
            if(result){
                mysql_free_result(result);
            }
            LOG_ERROR << "分享信息获取失败";
            return shareInfo;
        }

        MYSQL_ROW row = mysql_fetch_row(result);
        shareInfo = buildShareInfoFromRow(row, 14);
    }
    catch(const std::exception& e){
        LOG_ERROR << "getShareInfo error: " << e.what();
    }
    return shareInfo;
}


// 分享查询
std::vector<ShareInfo> ShareManager::getFileShares(int fileId){
    std::vector<ShareInfo> shareFileList;
    try{
        std::string fileQuery = "SELECT fs.id, fs.file_id, fs.owner_id, fs.shared_with_id, "
                                "fs.share_type, fs.share_code, fs.extract_code, fs.created_at, fs.expire_time, "
                                "f.filename, f.original_filename, f.file_size, f.file_type, u.username "
                                "FROM file_shares fs "
                                "JOIN files f ON fs.file_id = f.id "
                                "JOIN users u ON f.user_id = u.id "
                                "WHERE fs.file_id = '" + std::to_string(fileId) + "'";
        MYSQL_RES* result = dbManager_->executeQueryWithResult(fileQuery);
        
        if(result){
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(result)))
            {
                ShareInfo shareInfo = buildShareInfoFromRow(row, 14);
                shareFileList.push_back(shareInfo);
            }
            mysql_free_result(result);
        }

    }
    catch (const std::exception& e){
        LOG_ERROR << "getUserShares error: " << e.what();
    }
    return shareFileList;
}

std::vector<ShareInfo> ShareManager::getUserShares(int userId){
    std::vector<ShareInfo> shareFileList;
    try{
        std::string fileQuery = "SELECT fs.id, fs.file_id, fs.owner_id, fs.shared_with_id, "
                                "fs.share_type, fs.share_code, fs.extract_code, fs.created_at, fs.expire_time, "
                                "f.filename, f.original_filename, f.file_size, f.file_type, u.username "
                                "FROM file_shares fs "
                                "JOIN files f ON fs.file_id = f.id "
                                "JOIN users u ON f.user_id = u.id "
                                "WHERE fs.owner_id = '" + std::to_string(userId) + "'";
        MYSQL_RES* result = dbManager_->executeQueryWithResult(fileQuery);
        
        if(result){
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(result)))
            {
                ShareInfo shareInfo = buildShareInfoFromRow(row, 14);
                shareFileList.push_back(shareInfo);
            }
            mysql_free_result(result);
        }

    }
    catch (const std::exception& e){
        LOG_ERROR << "getUserShares error: " << e.what();
    }
    return shareFileList;
}

std::vector<ShareInfo> ShareManager::getSharesWithUser(int userId){
    std::vector<ShareInfo> shareFileList;
    try{
        std::string fileQuery = "SELECT fs.id, fs.file_id, fs.owner_id, fs.shared_with_id, "
                                "fs.share_type, fs.share_code, fs.extract_code, fs.created_at, fs.expire_time, "
                                "f.filename, f.original_filename, f.file_size, f.file_type, u.username "
                                "FROM file_shares fs "
                                "JOIN files f ON fs.file_id = f.id "
                                "JOIN users u ON f.user_id = u.id "
                                "WHERE (fs.shared_with_id = " + std::to_string(userId) + " OR fs.share_type = 'public') "
                                "AND fs.owner_id != " + std::to_string(userId);

        MYSQL_RES* result = dbManager_->executeQueryWithResult(fileQuery);
        
        if(result){
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(result)))
            {
                ShareInfo shareInfo = buildShareInfoFromRow(row, 14);
                shareFileList.push_back(shareInfo);
            }
            mysql_free_result(result);
        }
    }
    catch (const std::exception& e){
        LOG_ERROR << "getUserShares error: " << e.what();
    }
    return shareFileList;
}
                                
// 权限检查
bool ShareManager::hasDownloadPermission(const std::string& filename,
                            const std::string& shareCode,
                            const std::string& extractCode,
                            int  currentUserId)
{
    try{
        // 没有分享码，验证是否为文件所有者
        if(shareCode.empty()){
            FileInfo fileinfo = fileManager_->getFileInfoByFilename(filename);
            if(fileinfo.id == 0){
                return false;
            }
            return fileManager_->hasFilePermission(fileinfo.id, currentUserId);
        }

        ShareAccessInfo accessInfo = validateShareAccess(shareCode, extractCode, currentUserId);
        return accessInfo.hasAccess && (accessInfo.shareInfo.fileName == filename);
    }
    catch (const std::exception& e){
        LOG_ERROR << "getUserShares error: " << e.what();
        return false;
    }
}

// 工具方法
std::string ShareManager::shareTypeToString(ShareType sharedType){
    switch (sharedType)
    {
        case ShareType::PROTECTED: return "protected";
        case ShareType::PUBLIC: return "public";
        case ShareType::USER: return "user";
        default: return "private";
    }
    return "private";
}

ShareType ShareManager::getShareType(const std::string& typeStr){
    if(typeStr == "protected"){
        return ShareType::PROTECTED;
    }
    else if(typeStr == "public"){
        return ShareType::PUBLIC;
    }
    else if(typeStr == "user"){
        return ShareType::USER;
    }
    else{
        return ShareType::PRIVATE;
    }
    return ShareType::PRIVATE;
}


std::string ShareManager::generateShareCode(){
    std::uniform_int_distribution<> dis(0, 35);
    
    const char* chars = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::string shareCode;
    shareCode.reserve(32);
    
    for (int i = 0; i < 32; ++i) {
        shareCode += chars[dis(gen_)];
    }
    
    return shareCode;
}

std::string ShareManager::generateExtractCode(){
    std::uniform_int_distribution<> dis(0, 35);
    
    const char* chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::string extractCode;
    extractCode.reserve(6);
    
    for (int i = 0; i < 6; ++i) {
        extractCode += chars[dis(gen_)];
    }
    
    return extractCode;
}

ShareInfo ShareManager::buildShareInfoFromRow(MYSQL_ROW row, int numFileids){
    
    ShareInfo shareInfo;

    if(!row) return shareInfo;

    shareInfo.id = row[0] ? std::stoi(row[0]) : 0;
    shareInfo.fileId = row[1] ? std::stoi(row[1]) : 0;
    shareInfo.ownerId = row[2] ? std::stoi(row[2]) : 0;
    // shareInfo.sharedWithId = row[3] ? std::stoi(row[3]) : 0;  // 为null待处理
    if (row[3] && strlen(row[3]) > 0) {
        shareInfo.sharedWithId = std::stoi(row[3]);
    } else {
        shareInfo.sharedWithId = 0;
    }
    shareInfo.sharedType = getShareType(row[4] ? row[4] : "private");
    shareInfo.shareCode = row[5] ? row[5] : "";
    shareInfo.extractCode = row[6] ? row[6] : "";
    shareInfo.createdAt = row[7] ? row[7] : "";
    shareInfo.expireTime = row[8] ? row[8] : "";

    if(numFileids >= 14){
        LOG_INFO << "buildShareInfoFromRow: " << row[9] << " " << row[10] << " " << row[11] << " " << row[12] << " " << row[13];
        shareInfo.fileName = row[9] ? row[9] : "";
        shareInfo.originalFilename = row[10] ? row[10] : "";
        shareInfo.fileSize = row[11] ? std::stoi(row[11]) : 0;
        shareInfo.fileType = row[12] ? row[12] : "";
        shareInfo.ownerUserName = row[13] ? row[13] : "";
        
    }
    return shareInfo;
}
bool ShareManager::idShareExpired(const std::string& expireTime){
    if(expireTime.empty()){
        return false;
    }
    return false;
}
std::string ShareManager::buildShareLink(const std::string& shareCode){
    return "/share/" + shareCode;
}

bool ShareManager::vaildatePublicAccess(){
    return true;
}
bool ShareManager::vaildateProtectedAccess(const std::string& extractCode, 
                            const std::string& dbExpireCode){
    return !extractCode.empty() && extractCode == dbExpireCode;
}

bool ShareManager::vaildateUserAccess(int currentUserId, int sharedWithId){
    return currentUserId > 0 && currentUserId == sharedWithId;
}

bool ShareManager::vaildateOwnerAccess(int currentUserId, int ownerId){
    return currentUserId > 0 && currentUserId == ownerId;
}