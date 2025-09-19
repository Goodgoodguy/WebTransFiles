#include "AuthManager.h"
#include "base/Logging.h"
#include <iomanip>
#include <regex>
#include <algorithm>

AuthManager::AuthManager(std::shared_ptr<DatabaseManager> dbManager)
    : dbManager_(dbManager), gen_(rd_())
{
    if(!dbManager_){
        throw std::runtime_error("DatabaseManager id null");
    }
}

AuthManager::RegisterResult AuthManager::registerUser(const std::string& username, const std::string& password, const std::string& email){
    
    LOG_INFO << "Handling register request";

    // 参数验证
    if(!isVaildUsername(username)){
        return RegisterResult(false, "用户名格式不正确（3-20个字符，只能包含字母、数字、下划线）");
    }
    if(!isVaildPassword(password)){
        return RegisterResult(false, "密码格式不正确（至少6个字符）");
    }
    if(!isVaildEmail(email)){
        return RegisterResult(false, "邮箱格式不正确");
    }

    // 检查用户名是否已存在
    if(userExists(username)){
        return RegisterResult(false, "用户名已存在");
    }

    // 哈希密码
    std::string hashPassword = hashedPassword(password);


    // 插入新用户
    std::string insertQuery = "INSERT INTO users (username, password, email) VALUES ('" +
                            dbManager_->escapeString(username) + "', '" +
                            dbManager_->escapeString(hashPassword) + "', " +
                            (email.empty() ? "NULL" : ("'" + dbManager_->escapeString(email) + "'")) + ")";
    
    if (!dbManager_->executeQuery(insertQuery)) {
        LOG_ERROR << "注册失败，请重试";
        return RegisterResult(false, "注册失败，请重试");
    }

    // 获取新用户ID
    int userId = static_cast<int>(dbManager_->getLastInsertId());

    LOG_INFO << "用户注册成功";
    return RegisterResult(true, "用户注册成功", userId);
}

AuthManager::LoginResult AuthManager::loginUser(const std::string& username, const std::string& password){

    LOG_INFO << "Handling login request";

    // 参数验证
    if (username.empty() || password.empty()) {
        return LoginResult(false, "用户名和密码不能为空");
    }

    // 哈希密码
    std::string hashPassword = hashedPassword(password);

    // 查询用户
    if(!dbManager_){
        LOG_ERROR << "数据库连接失败";
        return LoginResult(false, "数据库连接失败");
    }
    std::string query = "SELECT id, username FROM users WHERE username = '" +
                        dbManager_->escapeString(username) + "' AND password = '" +
                        dbManager_->escapeString(hashPassword) + "'";
    
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    if (!result || mysql_num_rows(result) == 0) {
        if (result) {
            mysql_free_result(result);
        }
        LOG_WARN << "用户名或密码错误" << username << " (用户名或密码错误)";
        return LoginResult(false, "用户名或密码错误");
    }

    MYSQL_ROW row = mysql_fetch_row(result);
    int userId = std::stoi(row[0]);
    std::string usernameFromDb = row[1];
    std::string email = row[2];
    mysql_free_result(result);

    // 创建会话
    std::string sessionId = generateSessionId();
    if(!saveSession(sessionId, userId, usernameFromDb)){
        LOG_ERROR << "创建会话失败" << username;
        return LoginResult(true, "登录失败，请稍后重试");
    }

    LOG_INFO << "登录成功" << username;
    
    LoginResult loginresult(true, "登录成功");
    loginresult.sessionId = sessionId;
    loginresult.userInfo = UserInfo(userId, usernameFromDb, email);

    return loginresult;
}

// 会话管理
bool AuthManager::validateSession(const std::string& sessionId, UserInfo& userInfo){

    if (sessionId.empty()) {
        LOG_WARN << "sessionId is empty";
        return false;
    }
    
    std::string query = "SELECT user_id, username FROM sessions WHERE session_id = '" +
                        dbManager_->escapeString(sessionId) + "' AND expire_time > NOW()";
    
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    if (!result || mysql_num_rows(result) == 0) {
        if (result) {
            mysql_free_result(result);
        }
        LOG_WARN << "会话验证失败" << sessionId;
        return false;
    }
    
    MYSQL_ROW row = mysql_fetch_row(result);
    userInfo.id = std::stoi(row[0]);
    userInfo.username = row[1];
    mysql_free_result(result);
    
    // 更新会话过期时间
    extendSession(sessionId);

    LOG_DEBUG << "会话验证成功: " << sessionId << ", 用户: " << userInfo.username;
    return true;
}

