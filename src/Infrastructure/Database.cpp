#include "Database.h"

#include "Domain/AppPaths.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>

#include <atomic>

namespace kf
{
namespace infra
{

namespace
{

/// FIX-05 F-45：线程私有连接的**归属线程**登记。
///
/// 旧实现只按连接名判断「是否已存在」，于是主线程 close() 时
/// releaseAllThreadConnections() 会遍历到工作线程建立的连接并对它调用
/// isOpen() / close()——Qt 明确禁止跨线程操作 QSqlDatabase（运行期报
/// "requested database does not belong to the calling thread"），并发时还可能
/// 拿到已失效的句柄。这里给每条连接记录归属线程，只有归属者才能复用它或回收它。
QMutex &connectionOwnerMutex()
{
    static QMutex mutex;
    return mutex;
}

QHash<QString, Qt::HANDLE> &connectionOwners()
{
    static QHash<QString, Qt::HANDLE> owners;
    return owners;
}

void rememberConnectionOwner(const QString &name)
{
    QMutexLocker locker(&connectionOwnerMutex());
    connectionOwners().insert(name, QThread::currentThreadId());
}

void forgetConnectionOwner(const QString &name)
{
    QMutexLocker locker(&connectionOwnerMutex());
    connectionOwners().remove(name);
}

bool connectionOwnedByCurrentThread(const QString &name)
{
    QMutexLocker locker(&connectionOwnerMutex());
    const auto it = connectionOwners().constFind(name);
    return it == connectionOwners().constEnd() ? false
                                              : it.value() == QThread::currentThreadId();
}

/// FIX-05 F-45：本线程建立过的连接名（按建立顺序），供任务收尾时回收。
///
/// 刻意**不**用 thread_local 对象析构来兜底回收：主线程退出时 Qt 的 SQL 驱动
/// 注册表可能已先销毁，析构里再碰 QSqlDatabase 会偶发段错误（实测 1/3 概率）。
/// 因此由真正知道「这段工作结束」的调用方显式回收（如采集 Job 的线程收尾）。
QStringList &threadLocalConnectionNames()
{
    static thread_local QStringList names;
    return names;
}

void forgetThreadLocalConnectionName(const QString &name)
{
    threadLocalConnectionNames().removeAll(name);
}

/// FIX-02 F-08：全局自增实例 ID。
/// 每次 open() 取一个新值并写进连接名：换库 / 重开必然换名，
/// 线程私有连接不可能命中上一次打开留下的旧库连接。
quint64 nextInstanceId()
{
    static std::atomic<quint64> counter{0};
    return counter.fetch_add(1) + 1;
}

// ---- v1 初始迁移（ARCHITECTURE §6 具体化）----
// 约定：外键全部显式 ON DELETE 行为；CHECK 约束承载枚举合法性；常用查询建索引。
const char *const kMigrationV1[] = {
    R"(CREATE TABLE subjects (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        name TEXT NOT NULL,
        keyword TEXT NOT NULL DEFAULT '',
        description TEXT NOT NULL DEFAULT '',
        status TEXT NOT NULL DEFAULT 'active'
            CHECK (status IN ('active','paused','archived')),
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",

    R"(CREATE UNIQUE INDEX idx_subjects_name ON subjects(name))",

    R"(CREATE TABLE resources (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        title TEXT NOT NULL,
        url TEXT NOT NULL,
        source_name TEXT NOT NULL DEFAULT '',
        author TEXT NOT NULL DEFAULT '',
        published_at TEXT,
        fetched_at TEXT NOT NULL,
        content TEXT NOT NULL DEFAULT '',
        content_hash TEXT NOT NULL DEFAULT '',
        language TEXT NOT NULL DEFAULT '',
        status TEXT NOT NULL DEFAULT 'raw'
            CHECK (status IN ('raw','cleaned','pending_review','confirmed','deprecated','failed')),
        error_message TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",

    R"(CREATE INDEX idx_resources_subject ON resources(subject_id))",
    R"(CREATE INDEX idx_resources_hash ON resources(subject_id, content_hash))",

    R"(CREATE TABLE resource_segments (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        resource_id INTEGER NOT NULL REFERENCES resources(id) ON DELETE CASCADE,
        segment_index INTEGER NOT NULL,
        heading TEXT NOT NULL DEFAULT '',
        content TEXT NOT NULL,
        start_offset INTEGER,
        end_offset INTEGER,
        page_number INTEGER))",

    R"(CREATE INDEX idx_segments_resource ON resource_segments(resource_id))",

    R"(CREATE TABLE knowledge_points (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        parent_id INTEGER REFERENCES knowledge_points(id) ON DELETE CASCADE,
        name TEXT NOT NULL,
        description TEXT NOT NULL DEFAULT '',
        content TEXT NOT NULL DEFAULT '',
        difficulty INTEGER NOT NULL DEFAULT 2 CHECK (difficulty BETWEEN 1 AND 5),
        estimated_minutes INTEGER NOT NULL DEFAULT 20,
        importance INTEGER NOT NULL DEFAULT 2 CHECK (importance BETWEEN 1 AND 3),
        review_status TEXT NOT NULL DEFAULT 'candidate'
            CHECK (review_status IN ('candidate','confirmed','merged','archived')),
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",

    R"(CREATE INDEX idx_kp_subject ON knowledge_points(subject_id))",
    R"(CREATE INDEX idx_kp_parent ON knowledge_points(parent_id))",

    R"(CREATE TABLE knowledge_sources (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        resource_id INTEGER REFERENCES resources(id) ON DELETE SET NULL,
        segment_id INTEGER REFERENCES resource_segments(id) ON DELETE SET NULL,
        evidence_text TEXT NOT NULL DEFAULT '',
        evidence_start INTEGER,
        evidence_end INTEGER,
        relation_type TEXT NOT NULL DEFAULT 'evidence'))",

    R"(CREATE INDEX idx_ksource_kp ON knowledge_sources(knowledge_id))",

    R"(CREATE TABLE knowledge_relations (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        source_knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        target_knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        relation_type TEXT NOT NULL,
        confidence REAL NOT NULL DEFAULT 0,
        source_type TEXT NOT NULL DEFAULT 'auto'
            CHECK (source_type IN ('auto','rule','user')),
        review_status TEXT NOT NULL DEFAULT 'pending'
            CHECK (review_status IN ('pending','confirmed','rejected'))))",

    R"(CREATE UNIQUE INDEX idx_krel_triple ON knowledge_relations
        (source_knowledge_id, target_knowledge_id, relation_type))",

    R"(CREATE TABLE study_plans (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        start_date TEXT NOT NULL,
        end_date TEXT NOT NULL,
        daily_minutes INTEGER NOT NULL,
        review_ratio REAL NOT NULL DEFAULT 0.3,
        status TEXT NOT NULL DEFAULT 'active'
            CHECK (status IN ('active','finished','cancelled')),
        created_at TEXT NOT NULL))",

    R"(CREATE INDEX idx_plans_subject ON study_plans(subject_id))",

    R"(CREATE TABLE daily_tasks (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        plan_id INTEGER NOT NULL REFERENCES study_plans(id) ON DELETE CASCADE,
        date TEXT NOT NULL,
        task_type TEXT NOT NULL CHECK (task_type IN ('new','review','quiz')),
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE CASCADE,
        estimated_minutes INTEGER NOT NULL DEFAULT 15,
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','in_progress','completed','skipped')),
        sort_order INTEGER NOT NULL DEFAULT 0,
        locked_by_user INTEGER NOT NULL DEFAULT 0))",

    R"(CREATE INDEX idx_tasks_plan_date ON daily_tasks(plan_id, date))",
    R"(CREATE INDEX idx_tasks_status ON daily_tasks(status))",

    R"(CREATE TABLE questions (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE CASCADE,
        question_type TEXT NOT NULL
            CHECK (question_type IN ('single','multiple','judge','blank')),
        content TEXT NOT NULL,
        answer_data TEXT NOT NULL,
        explanation TEXT NOT NULL DEFAULT '',
        difficulty INTEGER NOT NULL DEFAULT 2 CHECK (difficulty BETWEEN 1 AND 5),
        source_id INTEGER REFERENCES knowledge_sources(id) ON DELETE SET NULL,
        verification_status TEXT NOT NULL DEFAULT 'draft'
            CHECK (verification_status IN ('draft','pending_review','verified','disabled')),
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",

    R"(CREATE INDEX idx_questions_subject ON questions(subject_id))",
    R"(CREATE INDEX idx_questions_kp ON questions(knowledge_id))",

    R"(CREATE TABLE question_records (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        question_id INTEGER NOT NULL REFERENCES questions(id) ON DELETE CASCADE,
        session_id TEXT NOT NULL DEFAULT '',
        user_answer TEXT NOT NULL DEFAULT '',
        is_correct INTEGER NOT NULL CHECK (is_correct IN (0,1)),
        duration_seconds INTEGER NOT NULL DEFAULT 0,
        answered_at TEXT NOT NULL))",

    R"(CREATE INDEX idx_qrecords_question ON question_records(question_id))",
    R"(CREATE INDEX idx_qrecords_time ON question_records(answered_at))",

    R"(CREATE TABLE study_records (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        task_id INTEGER REFERENCES daily_tasks(id) ON DELETE SET NULL,
        started_at TEXT NOT NULL,
        completed_at TEXT,
        duration_seconds INTEGER NOT NULL DEFAULT 0,
        result TEXT NOT NULL DEFAULT ''))",

    R"(CREATE INDEX idx_srecords_kp ON study_records(knowledge_id))",
    R"(CREATE INDEX idx_srecords_start ON study_records(started_at))",

    R"(CREATE TABLE review_records (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        quality INTEGER NOT NULL CHECK (quality BETWEEN 0 AND 5),
        previous_interval INTEGER NOT NULL DEFAULT 0,
        next_interval INTEGER NOT NULL DEFAULT 0,
        ease_factor REAL NOT NULL DEFAULT 2.5,
        reviewed_at TEXT NOT NULL,
        algorithm_version TEXT NOT NULL))",

    R"(CREATE INDEX idx_rrecords_kp_time ON review_records(knowledge_id, reviewed_at))",

    R"(CREATE TABLE user_settings (
        key TEXT PRIMARY KEY,
        value TEXT NOT NULL))",
};

