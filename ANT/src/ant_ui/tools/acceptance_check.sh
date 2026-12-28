#!/usr/bin/env bash
# ============================================================================
# 阶段 A 验收脚本：ROS 隔离 + 协议统一（可重复执行）
#
# 覆盖可自动验证的项；界面观感类项目需人工确认（见 plan.md A5 表）。
#
# 用法：  ./tools/acceptance_check.sh
# 前置：  已 source /opt/ros/noetic/setup.bash 与 workspace/devel/setup.bash
# 退出码：0 全部通过；1 有失败项
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
WS="$(cd "$PKG_DIR/../.." && pwd)"
BIN="$WS/devel/lib/ant_ui"
GATEWAY="$WS/devel/lib/forklift_nav_deploy/forklift_bus_gateway"
PORT="${ANT_UI_PORT:-9100}"

pass=0
fail=0
skip=0

ok()   { printf '  \033[32mPASS\033[0m %s\n' "$1"; pass=$((pass+1)); }
bad()  { printf '  \033[31mFAIL\033[0m %s\n' "$1"; fail=$((fail+1)); }
skipped() { printf '  \033[33mSKIP\033[0m %s\n' "$1"; skip=$((skip+1)); }

echo "== 1. 协议跨语言黄金样例（Python 侧）"
if python3 "$HERE/test_protocol_interop.py"; then ok "Python 编解码与样例一致"; else bad "Python 编解码不一致"; fi

echo "== 2. 单元测试（C++）"
if (cd "$WS/build" && ctest -R ant_ui --output-on-failure >/tmp/ant_ui_ctest.log 2>&1); then
  ok "ctest 全部通过（$(grep -oE '[0-9]+ tests from' /tmp/ant_ui_ctest.log | head -1)）"
else
  bad "ctest 有失败，见 /tmp/ant_ui_ctest.log"
fi

echo "== 3. 网关可执行"
if [[ -x "$GATEWAY" ]]; then ok "$GATEWAY"; else bad "未构建 forklift_bus_gateway"; fi

echo "== 4. 启动网关并等待监听 :$PORT"
if ! rosnode list >/dev/null 2>&1; then
  skipped "roscore 未运行，跳过联机检查（先 roscore）"
  echo; echo "汇总：pass=$pass fail=$fail skip=$skip"
  exit $(( fail > 0 ? 1 : 0 ))
fi

existing_pid=$(ss -ltnp 2>/dev/null | grep ":$PORT " | head -1 | sed 's/.*pid=\([0-9]*\).*/\1/')
if [[ -n "$existing_pid" ]]; then
  ok "已有进程监听 :$PORT（pid=$existing_pid），直接复用"
else
  "$GATEWAY" >/tmp/ant_ui_gateway.log 2>&1 &
  gw_pid=$!
  for _ in $(seq 1 40); do
    ss -ltn 2>/dev/null | grep -q ":$PORT " && break
    sleep 0.25
  done
  if ss -ltn 2>/dev/null | grep -q ":$PORT "; then
    ok "网关已监听 0.0.0.0:$PORT（pid=$gw_pid）"
  else
    bad "网关未监听，见 /tmp/ant_ui_gateway.log"
  fi
fi

echo "== 5. 端到端：心跳 / 拒绝未声明发布 / 订阅白名单"
if ANT_UI_GATEWAY="127.0.0.1:$PORT" "$BIN/ant_ui_link_integration_test" >/tmp/ant_ui_link_it.log 2>&1; then
  ok "心跳与 status 语义（详见 /tmp/ant_ui_link_it.log）"
else
  bad "集成测试失败，见 /tmp/ant_ui_link_it.log"
fi

echo "== 6. 订阅白名单：只订阅 /current_pose 时应收到它、且不含其它话题"
# 让目标话题真的有数据（否则断言会"因为没数据而通过"，等于没测）
timeout 12 rostopic pub -r 5 /current_pose geometry_msgs/PoseStamped \
  '{header: {frame_id: "map"}, pose: {position: {x: 1.0, y: 1.0}, orientation: {w: 1.0}}}' \
  >/dev/null 2>&1 &
pub_pid=$!
sleep 2
python3 - "$PORT" <<'PY'
import json, socket, struct, sys, time
port = int(sys.argv[1]); HDR = struct.Struct(">2sIH")
def enc(o):
    b = json.dumps(o, ensure_ascii=False, separators=(",", ":")).encode()
    return HDR.pack(b"\xAA\x55", len(b), 0) + b