bool AuthManager::validateSession(const std::string& sessionId, int& userId, std::string& username){

    UserInfo userInfo;
    if(validateSession(sessionId, userInfo)){
        userId = userInfo.id;
        username = userInfo.username;
        return true;
    }
    return false;
}

void AuthManager::endSession(const std::string& sessionId){
    if (sessionId.empty()) {
        return;
    }
    
    std::string query = "DELETE FROM sessions WHERE session_id = '" +
                        dbManager_->escapeString(sessionId) + "'";
    
    dbManager_->executeQuery(query);
}

void AuthManager::cleanExpiredSessions(){
    
    std::string query = "DELETE FROM sessions WHERE expire_time <= NOW()";
    if(dbManager_->executeQuery(query)){
        LOG_INFO << "过期会话已清理";
        return ;
    }
}

// 用户查询
std::vector<UserInfo> AuthManager::searchUser(const std::string& keyword, int excludeUserId, int limit){
    std::vector<UserInfo> users;

    if(!keyword.empty()){
        return users;
    }

    std::string query = "SELECT id, username, email FROM users WHERE username LIKE ? AND id != '" +
                        std::to_string(excludeUserId) +
                        "' LIMIT '" + 
                        std::to_string(limit) +
                        "'";
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    if(!result){
        LOG_ERROR << "查询用户失败: " << dbManager_->getLastError();
        return users;
    }

    MYSQL_ROW row;
    while ((row = mysql_fetch_row(result)) != nullptr)
    {
        UserInfo user;
        user.id = std::stoi(row[0]);
        user.username = row[1];
        user.email = row[2];
        users.push_back(user);
    }
    mysql_free_result(result);
    LOG_INFO << "搜索用户结果: 关键词=" << keyword << ", 找到" << users.size() << "个用户";
    return users;
}
UserInfo AuthManager::getUserById(int userid){

    std::string query = "SELECT id, username, email FROM users WHERE id = '" +
                        std::to_string(userid) +
                         "'";
    
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    if (!result || mysql_num_rows(result) == 0) {
        if (result) {
            mysql_free_result(result);
        }
        LOG_WARN << "用户id查询失败" << userid;
        return UserInfo();
    }

    UserInfo userInfo;
    MYSQL_ROW row = mysql_fetch_row(result);
    userInfo.id = std::stoi(row[0]);
    userInfo.username = row[1];
    userInfo.email = row[2];
    mysql_free_result(result);

    return userInfo;
}
UserInfo AuthManager::getUserByUsername(const std::string& username){
    std::string query = "SELECT id, username, email FROM users WHERE username = '" +
                        dbManager_->escapeString(username) +
                         "'";
    
    MYSQL_RES* result = dbManager_->executeQueryWithResult(query);
    
    if (!result || mysql_num_rows(result) == 0) {
        if (result) {
            mysql_free_result(result);
        }
        LOG_WARN << "用户名查询失败" << username;
        return UserInfo();
    }

    UserInfo userInfo;
    MYSQL_ROW row = mysql_fetch_row(result);
    userInfo.id = std::stoi(row[0]);
    userInfo.username = row[1];
    userInfo.email = row[2];
    mysql_free_result(result);

    return userInfo;
}

// 检查用户名是否已存在
bool AuthManager::userExists(const std::string& username){
    std::string checkQuery = "SELECT 1 FROM users WHERE username = '" + 
                            dbManager_->escapeString(username) + "'";
    
    // auto result = dbManager_->executeQueryWithResult(checkQuery);
    MYSQL_RES* result = dbManager_->executeQueryWithResult(checkQuery);
    // 是否需要??
    bool exists;
    if (result) {
        exists = mysql_num_rows(result) > 0;
        mysql_free_result(result);
    }
    return exists;
}

