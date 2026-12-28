#!/usr/bin/env bash
# ============================================================================
# 阶段 C（W6 / N3）性能闸门
#
# 门 1（必需，无需显示器）：CPU 侧单帧预算 —— `ant_ui_render_bench` 自断言。
#   1 万站点 + 1.5 万路径：MarkerStore::build、线四边形展开、文字布局。
#   这里再复核一次"静止帧"与"最坏帧"两个整体数字。
#
# 门 2（可选，需要 DISPLAY，由人显式运行）：真实 GL 绘制耗时。
#   用 `ANT_UI_TRACE_RENDER=1` 让画布每 120 帧打印一次
#   `avg`（含垂直同步/合成器的实际帧时间）、`paint`（纯绘制耗时）与图元统计。
#   帧率会被合成器钳在 ~46 FPS，因此**以 paint 耗时为准**判断渲染能力。
#
# 用法：
#   ./tools/perf_check.sh                 # 只跑门 1（CI / 无桌面）
#   DISPLAY=:0 ./tools/perf_check.sh      # 加跑门 2（会打开界面 12 秒）
#   ANT_UI_PERF_STRICT=1 ...              # 门 2 不达标也算失败
#
# 退出码：0 通过；1 有失败项
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
WS="$(cd "$PKG_DIR/../.." && pwd)"
BUILD_DIR="${ANT_UI_BUILD_DIR:-$WS/build-ant-ui}"
MAX_STEADY_MS="${ANT_UI_MAX_STEADY_MS:-5}"    # 静止帧 CPU 预算
MAX_WORST_MS="${ANT_UI_MAX_WORST_MS:-60}"     # 图元重建 + 缩放 + 首帧文字
MAX_PAINT_MS="${ANT_UI_MAX_PAINT_MS:-20}"     # 50 FPS 的 50% 预算
SAMPLE_MAP="${ANT_UI_SAMPLE_MAP:-$WS/src/forklift_nav_deploy/schema/schema_v2/converted}"

pass=0
fail=0
skip=0

ok()   { printf '  \033[32mPASS\033[0m %s\n' "$1"; pass=$((pass+1)); }
bad()  { printf '  \033[31mFAIL\033[0m %s\n' "$1"; fail=$((fail+1)); }
skipped() { printf '  \033[33mSKIP\033[0m %s\n' "$1"; skip=$((skip+1)); }

# $1=实测值 $2=上限 $3=描述
within() {
  if [[ -z "${1:-}" ]]; then skipped "$3（未解析到数值）"; return; fi
  if awk -v v="$1" -v limit="$2" 'BEGIN{exit !(v<=limit)}'; then
    ok "$3：$1 <= $2"
  else
    bad "$3：$1 > $2"
  fi
}

echo "== 门 1：CPU 单帧预算（1 万站点 / 1.5 万路径）"
BENCH="$BUILD_DIR/ant_ui_render_bench"
if [[ ! -x "$BENCH" ]]; then
  bad "未找到 $BENCH（先 cmake --build $BUILD_DIR）"
else
  log=$(mktemp)
  if "$BENCH" >"$log" 2>&1; then
    ok "基准断言全部通过"
  else
    bad "基准断言失败"
    tail -25 "$log" | sed 's/^/      /'
  fi
  grep '^\[bench\]' "$log" | sed 's/^/      /'
  line=$(grep '^\[bench\] 1 万站点' "$log" | tail -1)
  steady=$(sed -n 's/.*静止帧=\([0-9.]*\) ms.*/\1/p' <<<"$line")
  worst=$(sed -n 's/.*最坏帧=\([0-9.]*\) ms.*/\1/p' <<<"$line")
  within "$steady" "$MAX_STEADY_MS" "静止帧 CPU（ms）"
  within "$worst" "$MAX_WORST_MS" "最坏帧 CPU（ms）"
  rm -f "$log"
fi

echo "== 门 2：真实 GL 绘制耗时（需要 DISPLAY）"
APP="$BUILD_DIR/ant_ui"
if [[ -z "${DISPLAY:-}" && -z "${WAYLAND_DISPLAY:-}" ]]; then
  skipped "无 DISPLAY：跳过（在桌面会话里运行本脚本即可覆盖）"
elif [[ ! -x "$APP" ]]; then
  bad "未找到 $APP"
elif [[ ! -d "$SAMPLE_MAP" ]]; then
  skipped "样例地图不存在：$SAMPLE_MAP"
else
  log=$(mktemp)
  # 12 s 足够打印若干组统计（每 120 帧一次）。
  ANT_UI_TRACE_RENDER=1 ANT_UI_EXIT_AFTER_MS=12000 timeout 90 \
    "$APP" --open-map "$SAMPLE_MAP" >"$log" 2>&1
  if ! grep -q '^\[render\]' "$log"; then
    bad "没有渲染统计（GL 是否可用？是否设置了 ANT_UI_DISABLE_GL？）"
    tail -10 "$log" | sed 's/^/      /'
  else
    grep '^\[render\]' "$log" | sed 's/^/      /'
    paint=$(grep '^\[render\]' "$log" | tail -1 | sed -n 's/.*paint=\([0-9.]*\) ms.*/\1/p')
    fps=$(grep '^\[render\]' "$log" | tail -1 | sed -n 's/.*(\([0-9.]*\) FPS).*/\1/p')
    if [[ -n "$paint" ]] && awk -v v="$paint" -v limit="$MAX_PAINT_MS" 'BEGIN{exit !(v<=limit)}'; then
      ok "纯绘制 ${paint} ms <= ${MAX_PAINT_MS} ms（实际 ${fps:-?} FPS，受合成器限制）"
    elif [[ "${ANT_UI_PERF_STRICT:-0}" == "1" ]]; then
      bad "纯绘制 ${paint:-?} ms > ${MAX_PAINT_MS} ms（strict）"
    else
      skipped "纯绘制 ${paint:-?} ms > ${MAX_PAINT_MS} ms（非 strict，仅记录）"
    fi
  fi
  rm -f "$log"
fi

echo
echo "汇总：pass=$pass fail=$fail skip=$skip"
exit $(( fail > 0 ? 1 : 0 ))