// ---- v2 迁移（A07）：知识点承载算法元数据与评分，证据承载权重 ----
// 依据 ARCHITECTURE §9「所有算法输出至少记录：算法名称、版本、参数、输出分数/置信度、
// 证据和人工确认状态」，v1 的 knowledge_points / knowledge_sources 缺少这些列。
const char *const kMigrationV2[] = {
    R"(ALTER TABLE knowledge_points ADD COLUMN keywords TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_points ADD COLUMN algorithm TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_points ADD COLUMN algorithm_version TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_points ADD COLUMN score REAL NOT NULL DEFAULT 0)",
    R"(ALTER TABLE knowledge_points ADD COLUMN confidence REAL NOT NULL DEFAULT 0)",
    R"(ALTER TABLE knowledge_points ADD COLUMN source_type TEXT NOT NULL DEFAULT 'auto'
            CHECK (source_type IN ('auto','rule','user')))",
    R"(ALTER TABLE knowledge_sources ADD COLUMN weight REAL NOT NULL DEFAULT 0)",
    R"(ALTER TABLE knowledge_sources ADD COLUMN algorithm TEXT NOT NULL DEFAULT '')",
};

// ---- v3 迁移（A08）：知识树人工整理所需的同级排序与合并去向 ----
const char *const kMigrationV3[] = {
    R"(ALTER TABLE knowledge_points ADD COLUMN sort_order INTEGER NOT NULL DEFAULT 0)",
    R"(ALTER TABLE knowledge_points ADD COLUMN merged_into_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL)",
    R"(CREATE INDEX idx_kp_order ON knowledge_points(subject_id, parent_id, sort_order))",
};

// ---- v4 迁移（B01）：重复候选审核与合并历史 ----
// suggested/confirmed/rejected 区分「可能重复」与用户结论；merged 行保留合并去向，
// 与 knowledge_points.merged_into_id 共同构成可追溯历史。算法元数据必须落库（ARCHITECTURE §9）。
const char *const kMigrationV4[] = {
    R"(CREATE TABLE knowledge_duplicates (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        source_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        target_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        score REAL NOT NULL,
        reason TEXT NOT NULL DEFAULT '',
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        status TEXT NOT NULL DEFAULT 'suggested'
            CHECK (status IN ('suggested','confirmed','rejected','merged')),
        merged_into_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        created_at TEXT NOT NULL,
        reviewed_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE UNIQUE INDEX idx_kdup_pair ON knowledge_duplicates(source_id, target_id))",
    R"(CREATE INDEX idx_kdup_subject_status ON knowledge_duplicates(subject_id, status))",
};

// ---- v5 迁移（FIX-01 批次）：学习计划用户设置持久化 + 人工审核痕迹 ----
// 1) study_plans：把用户的每周学习日 / 是否允许周末 / 每日新知识点上限落库。
//    旧实现这三个设置无处存放，计划第一次生成后即丢失，regenerate 只能硬编码
//    {1..5} / allowWeekend=false 覆盖用户配置。
// 2) knowledge_points：新增 reviewed_at / reviewed_by 记录人工审核痕迹；
//    人工确认由 review_status='confirmed' 表达，**不得**改写算法给出的
//    score / confidence（ARCHITECTURE §9：算法输出不得被人工动作伪装）。
const char *const kMigrationV5[] = {
    R"(ALTER TABLE study_plans ADD COLUMN allowed_weekdays TEXT NOT NULL DEFAULT '1,2,3,4,5')",
    R"(ALTER TABLE study_plans ADD COLUMN allow_weekend INTEGER NOT NULL DEFAULT 0)",
    R"(ALTER TABLE study_plans ADD COLUMN max_new_per_day INTEGER NOT NULL DEFAULT 0)",
    R"(ALTER TABLE knowledge_points ADD COLUMN reviewed_at TEXT)",
    R"(ALTER TABLE knowledge_points ADD COLUMN reviewed_by TEXT)",
};

// ---- v6 迁移（FIX-03 批次，F-19）：resources 去重 + 并发唯一约束 ----
// 旧实现 save() 是「先查后插」三步无事务、无唯一索引，并发下会产生重复资料。
// 1) 先清理历史重复：同主题同 URL 只保留 id 最小的一行；同主题同非空 content_hash
//    只保留 id 最小的一行（空 hash 不参与去重，因为空串不代表相同内容）。
// 2) 建立唯一索引，让数据库成为并发去重的最终裁判；save() 改事务内插入 + 冲突映射
//    AlreadyExists（见 ResourceRepository::save）。级联删除由外键 ON DELETE CASCADE 处理。
const char *const kMigrationV6[] = {
    R"(DELETE FROM resources WHERE id NOT IN
        (SELECT MIN(id) FROM resources GROUP BY subject_id, url))",
    R"(DELETE FROM resources WHERE content_hash <> '' AND id NOT IN
        (SELECT MIN(id) FROM resources WHERE content_hash <> ''
         GROUP BY subject_id, content_hash))",
    // IF NOT EXISTS：降级测试把库退回旧版本时不会删除这些索引，重放迁移必须幂等。
    R"(CREATE UNIQUE INDEX IF NOT EXISTS idx_resources_subject_url ON resources(subject_id, url))",
    R"(CREATE UNIQUE INDEX IF NOT EXISTS idx_resources_subject_hash ON resources(subject_id, content_hash)
        WHERE content_hash <> '')",
};

// ---- v7 迁移（B02 批次）：知识点分类/聚类建议 ----
// 表语义与 B01 的 knowledge_duplicates 对齐：
//  - 一条建议 = 「把 knowledge_id 挂到 suggested_parent_id 之下」；
//  - status 只有 suggested/confirmed/rejected：不存在 merged，
//    因为分类不消费知识点，合并语义属于 B01；
//  - UNIQUE(subject_id, knowledge_id)：同一知识点只保留一条建议，重跑时更新；
//    confirmed/rejected 的行由仓储的 UPDATE ... WHERE status='suggested' 保护，
//    用户的结论不会被下一次算法运行改写。
const char *const kMigrationV7[] = {
    R"(CREATE TABLE IF NOT EXISTS knowledge_classifications (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        suggested_parent_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        cluster_key TEXT NOT NULL DEFAULT '',
        confidence REAL NOT NULL DEFAULT 0,
        reason TEXT NOT NULL DEFAULT '',
        evidence TEXT NOT NULL DEFAULT '',
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        status TEXT NOT NULL DEFAULT 'suggested'
            CHECK (status IN ('suggested','confirmed','rejected')),
        created_at TEXT NOT NULL DEFAULT '',
        decided_at TEXT NOT NULL DEFAULT '',
        UNIQUE (subject_id, knowledge_id)))",
    R"(CREATE INDEX IF NOT EXISTS idx_kcls_subject_status
        ON knowledge_classifications(subject_id, status))",
    R"(CREATE INDEX IF NOT EXISTS idx_kcls_parent
        ON knowledge_classifications(suggested_parent_id))",
};

// ---- v8 迁移（B03 批次）：知识关系抽取的可解释证据 ----
// v1 建表时 knowledge_relations 只有「类型 + 置信度 + 审核状态」，
// 无法回答「为什么认为 A 是 B 的前置」，也无法追溯线索词。
// 1) 加列：reason（可读依据）、algorithm/algorithm_version（算法版本）、
//    created_at/reviewed_at（时间线）；
// 2) 新表 relation_evidence：一条关系多条证据，记录资料/片段/原文/偏移/命中线索。
//    这是「每条自动关系必须有证据、来源」的落地方式，而非把证据压进一个字符串。
const char *const kMigrationV8[] = {
    R"(ALTER TABLE knowledge_relations ADD COLUMN reason TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_relations ADD COLUMN algorithm TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_relations ADD COLUMN algorithm_version TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_relations ADD COLUMN created_at TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE knowledge_relations ADD COLUMN reviewed_at TEXT NOT NULL DEFAULT '')",
    R"(CREATE TABLE IF NOT EXISTS relation_evidence (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        relation_id INTEGER NOT NULL REFERENCES knowledge_relations(id) ON DELETE CASCADE,
        resource_id INTEGER REFERENCES resources(id) ON DELETE CASCADE,
        segment_id INTEGER REFERENCES resource_segments(id) ON DELETE CASCADE,
        evidence_text TEXT NOT NULL DEFAULT '',
        evidence_start INTEGER NOT NULL DEFAULT -1,
        evidence_end INTEGER NOT NULL DEFAULT -1,
        cue TEXT NOT NULL DEFAULT '',
        weight REAL NOT NULL DEFAULT 0))",
    R"(CREATE INDEX IF NOT EXISTS idx_relev_relation
        ON relation_evidence(relation_id))",
};

