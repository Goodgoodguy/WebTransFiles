#include "DatabaseManager.h"
#include <iostream>

DatabaseManager::DatabaseManager( const std::string& host,
                     const std::string& user,
                     const std::string& password,
                     const std::string& name,
                     unsigned int port)
    :mysql(nullptr)
    , dbHost(host)
    , dbUser(user)
    , dbPassword(password)
    , dbName(name)
    , dbPort(port)
    {

    }
    
    /// @brief 析构函数
DatabaseManager::~DatabaseManager(){
    close();
}

bool DatabaseManager::init() {
    mysql = mysql_init(nullptr);
    if (!mysql) {
        LOG_ERROR << "MySQL初始化失败";
        return false;
    }

    if (!mysql_real_connect(mysql, dbHost.c_str(), dbUser.c_str(), 
                            dbPassword.c_str(), dbName.c_str(), dbPort, nullptr, 0)) {
        LOG_ERROR << "连接到MySQL服务器失败: " << mysql_error(mysql);
        mysql_close(mysql);
        mysql = nullptr;
        return false;
    }

    // 设置字符集为utf8
    if (mysql_set_character_set(mysql, "utf8") != 0) {
        LOG_ERROR << "设置字符集失败: " << mysql_error(mysql);
        return false;
    }

    connected = true;
    LOG_INFO << "数据库连接成功";
    return true;
}

// 关闭数据库连接
void DatabaseManager::close() {
    if (mysql) {
        mysql_close(mysql);
        mysql = nullptr;
        connected = false;
        LOG_INFO << "数据库连接关闭";
    }
}

// 执行SQL查询
bool DatabaseManager::executeQuery(const std::string& query) {
    if (!mysql) {
        LOG_ERROR << "数据库未连接";
        return false;
    }

    if (mysql_query(mysql, query.c_str()) != 0) {
        LOG_ERROR << "执行查询失败: " << mysql_error(mysql);
        if(!reconnect()){
            return false;
        }
    
        if(mysql_query(mysql, query.c_str()) != 0){
            LOG_ERROR << "尝试重连，执行查询失败: " << mysql_error(mysql);
            return false;
        }
    }
    return true;
}

// 执行SQL查询并获取结果
MYSQL_RES* DatabaseManager::executeQueryWithResult(const std::string& query) {
    if (!executeQuery(query)) {
        return nullptr;
    }
    return mysql_store_result(mysql);
}

// 转义SQL字符串
std::string DatabaseManager::escapeString(const std::string& str) {
    if (!mysql) {
        return str;
    }
    
    char* escaped = new char[str.length() * 2 + 1];
    mysql_real_escape_string(mysql, escaped, str.c_str(), str.length());
    std::string result(escaped);
    delete[] escaped;
    
    return result;
}

unsigned long long DatabaseManager::getLastInsertId(){
    if (!mysql) {
        LOG_ERROR << "数据库未连接";
        return 0;
    }
    return mysql_insert_id(mysql);
}

bool DatabaseManager::reconnect(){
    LOG_WARN << "尝试重新连接...";
    close();
    return init();
}



bool DatabaseManager::isConnected() const{
    return connected && mysql != nullptr;
}

std::string DatabaseManager::getLastError() const{
    if(mysql){
        return std::string (mysql_error(mysql));
    }
    return "数据库未初始化";
}
