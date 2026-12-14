#pragma once

#include <QList>
#include "Domain/AppError.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/SubjectAccess.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief 学习主题用例编排（A04）。UI 只经此层访问数据（ARCHITECTURE：UI 不直接
 * 访问数据库）。
 *
 * 分层说明：当前直接依赖 Infrastructure 的 SubjectRepository 具体类；
 * 出现第二个实现（测试 mock / 远端）时再按 ARCHITECTURE §4 抽取 Domain 接口，
 * 避免过早抽象（ENGINEERING_RULES §1）。
 *
 * 产品规则（PRD §5 + A04 验收）：
 *  - 名称必填（去首尾空白后非空），长度 ≤ 60 字符；
 *  - 重名拒绝（精确匹配，大小写敏感）；
 *  - 暂停/归档为状态转换，删除为物理删除（级联子数据，UI 必须先展示影响）。
 */
class SubjectService
{
public:
    explicit SubjectService(infra::Database &db);

    domain::AppError create(const QString &name, const QString &keyword,
                            const QString &description, qint64 *outId);

    /// 编辑名称/关键词/描述（不改状态）。
    domain::AppError edit(qint64 id, const QString &name, const QString &keyword,
                          const QString &description);

    domain::AppError pause(qint64 id);
    domain::AppError archive(qint64 id);
    domain::AppError resume(qint64 id); ///< paused/archived → active

    /// 物理删除（级联资料/知识点等子数据）。仅应在 UI 展示 deletionImpact 并确认后调用。
    domain::AppError remove(qint64 id);

    domain::AppError list(QList<domain::Subject> *out);
    domain::AppError list(int *count, QList<domain::Subject> *out); ///< 便捷重载
    domain::AppError findById(qint64 id, domain::Subject *out);

    /// 删除影响评估（资源数、知识点数），供删除确认对话框展示。
    domain::AppError deletionImpact(qint64 id, int *resourceCount, int *knowledgeCount);

    // ---- C00：当前主题（跨会话持久化，存 user_settings） ----

    /// 当前主题 id；从未设置或主题已被删除时返回 0（调用方据此回落到第一个可用主题）。
    domain::AppError currentSubject(qint64 *out);

    /// 切换当前主题：主题必须存在；删除当前主题后本设置自动失效。
    domain::AppError setCurrentSubject(qint64 subjectId);

    static QString currentSubjectKey();

private:
    domain::AppError validate(const QString &name, qint64 excludeId);

    // 注意：不要重新加回 `infra::Database &m_db` —— 当前主题走 m_access，
    // 成员若只出现在构造初始化列表，Apple clang 会报 -Wunused-private-field（0-warning 门禁会拦）。
    infra::SubjectRepository m_repo;
    infra::SubjectAccess m_access;
};

} // namespace application
} // namespace kf