// ---- v9 迁移（B05 批次）：难度/工作量评估 ----
// 1) 算法值与人工值**分开存**：算法列由重跑刷新，user_* 只由用户写入；
//    这样「算法说 3 级 25 分钟，人改成 4 级 40 分钟」可同时追溯，而不是互相覆盖。
// 2) breakdown/data_gaps 用文本存（JSON/分号），审计与界面都能解释「为什么这么估」。
// 3) UNIQUE(knowledge_id)：一个知识点只保留一条评估，重跑是更新不是堆行。
const char *const kMigrationV9[] = {
    R"(CREATE TABLE IF NOT EXISTS knowledge_effort_estimates (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER NOT NULL UNIQUE REFERENCES knowledge_points(id) ON DELETE CASCADE,
        text_length INTEGER NOT NULL DEFAULT 0,
        keyword_count INTEGER NOT NULL DEFAULT 0,
        evidence_count INTEGER NOT NULL DEFAULT 0,
        prerequisite_count INTEGER NOT NULL DEFAULT 0,
        child_count INTEGER NOT NULL DEFAULT 0,
        question_count INTEGER NOT NULL DEFAULT 0,
        feature_score REAL NOT NULL DEFAULT 0,
        algorithm_difficulty INTEGER NOT NULL DEFAULT 2
            CHECK (algorithm_difficulty BETWEEN 1 AND 5),
        algorithm_minutes INTEGER NOT NULL DEFAULT 20
            CHECK (algorithm_minutes BETWEEN 1 AND 1440),
        algorithm_confidence REAL NOT NULL DEFAULT 0,
        algorithm_uncertainty REAL NOT NULL DEFAULT 0,
        breakdown TEXT NOT NULL DEFAULT '',
        data_gaps TEXT NOT NULL DEFAULT '',
        explanation TEXT NOT NULL DEFAULT '',
        user_difficulty INTEGER CHECK (user_difficulty BETWEEN 1 AND 5),
        user_minutes INTEGER CHECK (user_minutes BETWEEN 1 AND 1440),
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL DEFAULT '',
        updated_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_keff_subject
        ON knowledge_effort_estimates(subject_id))",
};

// ---- v10 迁移（B06 批次）：SM-2 复习状态 ----
// review_records（v1 起）只是流水，没有「当前状态」可查：到期队列、EF、连续成功次数
// 都无处存放。本表一个知识点一行（UNIQUE），由评分时的事务与流水一起更新。
const char *const kMigrationV10[] = {
    R"(CREATE TABLE IF NOT EXISTS review_states (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER NOT NULL UNIQUE REFERENCES knowledge_points(id) ON DELETE CASCADE,
        repetition INTEGER NOT NULL DEFAULT 0,
        interval_days INTEGER NOT NULL DEFAULT 0,
        ease_factor REAL NOT NULL DEFAULT 2.5,
        due_date TEXT NOT NULL,
        last_reviewed_at TEXT NOT NULL DEFAULT '',
        lapses INTEGER NOT NULL DEFAULT 0,
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        updated_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_rstates_subject_due
        ON review_states(subject_id, due_date))",
};

// ---- v11 迁移（B07 批次）：掌握度估计 ----
// 掌握度是「当前结论 + 证据计数」的快照：分数会随新记录变化，但当时的证据
// （答题/复习/学习次数）必须一起留下，否则界面无法回答「凭什么说 0.42」。
const char *const kMigrationV11[] = {
    R"(CREATE TABLE IF NOT EXISTS knowledge_mastery (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER NOT NULL UNIQUE REFERENCES knowledge_points(id) ON DELETE CASCADE,
        score REAL NOT NULL DEFAULT 0.5 CHECK (score BETWEEN 0 AND 1),
        confidence REAL NOT NULL DEFAULT 0 CHECK (confidence BETWEEN 0 AND 1),
        uncertain INTEGER NOT NULL DEFAULT 1 CHECK (uncertain IN (0,1)),
        level TEXT NOT NULL DEFAULT '',
        quiz_attempts INTEGER NOT NULL DEFAULT 0,
        quiz_correct INTEGER NOT NULL DEFAULT 0,
        review_count INTEGER NOT NULL DEFAULT 0,
        study_count INTEGER NOT NULL DEFAULT 0,
        days_since_activity INTEGER NOT NULL DEFAULT -1,
        last_activity_at TEXT NOT NULL DEFAULT '',
        components TEXT NOT NULL DEFAULT '',
        explanation TEXT NOT NULL DEFAULT '',
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        computed_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_kmastery_subject_score
        ON knowledge_mastery(subject_id, score))",
};

// ---- v12 迁移（B08 批次）：计划重排历史 ----
// 「重排前后提供差异预览」需要留痕：只改 daily_tasks 会让用户无法回答
// 「上次重排到底动了什么」。本表记录每次 apply 的差异摘要与保留计数。
const char *const kMigrationV12[] = {
    R"(CREATE TABLE IF NOT EXISTS plan_revisions (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        plan_id INTEGER NOT NULL REFERENCES study_plans(id) ON DELETE CASCADE,
        added INTEGER NOT NULL DEFAULT 0,
        removed INTEGER NOT NULL DEFAULT 0,
        moved INTEGER NOT NULL DEFAULT 0,
        kept_completed INTEGER NOT NULL DEFAULT 0,
        kept_locked INTEGER NOT NULL DEFAULT 0,
        summary TEXT NOT NULL DEFAULT '',
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_previsions_plan
        ON plan_revisions(plan_id, created_at))",
};

// ---- v13 迁移（B09 批次）：试卷留痕 ----
// 组卷必须可复现、可回看：session_id 里虽有 seed，但「当时这份卷子到底出了哪些题、
// 覆盖了多少知识点、缺了多少题」只有落库才能回答。题目 id 以 JSON 保存（卷面顺序），
// 题目被删除后读取会按缺失数如实提示，而不是悄悄换成别的题。
const char *const kMigrationV13[] = {
    R"(CREATE TABLE IF NOT EXISTS quiz_papers (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        session_id TEXT NOT NULL UNIQUE,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        mode TEXT NOT NULL CHECK (mode IN ('topic','chapter','comprehensive','wrong_retry')),
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        seed INTEGER NOT NULL DEFAULT 0,
        requested_count INTEGER NOT NULL DEFAULT 0 CHECK (requested_count >= 0),
        question_count INTEGER NOT NULL DEFAULT 0 CHECK (question_count >= 0),
        coverage_ratio REAL NOT NULL DEFAULT 0 CHECK (coverage_ratio BETWEEN 0 AND 1),
        shortfall TEXT NOT NULL DEFAULT 'none',
        explanation TEXT NOT NULL DEFAULT '',
        question_ids TEXT NOT NULL DEFAULT '[]',
        coverage TEXT NOT NULL DEFAULT '{}',
        created_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_qpapers_subject
        ON quiz_papers(subject_id, created_at))",
};

// ---- v14 迁移（B12）：学习状态评估留痕 ----
// 每次评估把窗口、参数输入摘要、信号值、结论与调量建议一起落库：
// 结论必须可复查（D18 ②：识别倦怠/吃力 → 建议调量，不得静默改计划）。
const char *const kMigrationV14[] = {
    R"(CREATE TABLE IF NOT EXISTS pacing_assessments (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        window_start TEXT NOT NULL,
        window_end TEXT NOT NULL,
        state TEXT NOT NULL,
        confidence REAL NOT NULL DEFAULT 0 CHECK (confidence BETWEEN 0 AND 1),
        low_confidence INTEGER NOT NULL DEFAULT 0 CHECK (low_confidence IN (0,1)),
        signals TEXT NOT NULL DEFAULT '[]',
        secondary_states TEXT NOT NULL DEFAULT '[]',
        adjustment TEXT NOT NULL DEFAULT '{}',
        explanation TEXT NOT NULL DEFAULT '[]',
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_pacing_subject_time
        ON pacing_assessments(subject_id, created_at))",
};

// ---- v15 迁移（C00）：受控的跨主题引用 ----
// 跨主题引用必须**显式记录**（谁引用谁、为什么），并且默认关闭：
// 主题隔离是硬约束，引用是用户主动建立的关系，不能由算法悄悄产生。
const char *const kMigrationV15[] = {
    R"(CREATE TABLE IF NOT EXISTS cross_subject_refs (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        from_subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        to_subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        reason TEXT NOT NULL DEFAULT '',
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','confirmed','rejected')),
        created_at TEXT NOT NULL,
        reviewed_at TEXT NOT NULL DEFAULT '',
        CHECK (from_subject_id <> to_subject_id)))",
    R"(CREATE UNIQUE INDEX IF NOT EXISTS idx_xref_triple
        ON cross_subject_refs(from_subject_id, to_subject_id, knowledge_id))",
    R"(CREATE INDEX IF NOT EXISTS idx_xref_to ON cross_subject_refs(to_subject_id, status))",
};

