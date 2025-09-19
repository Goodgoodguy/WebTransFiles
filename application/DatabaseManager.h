#ifndef DATABASE_MANAGER_H
#define DATABASE_MANAGER_H

#include <mysql/mysql.h>
#include <string>
#include <memory>
#include "base/Logging.h"

/// @brief 异常基类，提供堆栈跟踪功能
class DatabaseManager
{
public:
    DatabaseManager( const std::string& dbHost = "localhost",
                     const std::string& dbUser = "root",
                     const std::string& dbPassword = "5822112",
                     const std::string& dbName = "file_manager",
                     unsigned int dbPort = 3306);
    
    /// @brief 析构函数
    ~DatabaseManager();
    
    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    bool init();

    void close();

    bool executeQuery(const std::string& query);

    MYSQL_RES* executeQueryWithResult(const std::string& query);

    std::string escapeString(const std::string& str);

    unsigned long long getLastInsertId();

    bool isConnected() const;

    std::string getLastError() const;



private:

    MYSQL* mysql;
    std::string dbHost;
    std::string dbUser;
    std::string dbPassword;
    std::string dbName;
    unsigned int dbPort;
    bool connected;

    // 数据库重连
    bool reconnect();
};

#endif 