# ============================================================================
# strip_non_bmp(<src> <dst>)
#
# 把源文件复制到 <dst>，并删除其中的非 BMP 字符（典型是 emoji，如 📋 ✅）。
#
# 为什么要做：Qt5 的字形回退在缺少对应字体时会崩溃或显示方块
# （wine 的后端已复现崩溃）。工具 UI 里有少量 emoji 文案，但我们不能改
# 工具仓库，因此构建期在副本上清理，源文件保持原样。
#
# 实现方式：优先用 Python3（按码点判断，最可靠）；没有 Python3 时退化为
# 原样复制并给出警告——构建不会因此失败。
# ============================================================================

include_guard(GLOBAL)

find_package(Python3 COMPONENTS Interpreter QUIET)

function(strip_non_bmp source_file destination_file)
  if(NOT EXISTS "${source_file}")
    message(FATAL_ERROR "strip_non_bmp: 源文件不存在：${source_file}")
  endif()

  get_filename_component(_dst_dir "${destination_file}" DIRECTORY)
  file(MAKE_DIRECTORY "${_dst_dir}")

  if(NOT Python3_Interpreter_FOUND)
    message(WARNING
      "strip_non_bmp: 未找到 Python3，${source_file} 将原样复制（emoji 未清理）")
    configure_file("${source_file}" "${destination_file}" COPYONLY)
    return()
  endif()

  set(_script "
import io, sys
src, dst = sys.argv[1], sys.argv[2]
with io.open(src, 'r', encoding='utf-8', errors='replace') as handle:
    text = handle.read()
# 只保留 BMP 范围内的字符，并把制表/换行保留
cleaned = ''.join(
    ch for ch in text
    if ord(ch) <= 0xFFFF or ch in ('\\n', '\\r', '\\t')
)
with io.open(dst, 'w', encoding='utf-8', newline='') as handle:
    handle.write(cleaned)
")

  execute_process(
    COMMAND "${Python3_EXECUTABLE}" -c "${_script}" "${source_file}" "${destination_file}"
    RESULT_VARIABLE _result
    ERROR_VARIABLE _stderr)

  if(NOT _result EQUAL 0)
    message(WARNING
      "strip_non_bmp: 处理 ${source_file} 失败（${_stderr}），改为原样复制")
    configure_file("${source_file}" "${destination_file}" COPYONLY)
  endif()
endfunction()