// ---- v16 迁移（C01）：本地文件导入任务留痕 ----
// 导入必须可复查：每个文件的状态、失败原因、尝试次数与产物都要落库，
// 「为什么没导进来」不能只存在于一次性的界面提示里。
const char *const kMigrationV16[] = {
    R"(CREATE TABLE IF NOT EXISTS import_jobs (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        file_path TEXT NOT NULL,
        file_name TEXT NOT NULL DEFAULT '',
        file_type TEXT NOT NULL DEFAULT 'unknown',
        state TEXT NOT NULL DEFAULT 'queued'
            CHECK (state IN ('queued','running','completed','failed','cancelled')),
        error_code TEXT NOT NULL DEFAULT 'none',
        error_message TEXT NOT NULL DEFAULT '',
        resource_id INTEGER REFERENCES resources(id) ON DELETE SET NULL,
        duplicate INTEGER NOT NULL DEFAULT 0 CHECK (duplicate IN (0,1)),
        attempts INTEGER NOT NULL DEFAULT 0,
        bytes INTEGER NOT NULL DEFAULT 0,
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_import_subject ON import_jobs(subject_id, created_at))",
    R"(CREATE INDEX IF NOT EXISTS idx_import_state ON import_jobs(state))",
};

// ---- v17 迁移（C02）：片段的章节层级与章节路径 ----
// 页码复用 v1 就存在的 resource_segments.page_number（此前一直写 NULL、从不读取）；
// 章节层级与路径是 C02 新增：证据要能说清「在第几页、哪一节」，而不是只给一个偏移。
// 两列都带默认值，旧数据升级后为 0 / 空串——没有章节信息就是没有，不编造。
const char *const kMigrationV17[] = {
    R"(ALTER TABLE resource_segments ADD COLUMN heading_level INTEGER NOT NULL DEFAULT 0)",
    R"(ALTER TABLE resource_segments ADD COLUMN section_path TEXT NOT NULL DEFAULT '')",
};

// ---- v18 迁移（C04）：个性化学习路径快照 ----
// 路径是一次生成的快照：步骤以 JSON 随路径落库，不随知识点改名漂移，
// 「生成时是什么样」必须可复查。撤销只改 status，历史行不删不改。
const char *const kMigrationV18[] = {
    R"(CREATE TABLE IF NOT EXISTS learning_paths (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        name TEXT NOT NULL DEFAULT '',
        goal TEXT NOT NULL DEFAULT '',
        target_ids_json TEXT NOT NULL DEFAULT '[]',
        status TEXT NOT NULL DEFAULT 'active' CHECK (status IN ('active','revoked')),
        step_count INTEGER NOT NULL DEFAULT 0,
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        summary TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL,
        revoked_at TEXT NOT NULL DEFAULT '',
        steps_json TEXT NOT NULL DEFAULT '[]'))",
    R"(CREATE INDEX IF NOT EXISTS idx_path_subject ON learning_paths(subject_id, created_at))",
    R"(CREATE INDEX IF NOT EXISTS idx_path_status ON learning_paths(status))",
};

// ---- v19 迁移（C05）：限时考试会话与成绩快照 ----
// 考试 = B09 试卷 + 时限 + 交卷状态；paper_session_id 关联 quiz_papers 与
// question_records（同一 session_id），评分仍由 QuizService 负责，这里只记录结果。
const char *const kMigrationV19[] = {
    R"(CREATE TABLE IF NOT EXISTS exams (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        name TEXT NOT NULL DEFAULT '',
        paper_session_id TEXT NOT NULL DEFAULT '',
        time_limit_minutes INTEGER NOT NULL DEFAULT 30 CHECK (time_limit_minutes > 0),
        question_count INTEGER NOT NULL DEFAULT 0 CHECK (question_count >= 0),
        status TEXT NOT NULL DEFAULT 'active'
            CHECK (status IN ('active','submitted','expired')),
        started_at TEXT NOT NULL,
        ended_at TEXT NOT NULL DEFAULT '',
        score INTEGER NOT NULL DEFAULT 0 CHECK (score BETWEEN 0 AND 100),
        correct_count INTEGER NOT NULL DEFAULT 0 CHECK (correct_count >= 0),
        answered_count INTEGER NOT NULL DEFAULT 0 CHECK (answered_count >= 0),
        total_seconds INTEGER NOT NULL DEFAULT 0 CHECK (total_seconds >= 0),
        shortfall TEXT NOT NULL DEFAULT 'none'))",
    R"(CREATE INDEX IF NOT EXISTS idx_exam_subject ON exams(subject_id, started_at))",
    R"(CREATE INDEX IF NOT EXISTS idx_exam_status ON exams(status))",
};

// ---- v20 迁移（E11-A）：智能知识发现基础设施 ----
// 仅新建 5 张发现表 + 索引，不 ALTER / 不 DROP 任何既有表列；v0.0.4 数据目录直接沿用。
// 枚举字符串与 Domain/Discovery.h 逐字一致；外键全部显式 ON DELETE，删除主题/任务
// 级联清理，知识/资料引用 SET NULL 不误删证据链。
const char *const kMigrationV20[] = {
    R"(CREATE TABLE IF NOT EXISTS discovery_tasks (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        root_topic TEXT NOT NULL,
        language TEXT NOT NULL DEFAULT '',
        profile_json TEXT NOT NULL DEFAULT '{}',
        config_json TEXT NOT NULL DEFAULT '{}',
        status TEXT NOT NULL DEFAULT 'queued'
            CHECK (status IN ('queued','running','paused','completed','failed','cancelled')),
        stage TEXT NOT NULL DEFAULT 'understanding',
        stop_reason TEXT NOT NULL DEFAULT '',
        total_nodes INTEGER NOT NULL DEFAULT 0,
        expanded_nodes INTEGER NOT NULL DEFAULT 0,
        discovered_nodes INTEGER NOT NULL DEFAULT 0,
        duplicate_nodes INTEGER NOT NULL DEFAULT 0,
        pages_fetched INTEGER NOT NULL DEFAULT 0,
        pages_failed INTEGER NOT NULL DEFAULT 0,
        error_message TEXT NOT NULL DEFAULT '',
        started_at TEXT, finished_at TEXT,
        created_at TEXT NOT NULL, updated_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_dtask_subject ON discovery_tasks(subject_id, created_at))",
    R"(CREATE INDEX IF NOT EXISTS idx_dtask_status ON discovery_tasks(status))",
    R"(CREATE TABLE IF NOT EXISTS discovery_nodes (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        parent_node_id INTEGER REFERENCES discovery_nodes(id) ON DELETE CASCADE,
        parent_knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        keyword TEXT NOT NULL,
        normalized_keyword TEXT NOT NULL,
        depth INTEGER NOT NULL DEFAULT 0 CHECK (depth >= 0),
        priority REAL NOT NULL DEFAULT 0,
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','expanding','expanded','skipped','failed')),
        expand_count INTEGER NOT NULL DEFAULT 0,
        retry_count INTEGER NOT NULL DEFAULT 0,
        source_origin TEXT NOT NULL DEFAULT '',
        reason TEXT NOT NULL DEFAULT '',
        last_error TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL, updated_at TEXT NOT NULL,
        UNIQUE(task_id, normalized_keyword)))",
    R"(CREATE INDEX IF NOT EXISTS idx_dnode_task_status ON discovery_nodes(task_id, status, depth, priority))",
    R"(CREATE INDEX IF NOT EXISTS idx_dnode_knowledge ON discovery_nodes(knowledge_id))",
    R"(CREATE TABLE IF NOT EXISTS discovery_queries (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
        node_id INTEGER REFERENCES discovery_nodes(id) ON DELETE SET NULL,
        provider TEXT NOT NULL,
        query_text TEXT NOT NULL,
        language TEXT NOT NULL DEFAULT '',
        dimension TEXT NOT NULL DEFAULT '',
        intent TEXT NOT NULL DEFAULT '',
        priority REAL NOT NULL DEFAULT 0,
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','done','failed','skipped')),
        result_count INTEGER NOT NULL DEFAULT 0,
        fetched_count INTEGER NOT NULL DEFAULT 0,
        error_message TEXT NOT NULL DEFAULT '',
        executed_at TEXT, created_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_dquery_task_node ON discovery_queries(task_id, node_id))",
    R"(CREATE INDEX IF NOT EXISTS idx_dquery_provider ON discovery_queries(provider, status))",
    R"(CREATE TABLE IF NOT EXISTS discovery_results (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
        node_id INTEGER REFERENCES discovery_nodes(id) ON DELETE SET NULL,
        query_id INTEGER REFERENCES discovery_queries(id) ON DELETE SET NULL,
        provider TEXT NOT NULL,
        source_name TEXT NOT NULL DEFAULT '',
        source_type TEXT NOT NULL DEFAULT 'other',
        credibility REAL NOT NULL DEFAULT 0,
        title TEXT NOT NULL DEFAULT '',
        normalized_title TEXT NOT NULL DEFAULT '',
        url TEXT NOT NULL,
        normalized_url TEXT NOT NULL,
        snippet TEXT NOT NULL DEFAULT '',
        language TEXT NOT NULL DEFAULT '',
        published_at TEXT,
        content_hash TEXT NOT NULL DEFAULT '',
        collection_status TEXT NOT NULL DEFAULT 'new',
        error_message TEXT NOT NULL DEFAULT '',
        dedup_group_key TEXT NOT NULL DEFAULT '',
        resource_id INTEGER REFERENCES resources(id) ON DELETE SET NULL,
        fetched_at TEXT, created_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_dres_task_url ON discovery_results(task_id, normalized_url))",
    R"(CREATE INDEX IF NOT EXISTS idx_dres_task_hash ON discovery_results(task_id, content_hash))",
    R"(CREATE INDEX IF NOT EXISTS idx_dres_resource ON discovery_results(resource_id))",
    R"(CREATE TABLE IF NOT EXISTS discovery_runs (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
        run_index INTEGER NOT NULL,
        status TEXT NOT NULL DEFAULT 'running'
            CHECK (status IN ('running','paused','completed','failed','cancelled')),
        stop_reason TEXT NOT NULL DEFAULT '',
        nodes_added INTEGER NOT NULL DEFAULT 0,
        nodes_duplicate INTEGER NOT NULL DEFAULT 0,
        pages_fetched INTEGER NOT NULL DEFAULT 0,
        pages_failed INTEGER NOT NULL DEFAULT 0,
        queries_executed INTEGER NOT NULL DEFAULT 0,
        error_message TEXT NOT NULL DEFAULT '',
        started_at TEXT NOT NULL, finished_at TEXT))",
    R"(CREATE INDEX IF NOT EXISTS idx_drun_task ON discovery_runs(task_id, run_index))",
};