s = socket.create_connection(("127.0.0.1", port), timeout=3); s.settimeout(0.3)
buf = b""
def pump(sec):
    global buf
    out = []; end = time.time() + sec
    while time.time() < end:
        try: c = s.recv(65536)
        except socket.timeout: continue
        if not c: return out
        buf += c
        while True:
            if len(buf) < 8: break
            m, ln, _ = HDR.unpack_from(buf, 0)
            if m != b"\xAA\x55":
                i = buf.find(b"\xAA\x55", 1); buf = buf[i:] if i >= 0 else b""; continue
            if len(buf) < 8 + ln: break
            out.append(json.loads(buf[8:8+ln])); buf = buf[8+ln:]
    return out
pump(0.5)
s.sendall(enc({"topic":"/ant_ui/link","op":"subscribe","mode":"data",
               "msg_type":"ant_ui/Subscribe","content":{"topics":["/current_pose"]}}))
pump(0.5)
topics = {f["topic"] for f in pump(4.0) if f.get("op") == "publish"}
s.close()
extra = topics - {"/current_pose"}
print("  收到话题:", sorted(topics) or "(无数据)")
# 必须真的收到目标话题，且不能有越界的其它话题
sys.exit(0 if ("/current_pose" in topics and not extra) else 1)
PY
probe_status=$?
wait $pub_pid 2>/dev/null
if [[ $probe_status -eq 0 ]]; then ok "白名单生效（收到目标话题，无越界）"; else bad "白名单未生效或目标话题无数据"; fi

echo "== 7. 部署工具页（B1）：工具编辑器原码 → 打开 → 图元 → 保存 → 重载"
if "$BIN/ant_ui_json_page_test" >/tmp/ant_ui_deploy_test.log 2>&1; then
  ok "编辑闭环（详见 /tmp/ant_ui_deploy_test.log）"
else
  bad "部署工具页测试失败，见 /tmp/ant_ui_deploy_test.log"
fi

echo "== 8. 网关文件服务（B2）：沙箱 / 分块 / 校验 / 备份"
if "$BIN/ant_ui_file_service_test" >/tmp/ant_ui_fs_test.log 2>&1; then
  ok "文件服务单元测试通过"
else
  bad "文件服务测试失败，见 /tmp/ant_ui_fs_test.log"
fi

echo "== 9. 车体文件往返（需网关 + 已配置 fs_root）"
FS_ROOT=$(grep -E '^\s*fs_root:' ~/.config/forklift_nav_deploy/bus.yaml 2>/dev/null | awk '{print $2}')
if [[ -z "$FS_ROOT" ]]; then
  skipped "未配置 fs_root，跳过（在 ~/.config/forklift_nav_deploy/bus.yaml 里加 fs_root: <目录>）"
elif [[ ! -d "$FS_ROOT" ]]; then
  skipped "fs_root 目录不存在：$FS_ROOT"
else
  if python3 - "$PORT" <<'PROBE'
import base64, hashlib, json, socket, struct, sys, time
port = int(sys.argv[1]); HDR = struct.Struct(">2sIH")
def enc(o):
    b = json.dumps(o, ensure_ascii=False, separators=(",", ":")).encode()
    return HDR.pack(b"\xAA\x55", len(b), 0) + b
s = socket.create_connection(("127.0.0.1", port), timeout=3); s.settimeout(0.4)
buf = b""; rid = [0]
def pump(sec=1.2):
    global buf
    out = []; end = time.time() + sec
    while time.time() < end:
        try: c = s.recv(65536)
        except socket.timeout: continue
        if not c: break
        buf += c
        while True:
            if len(buf) < 8: break
            m, l, _ = HDR.unpack_from(buf, 0)
            if m != b"\xAA\x55":
                i = buf.find(b"\xAA\x55", 1); buf = buf[i:] if i >= 0 else b""; continue
            if len(buf) < 8 + l: break
            out.append(json.loads(buf[8:8+l])); buf = buf[8+l:]
    return [o for o in out if o.get("op") == "fs"]
def req(action, **kw):
    rid[0] += 1; c = {"request_id": rid[0], "action": action}; c.update(kw)
    s.sendall(enc({"topic": "/ant_ui/fs", "op": "fs", "mode": "data",
                   "msg_type": "ant_ui/FsRequest", "content": c}))
    end = time.time() + 3
    while time.time() < end:
        for o in pump(0.4):
            if o["content"].get("request_id") == rid[0]: return o["content"]
    return {}
ok = True
listing = req("list", path="")
if not listing.get("ok"): print("  list 失败:", listing.get("error")); ok = False
escape = req("stat", path="../etc/passwd")
if escape.get("ok") or escape.get("error") != "sandbox-violation":
    print("  沙箱未生效:", escape); ok = False
s.close()
sys.exit(0 if ok else 1)
PROBE
  then ok "文件服务在线（list 可用，越界被拒）"; else bad "车体文件服务不可用"; fi
fi

echo
echo "汇总：pass=$pass fail=$fail skip=$skip"
[[ $fail -eq 0 ]] || exit 1