// 密码相关
bool AuthManager::changePassword(int userId, const std::string& oldPassword, const std::string& newPassword){
    
    if(!isVaildPassword(newPassword)){
        LOG_WARN << "新密码格式不正确, 用户ID: " << userId;
        return false;
    }

    // 验证旧密码
    std::string oldHashedPassword = hashedPassword(oldPassword);
    std::string checkQuery = "SELECT 1 FROM users WHERE id = '" + 
                            std::to_string(userId) +
                            "' AND password = '" +
                            dbManager_->escapeString(oldHashedPassword) +
                            "'";

    MYSQL_RES* result = dbManager_->executeQueryWithResult(checkQuery);
    if (!result || mysql_num_rows(result) == 0) {
        if (result) {
            mysql_free_result(result);
        }
        LOG_WARN << "用户旧密码验证错误, 用户ID: " << userId;
        return false;
    }

    std::string newHashedPassword = hashedPassword(newPassword);
    checkQuery = "UPDATE users SET password = '" + 
                    dbManager_->escapeString(newPassword) +
                    "' WHERE id = '" +
                    std::to_string(userId) +
                    "'";


    if(dbManager_->executeQuery(checkQuery)){
        LOG_INFO <<  "用户密码修改成功, 用户ID: " << userId;
        return true;
    }

    LOG_INFO <<  "用户密码修改失败, 用户ID: " << userId;
    return false;                           
}
bool AuthManager::resetPassword(int userId, const std::string& newPassword){
    
    if(!isVaildPassword(newPassword)){
        LOG_WARN << "新密码格式不正确, 用户ID: " << userId;
        return false;
    }

    // 验证旧密码
    std::string newHashedPassword = hashedPassword(newPassword);
    std::string checkQuery = "UPDATE users SET password = '" + 
                            dbManager_->escapeString(newHashedPassword) +
                            "' WHERE id = '" +
                            std::to_string(userId) +
                            "'";
    if(dbManager_->executeQuery(checkQuery)){
        LOG_INFO <<  "用户密码重置, 用户ID: " << userId;
        return true;
    }

    LOG_INFO <<  "用户密码重置失败, 用户ID: " << userId;
    return false;    
}

// 內部方法
// 生成会话ID
std::string AuthManager::generateSessionId(){
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 35);
    
    const char* chars = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::string sessionId;
    sessionId.reserve(32);
    
    for (int i = 0; i < 32; ++i) {
        sessionId += chars[dis(gen)];
    }
    
    return sessionId;
}
std::string AuthManager::hashedPassword(const std::string& password){
    // 哈希实现
    std::hash<std::string> hasher;
    auto hash = hasher(password + "salt_key_2025");

    std::stringstream ss;
    ss << std::hex << hash;
    return ss.str();
}
bool AuthManager::saveSession(const std::string& sessionId, int userId, const std::string& username){
    std::string query = "INSERT INTO sessions (session_id, user_id, username, expire_time) VALUES ('" +
                        dbManager_->escapeString(sessionId) + "', " +
                        std::to_string(userId) + ", '" +
                        dbManager_->escapeString(username) + "', " +
                        "DATE_ADD(NOW(), INTERVAL 30 MINUTE))";
    
    return dbManager_->executeQuery(query);
}

// 延长会话时间
void AuthManager::extendSession(const std::string& sessionId){
    std::string query = "UPDATE sessions SET expire_time = DATE_ADD(NOW(), INTERVAL 30 MINUTE) WHERE session_id = '" +
    dbManager_->escapeString(sessionId) + "'";

    // 执行更新语句
    dbManager_->executeQuery(query);
}

// 验证用户名长度
bool AuthManager::isVaildUsername(const std::string& username){
    if(username.size() < 3 || username.size() > 20){
        return false;
    }

    std::regex usernameRegex("^[a-zA-Z0-9_]+$");  // 允许大小写字母数字下划线
    return std::regex_match(username, usernameRegex);
}
// 验证用户名长度
bool AuthManager::isVaildPassword(const std::string& password){
    return password.size() >= 6;
}
bool AuthManager::isVaildEmail(const std::string& email){
    if(email.empty()){
        return true;
    }

    std::regex emailRegex(R"([a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,})");
    return std::regex_match(email, emailRegex);
}