// ---- v21 迁移（E11-F）：发现来源列与知识点内容来源 ----
// 仅追加列，不修改旧数据；历史行默认 origin_type='source_quote'、content_origin=''。
const char *const kMigrationV21[] = {
    R"(ALTER TABLE knowledge_sources ADD COLUMN origin_type TEXT NOT NULL DEFAULT 'source_quote')",
    R"(ALTER TABLE knowledge_points ADD COLUMN content_origin TEXT NOT NULL DEFAULT '')",
};

// ---- v22 迁移（E11-G）：估计覆盖度评估记录 ----
// 纯建表 + 索引，不修改旧数据；task_id 可空（任务删除时 SET NULL）。
const char *const kMigrationV22[] = {
    R"(CREATE TABLE IF NOT EXISTS coverage_assessments (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        task_id INTEGER REFERENCES discovery_tasks(id) ON DELETE SET NULL,
        topic TEXT NOT NULL,
        overall_score REAL NOT NULL DEFAULT 0,
        weights_json TEXT NOT NULL DEFAULT '{}',
        scores_json TEXT NOT NULL DEFAULT '{}',
        gaps_json TEXT NOT NULL DEFAULT '[]',
        algorithm TEXT NOT NULL DEFAULT '',
        algorithm_version TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_cov_subject ON coverage_assessments(subject_id, created_at))",
    R"(CREATE INDEX IF NOT EXISTS idx_cov_task    ON coverage_assessments(task_id))",
};

// ---- v23 迁移（E12-B）：课程体系与分阶段生成任务 ----
// 纯建表 + 追加列 + 索引；不修改旧列、不重建表（旧数据可直接打开）。
// SQLite 无法 ALTER CHECK，daily_tasks.task_type 的新取值留待 E12-E 重建表时处理。
const char *const kMigrationV23[] = {
    R"(CREATE TABLE IF NOT EXISTS curriculum_modules (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        title TEXT NOT NULL,
        description TEXT NOT NULL DEFAULT '',
        order_index INTEGER NOT NULL DEFAULT 0,
        learning_goal TEXT NOT NULL DEFAULT '',
        source TEXT NOT NULL DEFAULT 'rule',
        content_origin TEXT NOT NULL DEFAULT '',
        version INTEGER NOT NULL DEFAULT 1,
        created_at TEXT NOT NULL))",
    R"(CREATE TABLE IF NOT EXISTS curriculum_lessons (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        module_id INTEGER NOT NULL REFERENCES curriculum_modules(id) ON DELETE CASCADE,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        title TEXT NOT NULL,
        order_index INTEGER NOT NULL DEFAULT 0,
        goals_json TEXT NOT NULL DEFAULT '[]',
        estimated_minutes INTEGER NOT NULL DEFAULT 15,
        difficulty INTEGER NOT NULL DEFAULT 1,
        prerequisite_lesson_ids_json TEXT NOT NULL DEFAULT '[]',
        status TEXT NOT NULL DEFAULT 'draft'
            CHECK (status IN ('draft','generating','ready','failed')),
        content_version INTEGER NOT NULL DEFAULT 0,
        user_modified INTEGER NOT NULL DEFAULT 0,
        content_origin TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",
    R"(CREATE TABLE IF NOT EXISTS lesson_knowledge_mapping (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        lesson_id INTEGER NOT NULL REFERENCES curriculum_lessons(id) ON DELETE CASCADE,
        knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
        is_core_goal INTEGER NOT NULL DEFAULT 0,
        teaching_role TEXT NOT NULL DEFAULT 'primary'
            CHECK (teaching_role IN ('primary','related')),
        sort_order INTEGER NOT NULL DEFAULT 0,
        UNIQUE(lesson_id, knowledge_id)))",
    R"(CREATE TABLE IF NOT EXISTS lesson_sections (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        lesson_id INTEGER NOT NULL REFERENCES curriculum_lessons(id) ON DELETE CASCADE,
        section_type TEXT NOT NULL,
        content TEXT NOT NULL DEFAULT '',
        order_index INTEGER NOT NULL DEFAULT 0,
        domain_template TEXT NOT NULL DEFAULT '',
        evidence_json TEXT NOT NULL DEFAULT '[]',
        origin TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL))",
    R"(CREATE TABLE IF NOT EXISTS curriculum_generation_jobs (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        stage TEXT NOT NULL,
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','running','done','failed','skipped')),
        retry_count INTEGER NOT NULL DEFAULT 0,
        token_used INTEGER NOT NULL DEFAULT 0,
        payload_json TEXT NOT NULL DEFAULT '{}',
        error_message TEXT NOT NULL DEFAULT '',
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",
    R"(ALTER TABLE knowledge_points ADD COLUMN curriculum_version TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE daily_tasks ADD COLUMN lesson_id INTEGER REFERENCES curriculum_lessons(id) ON DELETE SET NULL)",
    R"(ALTER TABLE discovery_queries ADD COLUMN normalized_query TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE discovery_queries ADD COLUMN plan_reason TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE discovery_queries ADD COLUMN source_type TEXT NOT NULL DEFAULT '')",
    R"(ALTER TABLE discovery_queries ADD COLUMN is_planned INTEGER NOT NULL DEFAULT 0)",
    R"(CREATE INDEX IF NOT EXISTS idx_clessons_subject_order ON curriculum_lessons(subject_id, module_id, order_index))",
    R"(CREATE INDEX IF NOT EXISTS idx_clessons_status ON curriculum_lessons(subject_id, status))",
    R"(CREATE INDEX IF NOT EXISTS idx_cmodules_subject ON curriculum_modules(subject_id, order_index))",
    R"(CREATE INDEX IF NOT EXISTS idx_sections_lesson ON lesson_sections(lesson_id, order_index))",
    R"(CREATE INDEX IF NOT EXISTS idx_tasks_subject_date ON daily_tasks(plan_id, date))",
    R"(CREATE INDEX IF NOT EXISTS idx_jobs_subject_status ON curriculum_generation_jobs(subject_id, status))",
};

/// E12-E：重建 daily_tasks 扩展 task_type CHECK 取值。
///
/// SQLite 无法 ALTER CHECK，只能建新表→原样拷贝→删旧表→改名。
/// 外键在 applyMigrations 中临时关闭（事务内 PRAGMA foreign_keys 无效），
/// 重建完成并恢复外键后用 PRAGMA foreign_key_check 校验；study_records.task_id
/// 的历史引用在删旧表瞬间不会触发 ON DELETE SET NULL（外键关闭），改名后指向同名的
/// 新 daily_tasks，历史记录不丢。
const char *const kMigrationV24[] = {
    R"(CREATE TABLE daily_tasks_v24 (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        plan_id INTEGER NOT NULL REFERENCES study_plans(id) ON DELETE CASCADE,
        date TEXT NOT NULL,
        task_type TEXT NOT NULL
            CHECK (task_type IN ('new','practice','quiz','review','summary')),
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE CASCADE,
        estimated_minutes INTEGER NOT NULL DEFAULT 15,
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','in_progress','completed','skipped')),
        sort_order INTEGER NOT NULL DEFAULT 0,
        locked_by_user INTEGER NOT NULL DEFAULT 0,
        lesson_id INTEGER REFERENCES curriculum_lessons(id) ON DELETE SET NULL))",
    R"(INSERT INTO daily_tasks_v24
        (id, plan_id, date, task_type, knowledge_id, estimated_minutes, status,
         sort_order, locked_by_user, lesson_id)
        SELECT id, plan_id, date, task_type, knowledge_id, estimated_minutes, status,
               sort_order, locked_by_user, lesson_id
        FROM daily_tasks)",
    R"(DROP TABLE daily_tasks)",
    R"(ALTER TABLE daily_tasks_v24 RENAME TO daily_tasks)",
    R"(CREATE INDEX IF NOT EXISTS idx_tasks_plan_date ON daily_tasks(plan_id, date))",
    R"(CREATE INDEX IF NOT EXISTS idx_tasks_status ON daily_tasks(status))",
    R"(CREATE INDEX IF NOT EXISTS idx_tasks_subject_date ON daily_tasks(plan_id, date))",
};

