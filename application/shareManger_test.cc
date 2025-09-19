#include "ShareManager.h"
#include "DatabaseManager.h"
#include "FileManager.h"
#include <iostream>
#include <cassert>

// 简单的测试函数
void testShareManager() {
    try {
        // 1. 初始化组件
        auto dbManager = std::make_shared<DatabaseManager>("localhost", "root", "password", "test_db", 3306);
        if (!dbManager->init()) {
            std::cerr << "Failed to initialize database" << std::endl;
            return;
        }
        
        auto fileManager = std::make_shared<FileManager>(dbManager, "test_uploads");
        auto shareManager = std::make_shared<ShareManager>(dbManager, fileManager);
        
        std::cout << "? ShareManager initialized successfully" << std::endl;

        // 2. 创建测试用户和文件
        std::string createUserQuery = "INSERT INTO users (username, password, email) VALUES ('testuser', 'hashedpass', 'test@example.com')";
        dbManager->executeQuery(createUserQuery);
        int userId = static_cast<int>(dbManager->getLastInsertId());
        
        // 创建一个测试文件记录
        std::string createFileQuery = "INSERT INTO files (filename, original_filename, file_size, file_type, user_id) VALUES "
                                    "('test_file_123', 'test.txt', 1024, 'text', " + std::to_string(userId) + ")";
        dbManager->executeQuery(createFileQuery);
        int fileId = static_cast<int>(dbManager->getLastInsertId());
        
        std::cout << "? Test user and file created" << std::endl;

        // 3. 测试创建公开分享
        auto result1 = shareManager->creatShare(fileId, userId, ShareType::PUBLIC);
        assert(result1.success);
        assert(result1.sharedType == ShareType::PUBLIC);
        assert(!result1.shareCode.empty());
        assert(result1.shareCode.length() == 32);
        
        std::cout << "? Public share created: " << result1.shareCode << std::endl;

        // 4. 测试创建受保护分享
        auto result2 = shareManager->creatShare(fileId, userId, ShareType::PROTECTED, 0, 24);
        assert(result2.success);
        assert(result2.sharedType == ShareType::PROTECTED);
        assert(!result2.extractCode.empty());
        assert(result2.extractCode.length() == 6);
        
        std::cout << "? Protected share created: " << result2.shareCode << ", extract: " << result2.extractCode << std::endl;

        // 5. 测试验证分享访问权限
        auto accessInfo1 = shareManager->validateShareAccess(result1.shareCode);
        assert(accessInfo1.hasAccess);
        assert(accessInfo1.shareInfo.sharedType == ShareType::PUBLIC);
        
        std::cout << "? Public share access validated" << std::endl;

        // 6. 测试受保护分享的提取码验证
        auto accessInfo2 = shareManager->validateShareAccess(result2.shareCode, result2.extractCode);
        assert(accessInfo2.hasAccess);
        
        // 错误的提取码应该失败
        auto accessInfo3 = shareManager->validateShareAccess(result2.shareCode, "WRONG1");
        assert(!accessInfo3.hasAccess);
        
        std::cout << "? Protected share access validated" << std::endl;

        // 7. 测试获取文件分享列表
        auto shares = shareManager->getFileShares(fileId);
        assert(shares.size() >= 2);  // 应该有至少2个分享
        
        std::cout << "? File shares retrieved: " << shares.size() << " shares found" << std::endl;

        // 8. 测试删除分享
        bool deleted = shareManager->deleteShare(result1.sharedId, userId);
        assert(deleted);
        
        std::cout << "? Share deleted successfully" << std::endl;

        // 9. 测试设置文件为私有（删除所有分享）
        auto result3 = shareManager->creatShare(fileId, userId, ShareType::PRIVATE);
        assert(result3.success);
        
        auto sharesAfterPrivate = shareManager->getFileShares(fileId);
        assert(sharesAfterPrivate.empty());
        
        std::cout << "? File set to private, all shares removed" << std::endl;

        // 10. 测试工具方法
        assert(ShareManager::shareTypeToString(ShareType::PUBLIC) == "public");
        assert(ShareManager::shareTypeToString(ShareType::PROTECTED) == "protected");
        assert(ShareManager::getShareType("public") == ShareType::PUBLIC);
        assert(ShareManager::getShareType("protected") == ShareType::PROTECTED);
        
        std::cout << "? Utility methods work correctly" << std::endl;

        // 清理测试数据
        dbManager->executeQuery("DELETE FROM file_shares WHERE file_id = " + std::to_string(fileId));
        dbManager->executeQuery("DELETE FROM files WHERE id = " + std::to_string(fileId));
        dbManager->executeQuery("DELETE FROM users WHERE id = " + std::to_string(userId));
        
        std::cout << "? Test data cleaned up" << std::endl;
        std::cout << "\n? All ShareManager tests passed!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "? Test failed: " << e.what() << std::endl;
    }
}

