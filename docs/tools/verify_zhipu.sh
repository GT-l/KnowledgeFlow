#!/usr/bin/env bash
# 智谱 GLM 免费层验证 v2（依据 2026-12-09 实测结论重写）
#
# 相比 v1 的三处修正：
#   1. 主模型改为 glm-z1-flash —— 实测 4.7-flash / 4-flash-250414 持续 429
#   2. JSON 解析先剥 </think> —— z1-flash 把思考写进 content，不用 reasoning_content
#   3. 区分 1305（模型池拥堵，换模型）与 1302（账户速率，只能退避）
#
# 用法：
#   ZHIPU_API_KEY=你的key bash verify_zhipu.sh
#   或  bash verify_zhipu.sh 你的key

set -u

BASE="https://open.bigmodel.cn/api/paas/v4"
KEY="${1:-${ZHIPU_API_KEY:-}}"

if [ -z "$KEY" ]; then
  echo "用法: ZHIPU_API_KEY=你的key bash $0"
  echo "密钥获取: https://open.bigmodel.cn → 注册实名 → 控制台 → API Keys"
  exit 1
fi

PASS=0; FAIL=0; WARN=0
ok(){ printf "  \033[32mPASS\033[0m  %s\n" "$1"; PASS=$((PASS+1)); }
no(){ printf "  \033[31mFAIL\033[0m  %s\n" "$1"; FAIL=$((FAIL+1)); }
wn(){ printf "  \033[33mWARN\033[0m  %s\n" "$1"; WARN=$((WARN+1)); }

TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

rawreq(){
  curl -s -o "$1" -w "%{http_code}" --max-time "${3:-60}" \
    -H "Authorization: Bearer $KEY" -H "Content-Type: application/json" \
    --data-binary @"$2" "$BASE/chat/completions" 2>/dev/null
}