// ---- v25 迁移（E12-F）：课时真实学习进度与笔记 ----
// 计时值由服务端用真实时钟累计后写入，不接受用户手填；完成 ≠ 掌握（状态分 6 级）。
const char *const kMigrationV25[] = {
    R"(CREATE TABLE IF NOT EXISTS lesson_progress (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        lesson_id INTEGER NOT NULL UNIQUE REFERENCES curriculum_lessons(id) ON DELETE CASCADE,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        status TEXT NOT NULL DEFAULT 'unvisited'
            CHECK (status IN ('unvisited','learning','completed','verified','mastered','needs_review')),
        started_at TEXT NOT NULL DEFAULT '',
        completed_at TEXT NOT NULL DEFAULT '',
        last_position INTEGER NOT NULL DEFAULT 0,
        accumulated_seconds INTEGER NOT NULL DEFAULT 0 CHECK (accumulated_seconds >= 0),
        mastery_score REAL NOT NULL DEFAULT 0 CHECK (mastery_score BETWEEN 0 AND 100),
        updated_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE TABLE IF NOT EXISTS lesson_notes (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        lesson_id INTEGER NOT NULL REFERENCES curriculum_lessons(id) ON DELETE CASCADE,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        section_id INTEGER NOT NULL DEFAULT 0,
        content TEXT NOT NULL DEFAULT '',
        is_key_point INTEGER NOT NULL DEFAULT 0 CHECK (is_key_point IN (0,1)),
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL))",
    R"(CREATE INDEX IF NOT EXISTS idx_lprogress_subject ON lesson_progress(subject_id, status))",
    R"(CREATE INDEX IF NOT EXISTS idx_lnotes_lesson ON lesson_notes(lesson_id, id))",
};

// ---- v26 迁移（E12-G）：课时练习/自测题与判分反馈 ----
// 六种题型；答案/解析/错因与题干同表存放，listForLesson(includeAnswers=false) 时不下发。
// 自动生成题（source='generated'）可整批替换，user/verified 手工题受保护。
const char *const kMigrationV26[] = {
    R"(CREATE TABLE IF NOT EXISTS lesson_exercises (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        lesson_id INTEGER NOT NULL REFERENCES curriculum_lessons(id) ON DELETE CASCADE,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        question_type TEXT NOT NULL DEFAULT 'single'
            CHECK (question_type IN ('single','multiple','judge','blank','short_answer','coding')),
        stem TEXT NOT NULL,
        options_json TEXT NOT NULL DEFAULT '[]',
        answer_json TEXT NOT NULL DEFAULT '{}',
        explanation TEXT NOT NULL DEFAULT '',
        wrong_reason TEXT NOT NULL DEFAULT '',
        difficulty INTEGER NOT NULL DEFAULT 2 CHECK (difficulty BETWEEN 1 AND 5),
        source TEXT NOT NULL DEFAULT 'generated'
            CHECK (source IN ('generated','user','verified')),
        created_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_lexercises_lesson ON lesson_exercises(lesson_id, id))",
    R"(CREATE INDEX IF NOT EXISTS idx_lexercises_knowledge ON lesson_exercises(knowledge_id))",
};

// ---- v27 迁移（E12-H）：作答流水与每日总结（掌握度/复习/自适应闭环证据） ----
// 作答流水只增不改；每日总结按（主题, 日期）覆盖更新。
const char *const kMigrationV27[] = {
    R"(CREATE TABLE IF NOT EXISTS exercise_attempts (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        lesson_id INTEGER NOT NULL REFERENCES curriculum_lessons(id) ON DELETE CASCADE,
        exercise_id INTEGER NOT NULL REFERENCES lesson_exercises(id) ON DELETE CASCADE,
        knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
        correct INTEGER NOT NULL CHECK (correct IN (0,1)),
        partial INTEGER NOT NULL DEFAULT 0 CHECK (partial IN (0,1)),
        score INTEGER NOT NULL CHECK (score BETWEEN 0 AND 100),
        wrong_reason TEXT NOT NULL DEFAULT '',
        attempt_date TEXT NOT NULL,
        created_at TEXT NOT NULL DEFAULT ''))",
    R"(CREATE INDEX IF NOT EXISTS idx_attempts_lesson ON exercise_attempts(lesson_id, id))",
    R"(CREATE INDEX IF NOT EXISTS idx_attempts_date ON exercise_attempts(attempt_date))",
    R"(CREATE TABLE IF NOT EXISTS daily_summaries (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        summary_date TEXT NOT NULL,
        payload_json TEXT NOT NULL DEFAULT '{}',
        created_at TEXT NOT NULL DEFAULT '',
        UNIQUE(subject_id, summary_date)))",
    R"(CREATE INDEX IF NOT EXISTS idx_dsummaries_subject
        ON daily_summaries(subject_id, summary_date))",
};

// ---- v28 迁移（E12-R-B）：课程内容生产编排任务（主题级状态机/进度/重试/恢复） ----
// 只新增表与索引，不修改任何已有表；编排状态与课时级 job 分离，避免重建带 CHECK 的旧表。
// UNIQUE(subject_id, stage) 保证幂等：重复触发只更新同一行，不会重复生成。
const char *const kMigrationV28[] = {
    R"(CREATE TABLE IF NOT EXISTS content_generation_tasks (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
        stage TEXT NOT NULL DEFAULT 'all',
        status TEXT NOT NULL DEFAULT 'pending'
            CHECK (status IN ('pending','generating','completed','failed','needs_retry')),
        progress_pct INTEGER NOT NULL DEFAULT 0,
        retry_count INTEGER NOT NULL DEFAULT 0,
        max_retries INTEGER NOT NULL DEFAULT 2,
        error_message TEXT NOT NULL DEFAULT '',
        payload_json TEXT NOT NULL DEFAULT '{}',
        created_at TEXT NOT NULL,
        updated_at TEXT NOT NULL,
        finished_at TEXT NOT NULL DEFAULT '',
        UNIQUE(subject_id, stage)))",
    R"(CREATE INDEX IF NOT EXISTS idx_gentasks_subject
        ON content_generation_tasks(subject_id, stage))",
    R"(CREATE INDEX IF NOT EXISTS idx_gentasks_status
        ON content_generation_tasks(status, subject_id))",
};

/// v29（E12-R-E）：学习进度补齐「已完成教学模块」持久化。
/// 只对已有表新增一列（ALTER ADD COLUMN，默认 '[]'），不改既有列语义、不动既有数据。
/// 存章节类型键（objective/principle/...），内容重生成后仍可按类型恢复已完成进度。
const char *const kMigrationV29[] = {
    R"(ALTER TABLE lesson_progress ADD COLUMN completed_sections_json TEXT NOT NULL DEFAULT '[]')",
};

constexpr int kLatestSchemaVersion = Database::latestSchemaVersion();
bool execAll(QSqlQuery &q, const char *const *statements, size_t count, QString *errMsg)
{
    for (size_t i = 0; i < count; ++i)
    {
        if (!q.exec(QString::fromUtf8(statements[i])))
        {
            if (errMsg) *errMsg = q.lastError().text();
            return false;
        }
    }
    return true;
}

/// 执行单级迁移：事务内建表/改表 + 更新 user_version，失败整体回滚。
AppError runMigration(QSqlDatabase &db, int version, const char *const *statements,
                      size_t count)
{
    DbTransaction tx(db);
    if (!tx.isActive())
    {
        // FIX-03 F-11：BEGIN IMMEDIATE 失败原因必须进入错误链，不得静默返回空错误。
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("migration v%1 BEGIN failed: %2")
                            .arg(version).arg(tx.errorText()));
    }
    QSqlQuery q(db);
    QString errMsg;
    if (!execAll(q, statements, count, &errMsg))
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("migration v%1 failed: %2").arg(version).arg(errMsg));
    }
    if (!tx.isActive())
    {
        // FIX-03 F-11：语句执行期间事务意外失效（如并发/连接被回收）→ 立即报错回滚。
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("migration v%1 transaction lost during statements: %2")
                            .arg(version).arg(tx.errorText()));
    }
    if (!q.exec(QStringLiteral("PRAGMA user_version = %1").arg(version)))
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("set user_version v%1 failed: %2")
                            .arg(version)
                            .arg(q.lastError().text()));
    }
    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("migration v%1 commit failed: %2")
                            .arg(version)
                            .arg(q.lastError().text()));
    }
    return AppError::ok();
}

} // namespace

Database::Database(QString connectionName)
    : m_connectionName(std::move(connectionName))
{
}

Database::~Database()
{
    close();
}

