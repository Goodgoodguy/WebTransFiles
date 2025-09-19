#ifndef SHARE_MANAGER_H
#define SHARE_MANAGER_H

#include "DatabaseManager.h"
#include "FileManager.h"
#include <string>
#include <memory>
#include <fstream>
#include <random>
#include <experimental/filesystem>

enum class ShareType{
    PRIVATE,  // 私有文件
    PUBLIC,  // 公开
    PROTECTED,  // 受保护：需要提取码
    USER  // 分享给指定用户
};

struct ShareInfo
{
    int id;
    int fileId;
    int ownerId;
    int sharedWithId;
    ShareType sharedType;
    std::string shareCode;
    std::string expireTime;
    std::string createdAt;
    std::string extractCode;

    std::string fileName;
    std::string originalFilename;
    uintmax_t fileSize;
    std::string fileType;
    std::string ownerUserName;
    
    ShareInfo() : id(0), fileId(0), ownerId(0), sharedWithId(0),
            sharedType(ShareType::PRIVATE), fileSize(0) {}
};

struct ShareAccessInfo
{
    bool hasAccess;
    std::string message;
    ShareInfo shareInfo;
    std::string downloadUrl;

    ShareAccessInfo(bool access = false, const std::string& msg = "")
    : hasAccess(access), message(msg) {}
};

class ShareManager{
public:
    ShareManager(std::shared_ptr<DatabaseManager> dbManager_, std::shared_ptr<FileManager> fileManager_);
    ~ShareManager() = default;
    

    struct ShareResult
    {
        bool success;
        std::string message;
        int sharedId;
        ShareType sharedType;
        std::string shareCode;
        std::string extractCode;
        std::string shareLink;
        
        ShareResult(bool s = false, const std::string& msg = "")
             : success(s), message(msg), sharedId(0), sharedType(ShareType::PRIVATE) {}
    };

    // 分享管理
    ShareResult creatShare(int fileId, int ownerId, ShareType sharedType, int sharedWithId = 0, int epireHours = 0);
    bool deleteShare(int shareId, int ownerId);
    bool deleteAllFileShares(int shareId, int ownerId);

    // 分享访问
    ShareAccessInfo validateShareAccess(const std::string& shareCode, const std::string& extractCode = "",
                                    int currentUserId = 0);
    ShareInfo getShareInfo(const std::string& shareCode);

    // 分享查询
    std::vector<ShareInfo> getFileShares(int fileId);
    std::vector<ShareInfo> getUserShares(int userId);
    std::vector<ShareInfo> getSharesWithUser(int userId);
                                    
    // 权限检查
    bool hasDownloadPermission(const std::string& filename,
                               const std::string& shareCode = "",
                               const std::string& extractCode = "",
                               int  currentUserId = 0);
    // 工具方法
    static std::string shareTypeToString(ShareType sharedType);
    static ShareType getShareType(const std::string& typeStr);

private:
    std::shared_ptr<DatabaseManager> dbManager_;
    std::shared_ptr<FileManager> fileManager_;
    std::random_device rd_;
    std::mt19937 gen_;

    std::string generateShareCode();
    std::string generateExtractCode();

    ShareInfo buildShareInfoFromRow(MYSQL_ROW row, int numFileids);
    bool idShareExpired(const std::string& expireTime);
    std::string buildShareLink(const std::string& shareCode);

    bool vaildatePublicAccess();
    bool vaildateProtectedAccess(const std::string& extractCode, 
                                const std::string& dbExpireCode);
    bool vaildateUserAccess(int currentUserId, int sharedWithId);
    bool vaildateOwnerAccess(int currentUserId, int ownerId);
};

#endif // SHARE_MANAGER_H
