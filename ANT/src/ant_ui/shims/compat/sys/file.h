/**
 * @file file.h
 * @brief MinGW 下的 `<sys/file.h>` 替身：fcntl(F_SETFD) 与 flock()
 *
 * 工具 `config_file_transaction.cpp` 用 flock 给配置文件加**建议锁**，
 * 防止部署工具与 ant_ui 同时改同一份 YAML。Windows 没有 flock，
 * 这里用 Win32 的 `LockFileEx`（通过 `_locking`）实现同等语义：
 *
 *   - `flock(fd, LOCK_EX | LOCK_NB)` → 非阻塞独占锁；已被占用返回 -1，errno=EWOULDBLOCK
 *   - `flock(fd, LOCK_EX)`           → 阻塞独占锁（按 LK_LOCK 重试）
 *   - `flock(fd, LOCK_UN)`           → 解锁
 *
 * `fcntl(fd, F_GETFD)` / `F_SETFD, FD_CLOEXEC` 在 Win32 上没有对应概念
 * （句柄默认不继承给子进程，除非显式设置），这里返回成功但什么也不做。
 *
 * 注意：`_locking` 锁的是"从当前文件位置起 N 字节"。这些锁文件是专用的
 * `*.forklift.lock` 空文件，位置恒为 0，因此锁住第 0 字节即可代表整文件独占。
 */
#ifndef ANT_UI_COMPAT_SYS_FILE_H
#define ANT_UI_COMPAT_SYS_FILE_H

#if defined(_WIN32) || defined(__MINGW32__)

#include <errno.h>
#include <io.h>
#include <sys/locking.h>

#include <cstdarg>

#ifndef F_GETFD
#define F_GETFD 1
#endif
#ifndef F_SETFD
#define F_SETFD 2
#endif
#ifndef FD_CLOEXEC
#define FD_CLOEXEC 1
#endif
#ifndef LOCK_SH
#define LOCK_SH 1
#endif
#ifndef LOCK_EX
#define LOCK_EX 2
#endif
#ifndef LOCK_NB
#define LOCK_NB 4
#endif
#ifndef LOCK_UN
#define LOCK_UN 8
#endif
#ifndef EWOULDBLOCK
#define EWOULDBLOCK EACCES
#endif

inline int ant_ui_compat_fcntl(int /*fd*/, int /*cmd*/, ...)
{
  // Win32 句柄默认不继承：FD_CLOEXEC 无需处理，返回成功让调用方继续加锁。
  return 0;
}

inline int ant_ui_compat_flock(int fd, int operation)
{
  if ((operation & LOCK_UN) != 0)
  {
    return _locking(fd, _LK_UNLCK, 1);
  }
  if ((operation & LOCK_EX) == 0 && (operation & LOCK_SH) == 0)
  {
    errno = EINVAL;
    return -1;
  }
  // Windows 的 _locking 没有共享锁，LOCK_SH 也按独占处理（这些锁点是写配置）。
  const int mode = (operation & LOCK_NB) != 0 ? _LK_NBLCK : _LK_LOCK;
  const int result = _locking(fd, mode, 1);
  if (result != 0 && (operation & LOCK_NB) != 0)
  {
    errno = EWOULDBLOCK;
  }
  return result;
}

#define fcntl ant_ui_compat_fcntl
#define flock ant_ui_compat_flock

#else  // 非 Windows：转到系统自带的 <sys/file.h>

// compat/ 在 include 路径里排在系统目录之前，因此这里必须显式跳到下一个同名头，
// 否则 Linux 构建会因为拿到这个空壳而丢掉 flock 声明。
#if defined(__GNUC__) || defined(__clang__)
#include_next <sys/file.h>
#endif

#endif  // _WIN32 / __MINGW32__

#endif  // ANT_UI_COMPAT_SYS_FILE_H