AppError Database::open(const QString &filePath)
{
    if (m_open)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("database already open: %1").arg(m_path));

    QFileInfo info(filePath);
    if (!QDir().mkpath(info.absolutePath()))
        return AppError(ErrorCode::FileSystemError,
                        QStringLiteral("cannot create data dir: %1").arg(info.absolutePath()));

    // FIX-02 F-08：每次打开分配新的实例 ID，连接名随之唯一化。
    // 换库 / 重开必然换名，线程私有连接不可能命中上一次打开留下的旧库连接。
    m_instanceId = nextInstanceId();
    m_activeName = m_connectionName + QStringLiteral("#%1").arg(m_instanceId);

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_activeName);
    db.setDatabaseName(filePath);
    if (!db.open())
    {
        const QString detail = db.lastError().text();
        QSqlDatabase::removeDatabase(m_activeName);
        m_activeName.clear();
        m_instanceId = 0;
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("sqlite open failed: %1").arg(detail));
    }

    // FIX-04 F-23：PRAGMA 执行结果必须检查，外键约束可能静默失效。
    {
        QSqlQuery pragma(db);
        const char *const pragmas[] = {
            "PRAGMA foreign_keys = ON", "PRAGMA journal_mode = WAL",
            "PRAGMA busy_timeout = 5000"};
        bool pragmaFailed = false;
        QString pragmaErr;
        for (const char *sql : pragmas)
        {
            if (!pragma.exec(QString::fromUtf8(sql)))
            {
                pragmaFailed = true;
                pragmaErr = pragma.lastError().text();
                break;
            }
        }
        // 回读确认外键约束确实生效（防止编译选项/连接属性导致设置被忽略）。
        if (!pragmaFailed &&
            (!pragma.exec(QStringLiteral("PRAGMA foreign_keys")) || !pragma.next()
             || pragma.value(0).toInt() != 1))
        {
            pragmaFailed = true;
            pragmaErr = QStringLiteral("foreign_keys not enabled after open");
        }
        if (pragmaFailed)
        {
            pragma.clear();
            db.close();
            QSqlDatabase::removeDatabase(m_activeName);
            m_activeName.clear();
            m_instanceId = 0;
            return AppError(ErrorCode::DatabaseError,
                            QStringLiteral("pragma setup failed: %1").arg(pragmaErr));
        }
    }

    m_path = filePath;
    m_open = true;

    const AppError migErr = applyMigrations();
    if (!migErr.isOk())
    {
        close();
        return migErr;
    }
    return AppError::ok();
}

void Database::close()
{
    // FIX-02 F-08：先注销本实例的全部线程私有连接。
    // 旧实现只在「打开失败 / 主连接关闭」时注销，线程连接一旦建立就永不注销：
    // close() 后再 open 另一个库时，线程私有连接仍指向旧库（读到旧数据），
    // Windows 上还会占住 -wal/-shm 文件导致库文件删不掉。
    releaseAllThreadConnections();

    if (!m_open)
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_activeName, false);
        if (db.isValid() && db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_activeName);
    m_open = false;
    m_path.clear();
    // m_activeName / m_instanceId 保留：诊断与 threadConnectionNames() 仍能指向本次实例；
    // 下次 open() 会分配新的实例 ID，连接名随之更新（换库必然换名）。
}

bool Database::isOpen() const
{
    return m_open;
}

int Database::schemaVersion() const
{
    if (!m_open)
        return -1;
    QSqlQuery q(QSqlDatabase::database(m_activeName));
    q.exec(QStringLiteral("PRAGMA user_version"));
    return q.next() ? q.value(0).toInt() : -1;
}

QSqlDatabase Database::connection() const
{
    if (!m_open || m_activeName.isEmpty())
        return QSqlDatabase();
    return QSqlDatabase::database(m_activeName);
}

QSqlDatabase Database::acquireForCurrentThread() const
{
    if (!m_open)
        return QSqlDatabase();

    const QString name = threadConnectionName();
    if (QSqlDatabase::contains(name))
    {
        // FIX-05 F-45：只复用**本线程**建立的连接。连接名里带线程标识，但线程句柄
        // 可能被系统复用（线程结束后新线程拿到同一个值），此时旧连接仍登记在
        // QSqlDatabase 里，直接返回就会跨线程使用别人的连接——先丢弃再重建。
        if (connectionOwnedByCurrentThread(name))
            return QSqlDatabase::database(name);
        QSqlDatabase::removeDatabase(name);
        forgetConnectionOwner(name);
        forgetThreadLocalConnectionName(name);
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setDatabaseName(m_path);
    if (!db.open())
    {
        QSqlDatabase::removeDatabase(name);
        forgetConnectionOwner(name);
        return QSqlDatabase();
    }

    // FIX-04 F-23：线程私有连接的 PRAGMA 也必须检查；失败则判定该连接不可用，
    // 返回无效对象让调用方走统一的 "no connection" DatabaseError 路径。
    QSqlQuery pragma(db);
    const char *const pragmas[] = {
        "PRAGMA foreign_keys = ON", "PRAGMA journal_mode = WAL",
        "PRAGMA busy_timeout = 5000"};
    for (const char *sql : pragmas)
    {
        if (!pragma.exec(QString::fromUtf8(sql)))
        {
            pragma.clear();
            db.close();
            QSqlDatabase::removeDatabase(name);
            forgetConnectionOwner(name);
            return QSqlDatabase();
        }
    }
    rememberConnectionOwner(name);
    QStringList &ownedNames = threadLocalConnectionNames();
    if (!ownedNames.contains(name))
        ownedNames.append(name);
    return db;
}

// ---- FIX-02 F-08：线程私有连接的命名与注销 ----

QString Database::threadConnectionName() const
{
    // 连接名 = 主连接名（含实例 ID）+ 线程标识：
    // 换库必然换名（实例 ID 变），同库不同线程各持一份连接。
    return m_activeName + QStringLiteral("-t%1")
        .arg(QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16));
}

void Database::releaseAllThreadConnections()
{
    if (m_activeName.isEmpty())
        return;
    const QString prefix = m_activeName + QStringLiteral("-t");
    const QStringList names = QSqlDatabase::connectionNames();
    for (const QString &name : names)
    {
        if (!name.startsWith(prefix))
            continue;
        // FIX-05 F-45：其它线程的连接不能在这里关——Qt 禁止跨线程操作 QSqlDatabase，
        // 而且工作线程可能正在用。由其归属线程通过 releaseThreadConnection() 回收。
        if (!connectionOwnedByCurrentThread(name))
            continue;
        {
            QSqlDatabase db = QSqlDatabase::database(name, false);
            if (db.isValid() && db.isOpen())
                db.close();
        }
        QSqlDatabase::removeDatabase(name);
        forgetConnectionOwner(name);
        forgetThreadLocalConnectionName(name);
    }
}