retryreq(){
  local body="$1" out="$2" tmo="${3:-90}" try=1 code wait_s ec
  while [ "$try" -le 3 ]; do
    code=$(rawreq "$out" "$body" "$tmo")
    [ "$code" != "429" ] && { echo "$code"; return; }
    ec=$(python3 -c "
import json;d=json.load(open('$out'))
print(str((d.get('error') or {}).get('code') or ''))" 2>/dev/null)
    if [ "$ec" = "1305" ]; then echo "$code"; return; fi
    wait_s=$(( try * 8 ))
    printf "        ↳ 429(%s) 退避 %ss（第 %d 轮）\n" "${ec:-?}" "$wait_s" "$try" >&2
    sleep "$wait_s"; try=$((try+1))
  done
  echo "$code"
}

analyze(){
  python3 - "$1" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
if d.get('error'):
    e=d['error']; print(f"  ERR {e.get('code')} {str(e.get('message'))[:70]}"); sys.exit(2)
c=(d.get('choices') or [{}])[0]; m=c.get('message',{}); u=d.get('usage') or {}
t=m.get('content') or ''
i=t.rfind('</think>')
body=t[i+9:] if i>=0 else t
objs=[];depth=0;start=None
for idx,ch in enumerate(body):
    if ch=='{':
        if depth==0: start=idx
        depth+=1
    elif ch=='}':
        depth-=1
        if depth==0 and start is not None:
            objs.append(body[start:idx+1]); start=None
parsed=[]
for o in objs:
    try: parsed.append(json.loads(o))
    except Exception: pass
print(f"  finish={c.get('finish_reason')} out={u.get('completion_tokens')}tok think剥离={'是' if i>=0 else '否'}")
print(f"  顶层对象 {len(objs)} 个，合法 {len(parsed)} 个")
days=[];points=[]
for p in parsed:
    if isinstance(p,dict):
        if isinstance(p.get('days'),list): days+=p['days']
        if isinstance(p.get('points'),list): points+=p['points']
if days:
    raw_n=len(days)
    seen={}
    for d0 in days:
        if isinstance(d0,dict):
            seen[d0.get('day')]=d0
    days=[seen[k] for k in sorted(seen, key=lambda x:(x is None, x))]
    dup=f"，去重后 {len(days)} 天" if len(days)!=raw_n else ""
    print(f"  ✅ 合并后 {raw_n} 天{dup}")
    for x in days[:8]:
        ts=x.get('tasks') or []
        print(f"     Day{x.get('day')} {x.get('minutes')}min 《{str(x.get('theme'))[:16]}》 {len(ts)}个任务")
if points:
    print(f"  ✅ 合并后 {len(points)} 个知识点")
    for p in points[:5]:
        print(f"     · {str(p.get('name'))[:18]} — {str(p.get('desc'))[:30]}")
if not parsed:
    print("  ❌ 无可解析对象，content 前 140:", repr(body[:140])); sys.exit(1)
sys.exit(0)
PY
}

echo "=============================================================="
echo " 智谱 GLM 免费层验证 v2   $(date '+%Y-%m-%d %H:%M:%S')"
echo " 主模型按实测定为 glm-z1-flash"
echo "=============================================================="

echo; echo "[1/7] 网络与鉴权"
C=$(curl -s -o "$TMP/m.json" -w "%{http_code}" --max-time 15 -H "Authorization: Bearer $KEY" "$BASE/models" 2>/dev/null)
if [ "$C" = "200" ]; then ok "鉴权通过（GET /models → 200）"; else no "鉴权失败 HTTP=$C"; fi

echo; echo "[2/7] 主模型 glm-z1-flash 基础对话"
python3 -c "
import json
json.dump({'model':'glm-z1-flash','messages':[{'role':'user','content':'只回复两个字：收到'}],'max_tokens':600},open('$TMP/b1.json','w'),ensure_ascii=False)"
C=$(retryreq "$TMP/b1.json" "$TMP/o1.json" 90)
if [ "$C" = "200" ]; then
  ok "glm-z1-flash 可用"
  python3 - "$TMP/o1.json" <<'PY'
import json,sys
d=json.load(open(sys.argv[1]))
c=(d.get('choices') or [{}])[0]; m=c.get('message',{})
u=d.get('usage') or {}
t=m.get('content') or ''
i=t.rfind('</think>')
print(f"  out={u.get('completion_tokens')}tok think剥离={'是' if i>=0 else '否'}")
print(f"  正文: {repr(t[i+9:] if i>=0 else t)[:140]}")
PY
else no "glm-z1-flash 失败 HTTP=$C"; analyze "$TMP/o1.json" 2>/dev/null | sed 's/^/  /'; fi

echo; echo "[3/7] glm-4.7-flash 复核（实测长期 429，用于判断能否升级到 200K）"
python3 -c "
import json
json.dump({'model':'glm-4.7-flash','messages':[{'role':'user','content':'hi'}],'max_tokens':16},open('$TMP/b2.json','w'))"
C=$(rawreq "$TMP/o2.json" "$TMP/b2.json" 45)
if [ "$C" = "200" ]; then ok "glm-4.7-flash 当前可用 —— 可升级到 200K 上下文"
else
  ec=$(python3 -c "
import json;d=json.load(open('$TMP/o2.json'));e=d.get('error') or {};print(str(e.get('code') or '?'))" 2>/dev/null)
  wn "glm-4.7-flash 不可用 HTTP=$C code=${ec}（1305=池拥堵 1302=账户限速）"
fi

echo; echo "[4/7] 结构化输出（知识点提取，含 think 剥离）"
python3 -c "
import json
msgs=[{'role':'system','content':'你是知识点提取器。只输出 JSON。'},
{'role':'user','content':'提取知识点：TCP 三次握手建立连接；四次挥手释放连接。格式 {\"points\":[{\"name\":\"\",\"desc\":\"\"}]}'}]
json.dump({'model':'glm-z1-flash','messages':msgs,'response_format':{'type':'json_object'},'max_tokens':2000,'temperature':0.1},open('$TMP/b3.json','w'),ensure_ascii=False)"
C=$(retryreq "$TMP/b3.json" "$TMP/o3.json" 120)
if [ "$C" = "200" ]; then
  analyze "$TMP/o3.json" > "$TMP/a3.txt" 2>/dev/null
  if grep -q '✅' "$TMP/a3.txt"; then ok "知识点 JSON 可解析"; else no "返回 200 但 JSON 不可解析"; fi
  sed 's/^/  /' "$TMP/a3.txt"
else no "请求失败 HTTP=$C"; fi

echo; echo "[5/7] 长上下文（约 2.1 万中文字符）"
python3 -c "
import json
long='这是一段用于测试长上下文的中文技术资料。'*800
json.dump({'model':'glm-z1-flash','messages':[{'role':'user','content':long+'\n\n上面重复了多少遍同一句话？只回答数字。'}],'max_tokens':2000},open('$TMP/b4.json','w'),ensure_ascii=False)"
T0=$(date +%s); C=$(retryreq "$TMP/b4.json" "$TMP/o4.json" 150); T1=$(date +%s)
if [ "$C" = "200" ]; then ok "长上下文成功，耗时 $((T1-T0))s"; analyze "$TMP/o4.json" 2>/dev/null | sed 's/^/  /'
else no "长上下文失败 HTTP=$C"; fi

echo; echo "[6/7] 限流画像（间隔 4s，连打 5 次，记录错误码）"
python3 -c "
import json
json.dump({'model':'glm-z1-flash','messages':[{'role':'user','content':'hi'}],'max_tokens':16},open('$TMP/b5.json','w'))"
R=0; S=0; CODES=""
for i in 1 2 3 4 5; do
  C=$(rawreq "$TMP/o5.json" "$TMP/b5.json" 45)
  if [ "$C" = "200" ]; then S=$((S+1)); CODES="$CODES ok"
  else
    R=$((R+1))
    ec=$(python3 -c "
import json;d=json.load(open('$TMP/o5.json'));print(str((d.get('error') or {}).get('code') or '$C'))" 2>/dev/null)
    CODES="$CODES ${ec:-$C}"
  fi
  [ "$i" -lt 5 ] && sleep 4
done
echo "      序列:$CODES"
if [ "$R" = "0" ]; then ok "5/5 全成功"
elif [ "$R" -le 2 ]; then wn "5 次中 $R 次失败 —— 必须实现退避，不能裸调"
else no "5 次中 $R 次失败 —— 当前窗口太紧，稍后复测"; fi

echo; echo "[7/7] 学习计划生成（7 天 / 4000 token，检测 JSON 分裂）"
python3 -c "
import json
msgs=[{'role':'system','content':'你是学习计划编排器。只输出 JSON。格式 {\"days\":[{\"day\":1,\"minutes\":45,\"theme\":\"\",\"tasks\":[{\"title\":\"\",\"difficulty\":1,\"estimate_min\":15}]}]}'},
{'role':'user','content':'知识点：1.TCP三次握手 2.四次挥手 3.TIME_WAIT 4.拥塞控制慢启动 5.滑动窗口。约束：7天学完，每天不超过45分钟，难度递增，第7天复习。'}]
json.dump({'model':'glm-z1-flash','messages':msgs,'response_format':{'type':'json_object'},'max_tokens':4000,'temperature':0.4},open('$TMP/b6.json','w'),ensure_ascii=False)"
T0=$(date +%s); C=$(retryreq "$TMP/b6.json" "$TMP/o6.json" 200); T1=$(date +%s)
if [ "$C" = "200" ]; then
  echo "      耗时 $((T1-T0))s"
  analyze "$TMP/o6.json" > "$TMP/a6.txt" 2>/dev/null
  if grep -q '✅' "$TMP/a6.txt"; then ok "计划生成成功且 JSON 可合并"; else no "计划生成 200 但 JSON 不可用 —— 需客户端修复层"; fi
  sed 's/^/  /' "$TMP/a6.txt"
else no "请求失败 HTTP=$C"; fi

echo; echo "=============================================================="
echo " 汇总：PASS=$PASS  FAIL=$FAIL  WARN=$WARN"
if [ "$FAIL" = "0" ]; then echo " 结论：可用。按 0003 §11.3 接入（剥 </think> + 分片 + 退避）"
else echo " 结论：有失败项，先看是哪一项再决定。"; fi
echo "=============================================================="
