set -e
echo "=== cache hp values ==="
grep -E 'WBGW_HPSOCKET|CMAKE_HOME_DIRECTORY|CMAKE_SKIP_RPATH|CMAKE_BUILD_RPATH|CMAKE_INSTALL_RPATH' /home/ant/ant_gateway_build_mode_verify/CMakeCache.txt || true
echo "=== source trees in WSL ==="
ls -ld /home/ant/*gateway* /home/ant/wbgw* 2>/dev/null || true
echo "=== prior test dirs files ==="
ls -la /home/ant/ant_gateway_build_mode_verify | head -30