void Database::releaseThreadConnection()
{
    if (m_activeName.isEmpty())
        return;
    const QString name = threadConnectionName();
    if (!QSqlDatabase::contains(name))
    {
        forgetConnectionOwner(name);
        return;
    }
    // FIX-05 F-45：只由归属线程回收；非归属者调用视为 no-op（不得跨线程关闭）。
    if (!connectionOwnedByCurrentThread(name))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(name, false);
        if (db.isValid() && db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(name);
    forgetConnectionOwner(name);
    forgetThreadLocalConnectionName(name);
}

void Database::releaseCurrentThreadConnections()
{
    QStringList &names = threadLocalConnectionNames();
    for (const QString &name : names)
    {
        if (!QSqlDatabase::contains(name) || !connectionOwnedByCurrentThread(name))
            continue;
        {
            QSqlDatabase db = QSqlDatabase::database(name, false);
            if (db.isValid() && db.isOpen())
                db.close();
        }
        QSqlDatabase::removeDatabase(name);
        forgetConnectionOwner(name);
    }
    names.clear();
}

QStringList Database::threadConnectionNames() const
{
    QStringList out;
    if (m_activeName.isEmpty())
        return out;
    const QString prefix = m_activeName + QStringLiteral("-t");
    const QStringList names = QSqlDatabase::connectionNames();
    for (const QString &name : names)
    {
        if (name.startsWith(prefix))
            out.append(name);
    }
    return out;
}

AppError Database::applyMigrations()
{
    QSqlDatabase db = QSqlDatabase::database(m_activeName);

    QSqlQuery versionQ(db);
    if (!versionQ.exec(QStringLiteral("PRAGMA user_version")) || !versionQ.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("cannot read user_version: %1")
                            .arg(versionQ.lastError().text()));
    int current = versionQ.value(0).toInt();
    // v24 需要重建 daily_tasks（DROP TABLE）：必须先释放当前活动语句，
    // 否则 SQLite 返回 "database table is locked"。
    versionQ.finish();

    if (current > kLatestSchemaVersion)
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("database schema v%1 is newer than app v%2")
                            .arg(current).arg(kLatestSchemaVersion));

    if (current == kLatestSchemaVersion)
        return AppError::ok();

    // 逐级迁移（A02 遗留项：v1 单版本框架在 A07 补齐）。
    // 每一级独立事务：失败即回滚并向上返回错误，不静默跳过。
    if (current < 1)
    {
        const AppError err = runMigration(db, 1, kMigrationV1,
                                          sizeof(kMigrationV1) / sizeof(kMigrationV1[0]));
        if (!err.isOk())
            return err;
        current = 1;
    }
    if (current < 2)
    {
        const AppError err = runMigration(db, 2, kMigrationV2,
                                          sizeof(kMigrationV2) / sizeof(kMigrationV2[0]));
        if (!err.isOk())
            return err;
        current = 2;
    }
    if (current < 3)
    {
        const AppError err = runMigration(db, 3, kMigrationV3,
                                          sizeof(kMigrationV3) / sizeof(kMigrationV3[0]));
        if (!err.isOk())
            return err;
        current = 3;
    }
    if (current < 4)
    {
        const AppError err = runMigration(db, 4, kMigrationV4,
                                          sizeof(kMigrationV4) / sizeof(kMigrationV4[0]));
        if (!err.isOk())
            return err;
        current = 4;
    }
    if (current < 5)
    {
        const AppError err = runMigration(db, 5, kMigrationV5,
                                          sizeof(kMigrationV5) / sizeof(kMigrationV5[0]));
        if (!err.isOk())
            return err;
        current = 5;
    }
    if (current < 6)
    {
        const AppError err = runMigration(db, 6, kMigrationV6,
                                          sizeof(kMigrationV6) / sizeof(kMigrationV6[0]));
        if (!err.isOk())
            return err;
        current = 6;
    }
    if (current < 7)
    {
        const AppError err = runMigration(db, 7, kMigrationV7,
                                          sizeof(kMigrationV7) / sizeof(kMigrationV7[0]));
        if (!err.isOk())
            return err;
        current = 7;
    }
    if (current < 8)
    {
        const AppError err = runMigration(db, 8, kMigrationV8,
                                          sizeof(kMigrationV8) / sizeof(kMigrationV8[0]));
        if (!err.isOk())
            return err;
        current = 8;
    }
    if (current < 9)
    {
        const AppError err = runMigration(db, 9, kMigrationV9,
                                          sizeof(kMigrationV9) / sizeof(kMigrationV9[0]));
        if (!err.isOk())
            return err;
        current = 9;
    }
    if (current < 10)
    {
        const AppError err = runMigration(db, 10, kMigrationV10,
                                          sizeof(kMigrationV10) / sizeof(kMigrationV10[0]));
        if (!err.isOk())
            return err;
        current = 10;
    }
    if (current < 11)
    {
        const AppError err = runMigration(db, 11, kMigrationV11,
                                          sizeof(kMigrationV11) / sizeof(kMigrationV11[0]));
        if (!err.isOk())
            return err;
        current = 11;
    }
    if (current < 12)
    {
        const AppError err = runMigration(db, 12, kMigrationV12,
                                          sizeof(kMigrationV12) / sizeof(kMigrationV12[0]));
        if (!err.isOk())
            return err;
        current = 12;
    }
    if (current < 13)
    {
        const AppError err = runMigration(db, 13, kMigrationV13,
                                          sizeof(kMigrationV13) / sizeof(kMigrationV13[0]));
        if (!err.isOk())
            return err;
        current = 13;
    }
    if (current < 14)
    {
        const AppError err = runMigration(db, 14, kMigrationV14,
                                          sizeof(kMigrationV14) / sizeof(kMigrationV14[0]));
        if (!err.isOk())
            return err;
        current = 14;
    }
    if (current < 15)
    {
        const AppError err = runMigration(db, 15, kMigrationV15,
                                          sizeof(kMigrationV15) / sizeof(kMigrationV15[0]));
        if (!err.isOk())
            return err;
        current = 15;
    }
    if (current < 16)
    {
        const AppError err = runMigration(db, 16, kMigrationV16,
                                          sizeof(kMigrationV16) / sizeof(kMigrationV16[0]));
        if (!err.isOk())
            return err;
        current = 16;
    }
    if (current < 17)
    {
        const AppError err = runMigration(db, 17, kMigrationV17,
                                          sizeof(kMigrationV17) / sizeof(kMigrationV17[0]));
        if (!err.isOk())
            return err;
        current = 17;
    }
    if (current < 18)
    {
        const AppError err = runMigration(db, 18, kMigrationV18,
                                          sizeof(kMigrationV18) / sizeof(kMigrationV18[0]));
        if (!err.isOk())
            return err;
        current = 18;
    }
    if (current < 19)
    {
        const AppError err = runMigration(db, 19, kMigrationV19,
                                          sizeof(kMigrationV19) / sizeof(kMigrationV19[0]));
        if (!err.isOk())
            return err;
        current = 19;
    }
    if (current < 20)
    {
        const AppError err = runMigration(db, 20, kMigrationV20,
                                          sizeof(kMigrationV20) / sizeof(kMigrationV20[0]));
        if (!err.isOk())
            return err;
        current = 20;
    }
    if (current < 21)
    {
        const AppError err = runMigration(db, 21, kMigrationV21,
                                          sizeof(kMigrationV21) / sizeof(kMigrationV21[0]));
        if (!err.isOk())
            return err;
        current = 21;
    }
    if (current < 22)
    {
        const AppError err = runMigration(db, 22, kMigrationV22,
                                          sizeof(kMigrationV22) / sizeof(kMigrationV22[0]));
        if (!err.isOk())
            return err;
        current = 22;
    }
    if (current < 23)
    {
        const AppError err = runMigration(db, 23, kMigrationV23,
                                          sizeof(kMigrationV23) / sizeof(kMigrationV23[0]));
        if (!err.isOk())
            return err;
        current = 23;
    }
    if (current < 24)
    {
        // E12-E：daily_tasks 重建。PRAGMA foreign_keys 只能在事务外切换；
        // 必须在关闭外键期间完成「建新表→拷贝→删旧表→改名」，避免删旧表时
        // 把 study_records.task_id 全部置 NULL（历史学习记录丢失）。
        QSqlQuery fkOff(db);
        if (!fkOff.exec(QStringLiteral("PRAGMA foreign_keys = OFF")))
            return AppError(ErrorCode::DatabaseError,
                            QStringLiteral("disable foreign_keys for v24 failed: %1")
                                .arg(fkOff.lastError().text()));
        const AppError err24 = runMigration(db, 24, kMigrationV24,
                                            sizeof(kMigrationV24) / sizeof(kMigrationV24[0]));
        QSqlQuery fkOn(db);
        const bool reenabled = fkOn.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
        QString fkErr = reenabled ? QString() : fkOn.lastError().text();
        if (reenabled)
        {
            // 回读确认外键重新生效 + 校验全库外键一致（重建期间关闭过，必须验证）。
            QSqlQuery check(db);
            if (!check.exec(QStringLiteral("PRAGMA foreign_keys")) || !check.next()
                || check.value(0).toInt() != 1)
                fkErr = QStringLiteral("foreign_keys not re-enabled after v24");
            else if (check.exec(QStringLiteral("PRAGMA foreign_key_check")) && check.next())
                fkErr = QStringLiteral("foreign_key_check failed after v24");
        }
        if (!err24.isOk())
            return err24;
        if (!fkErr.isEmpty())
            return AppError(ErrorCode::DatabaseError,
                            QStringLiteral("v24 post-check failed: %1").arg(fkErr));
        current = 24;
    }
    if (current < 25)
    {
        const AppError err = runMigration(db, 25, kMigrationV25,
                                          sizeof(kMigrationV25) / sizeof(kMigrationV25[0]));
        if (!err.isOk())
            return err;
        current = 25;
    }
    if (current < 26)
    {
        const AppError err = runMigration(db, 26, kMigrationV26,
                                          sizeof(kMigrationV26) / sizeof(kMigrationV26[0]));
        if (!err.isOk())
            return err;
        current = 26;
    }
    if (current < 27)
    {
        const AppError err = runMigration(db, 27, kMigrationV27,
                                          sizeof(kMigrationV27) / sizeof(kMigrationV27[0]));
        if (!err.isOk())
            return err;
        current = 27;
    }
    if (current < 28)
    {
        const AppError err = runMigration(db, 28, kMigrationV28,
                                          sizeof(kMigrationV28) / sizeof(kMigrationV28[0]));
        if (!err.isOk())
            return err;
        current = 28;
    }
    if (current < 29)
    {
        const AppError err = runMigration(db, 29, kMigrationV29,
                                          sizeof(kMigrationV29) / sizeof(kMigrationV29[0]));
        if (!err.isOk())
            return err;
        current = 29;
    }
    return AppError::ok();
}

QString Database::defaultDatabasePath()
{
    return domain::AppPaths::dataDir() + QStringLiteral("/knowledgeflow.db");
}

QString Database::nowIsoUtc()
{
    return QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"));
}

// ---- DbTransaction ----

DbTransaction::DbTransaction(QSqlDatabase db) : m_db(std::move(db))
{
    // FIX-03 F-11：BEGIN 失败必须保留 SQLite 原始原因，不再静默吞掉。
    QSqlQuery q(m_db);
    m_active = q.exec(QStringLiteral("BEGIN IMMEDIATE"));
    if (!m_active)
        m_error = q.lastError().text();
}

DbTransaction::~DbTransaction()
{
    if (!m_active)
    {
        // FIX-03 F-11：BEGIN 已失败时无需 ROLLBACK（没有活动事务），
        // 原始错误已保存在 m_error，构造方可用 errorText() 取回。
        return;
    }
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("ROLLBACK")))
        m_error = q.lastError().text(); // 析构不抛异常，仅记录，供诊断
}

bool DbTransaction::commit()
{
    if (!m_active)
    {
        // FIX-03 F-11：未成功 BEGIN 时返回失败，且 errorText() 携带 BEGIN 的原始原因。
        if (m_error.isEmpty())
            m_error = QStringLiteral("transaction not active (BEGIN failed)");
        return false;
    }
    QSqlQuery q(m_db);
    const bool ok = q.exec(QStringLiteral("COMMIT"));
    m_active = !ok; // 提交成功后析构不再回滚
    if (!ok)
        m_error = q.lastError().text();
    return ok;
}

} // namespace infra
} // namespace kf