// 集成测试：测试完整的分享流程
void testShareWorkflow() {
    try {
        auto dbManager = std::make_shared<DatabaseManager>("localhost", "root", "password", "test_db", 3306);
        dbManager->init();
        
        auto fileManager = std::make_shared<FileManager>(dbManager, "test_uploads");
        auto shareManager = std::make_shared<ShareManager>(dbManager, fileManager);
        
        // 创建两个测试用户
        dbManager->executeQuery("INSERT INTO users (username, password, email) VALUES ('owner', 'pass1', 'owner@test.com')");
        int ownerId = static_cast<int>(dbManager->getLastInsertId());
        
        dbManager->executeQuery("INSERT INTO users (username, password, email) VALUES ('friend', 'pass2', 'friend@test.com')");
        int friendId = static_cast<int>(dbManager->getLastInsertId());
        
        // 创建测试文件
        dbManager->executeQuery("INSERT INTO files (filename, original_filename, file_size, file_type, user_id) VALUES "
                               "('workflow_test_file', 'document.pdf', 2048, 'pdf', " + std::to_string(ownerId) + ")");
        int fileId = static_cast<int>(dbManager->getLastInsertId());
        
        std::cout << "\n=== Testing Share Workflow ===" << std::endl;
        
        // 1. 所有者创建指定用户分享
        auto shareResult = shareManager->creatShare(fileId, ownerId, ShareType::USER, friendId, 48);
        assert(shareResult.success);
        std::cout << "? Owner shared file with friend" << std::endl;
        
        // 2. 朋友验证访问权限
        auto accessInfo = shareManager->validateShareAccess(shareResult.shareCode, "", friendId);
        assert(accessInfo.hasAccess);
        std::cout << "? Friend can access shared file" << std::endl;
        
        // 3. 陌生人无法访问
        auto strangerAccess = shareManager->validateShareAccess(shareResult.shareCode, "", 999);
        assert(!strangerAccess.hasAccess);
        std::cout << "? Stranger cannot access shared file" << std::endl;
        
        // 4. 朋友获取分享给自己的文件列表
        auto sharedFiles = shareManager->getSharesWithUser(friendId);
        assert(!sharedFiles.empty());
        std::cout << "? Friend can see shared files: " << sharedFiles.size() << " files" << std::endl;
        
        // 5. 所有者查看自己创建的分享
        auto myShares = shareManager->getUserShares(ownerId);
        assert(!myShares.empty());
        std::cout << "? Owner can see created shares: " << myShares.size() << " shares" << std::endl;
        
        // 清理
        dbManager->executeQuery("DELETE FROM file_shares WHERE file_id = " + std::to_string(fileId));
        dbManager->executeQuery("DELETE FROM files WHERE id = " + std::to_string(fileId));
        dbManager->executeQuery("DELETE FROM users WHERE id IN (" + std::to_string(ownerId) + "," + std::to_string(friendId) + ")");
        
        std::cout << "? Share workflow test completed successfully!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "? Workflow test failed: " << e.what() << std::endl;
    }
}

int main() {
    std::cout << "Starting ShareManager tests..." << std::endl;
    
    testShareManager();
    testShareWorkflow();
    
    return 0;
}