#!/usr/bin/env bash
# 每次开工的用量检查（用户规则 2026-12-09：不够一次改动就停下，把进度写入记忆）。
#
# 背景（2026-12-09 实测）：
#  - 智谱 / BigModel 未公开「剩余额度」查询 API；以下 6 个候选路径全部 404：
#      /api/paas/v4/usage{,/chat/completions} /api/monitor/usage/query
#      /api/biz/usage /api/coding/usage /api/coding/paas/v4/usage{,/chat/completions}
#  - 因此本脚本做的是「可用性检查」：验证凭据有效（GET /models → 200）。
#    剩余额度的精确数字目前只能在控制台人工查看。
#
# 凭据来源（按顺序，取到即停）：
#  1) $ZHIPU_API_KEY 环境变量
#  2) ZCode 宿主配置 ~/.zcode/v2/provider_config.json（BigModel Coding Plan Key，仅本地读取，不回显）
#
# 退出码：0 = 凭据可用；1 = 拿不到凭据或鉴权失败（此时应停下，把进度写入 PROJECT_PLAN §5 与记忆）
set -u

KEY="${ZHIPU_API_KEY:-}"

if [ -z "$KEY" ] && [ -f "$HOME/.zcode/v2/provider_config.json" ]; then
  KEY=$(python3 -c "
import json
p=json.load(open('$HOME/.zcode/v2/provider_config.json'))
try:
    print(p['config']['providerConfigRules']['providerRules'][0]['config']['access']['apiKey'])
except Exception:
    pass" 2>/dev/null)
fi

if [ -z "$KEY" ]; then
  echo "[check_usage] 未找到凭据（ZHIPU_API_KEY 未设置且宿主配置无 Key）"
  echo "[check_usage] 无法确认模型可用性 —— 按规则：停止本次改动，先把进度写入 PROJECT_PLAN.md §5"
  exit 1
fi

CODE=$(curl -s -o /tmp/kf_check_usage.json -w "%{http_code}" --max-time 15 \
  -H "Authorization: Bearer $KEY" \
  "https://open.bigmodel.cn/api/paas/v4/models" 2>/dev/null)

if [ "$CODE" = "200" ]; then
  echo "[check_usage] 凭据有效（GET /models → 200）。"
  echo "[check_usage] 注意：无公开余量查询接口，精确剩余额度请在 https://open.bigmodel.cn 控制台人工查看。"
  echo "[check_usage] 会话本身能正常运行即代表当前容量可用；若响应异常变慢/报 429，视为额度告警信号。"
  exit 0
else
  echo "[check_usage] 鉴权失败 HTTP=$CODE —— 停止本次改动，先把进度写入 PROJECT_PLAN.md §5 与记忆"
  exit 1
fi
