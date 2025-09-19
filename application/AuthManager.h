#ifndef AUTH_MANAGER_H
#define AUTH_MANAGER_H

#include "DatabaseManager.h"
#include <iostream>
#include <string>
#include <memory>
#include <nlohmann/json.hpp>
#include <random>


using json = nlohmann::json;

struct UserInfo{
    int id;
    std::string username;
    std::string email;

    UserInfo() : id(0){}
    UserInfo(int userid, std::string &userName, std::string& userEmail)
    : id(userid), username(userName), email(userEmail) {}
};

struct SessionInfo{
    std::string sessionId;
    int userid;
    std::string username;
    std::string expireTime;

    SessionInfo() : userid(0){}
    SessionInfo(std::string& sId, int userid, std::string &userName, std::string& expireTime)
    : sessionId(sId), userid(userid), username(userName), expireTime(expireTime) {}
};

/// @brief 用户认证类
class AuthManager 
{
public:
    AuthManager(std::shared_ptr<DatabaseManager> dbManager_);
    /// @brief 析构函数
    ~AuthManager() = default;
    
    struct RegisterResult{
        bool success;
        std::string message;
        int userId;

        RegisterResult(bool s = false, const std::string& msg = "", int uid = 0)
            : success(s), message(msg), userId(uid) {}
    };

    RegisterResult registerUser(const std::string& username, const std::string& password, const std::string& email = "");

    struct LoginResult{
        bool success;
        std::string message;
        std::string sessionId;
        UserInfo userInfo;

        LoginResult(bool s = false, const std::string& msg = "")
            : success(s), message(msg) {}
    };
    LoginResult loginUser(const std::string& username, const std::string& password);

    // 会话管理
    bool validateSession(const std::string& sessionId, UserInfo& userInfo);
    bool validateSession(const std::string& sessionId, int& userId, std::string& username);
    void endSession(const std::string& sessionId);
    void cleanExpiredSessions();

    // 用户查询
    std::vector<UserInfo> searchUser(const std::string& keyword, int excludeUserId = 0, int limit = 10);
    UserInfo getUserById(int userid);
    UserInfo getUserByUsername(const std::string& username);
    bool userExists(const std::string& username);

    // 密码相关
    bool changePassword(int userId, const std::string& oldPassword, const std::string& newPassword);
    bool resetPassword(int userId, const std::string& oldPassword);



private:
    std::shared_ptr<DatabaseManager> dbManager_;
    std::random_device rd_;
    std::mt19937 gen_;

    // 內部方法
    std::string generateSessionId();
    std::string hashedPassword(const std::string& password);
    bool saveSession(const std::string& sessionId, int userId, const std::string& username);
    void extendSession(const std::string& sessionId);  // 延长会话时间

    // 验证方法
    bool isVaildUsername(const std::string& username);
    bool isVaildPassword(const std::string& password);
    bool isVaildEmail(const std::string& email);
};

#endif 