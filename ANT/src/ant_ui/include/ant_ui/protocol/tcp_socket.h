/**
 * @file tcp_socket.h
 * @brief HP-Socket 的 C API 薄封装（替代原先的 C++ 接口）
 *
 * 为什么用 C API：
 *   - Windows 与 Linux 的 SDK 都提供 `hpsocket4c`，符号一致；
 *   - 不依赖 C++ 类的 vtable/ABI，MinGW 交叉编译与 MSVC 构建都能链接同一份头；
 *   - 回调是普通函数指针，不需要继承 C++ 监听器类。
 *
 * 这里的封装只保留本项目实际用到的能力，并且**不含任何业务逻辑**：
 * 分帧、协议校验都在上层（`FrameDecoder` / `TopicRouter`）。
 *
 * 线程约定（与 HP-Socket 一致）：
 *   - 回调在 HP-Socket 的工作线程执行，回调内禁止调用 start/stop；
 *   - `send()` 可以从任意线程调用，内部由 HP-Socket 排队。
 */
#ifndef ANT_UI_PROTOCOL_TCP_SOCKET_H
#define ANT_UI_PROTOCOL_TCP_SOCKET_H

#include <cstdint>
#include <functional>
#include <string>

namespace ant_ui
{
namespace protocol
{
namespace hp
{

/** @brief 连接标识（HP-Socket 的 HP_CONNID）。 */
using ConnId = std::uintptr_t;

/** @brief 回调返回值：Ok 继续，Error 让 HP-Socket 断开该连接。 */
enum class HandleResult
{
  Ok,
  Error,
};

/** @brief TCP 客户端：单连接，异步连接 + 自动重连由上层负责。 */
class TcpClient
{
public:
  struct Hooks
  {
    std::function<void()> onConnect;
    /** @return 消费的字节数语义由上层决定；Error 会断开连接。 */
    std::function<HandleResult(const unsigned char* data, int length)> onReceive;
    std::function<void(int errorCode)> onClose;
  };

  TcpClient();
  ~TcpClient();

  TcpClient(const TcpClient&) = delete;
  TcpClient& operator=(const TcpClient&) = delete;

  void setHooks(Hooks hooks);

  void setNoDelay(bool enabled);
  /** @param keepAliveTimeMs 空闲多久后开始探测；intervalMs 探测间隔。 */
  void setKeepAlive(int keepAliveTimeMs, int intervalMs);
  void setSyncConnectTimeout(int milliseconds);

  /** @param asyncConnect true 时立即返回，连接结果通过 onConnect/onClose 通知。 */
  bool start(const std::string& host, unsigned short port, bool asyncConnect);
  void stop();
  bool started() const;
  bool connected() const;

  bool send(const char* data, int length);

  std::string lastError() const;

  // 实现细节（HP-Socket 句柄与回调表）。公开是为了让 .cpp 里的 C 回调
  // 能按发送者句柄查回实例；语义上仍是内部类型，外部不应依赖。
  struct Impl;

private:
  Impl* impl_{nullptr};
};

/** @brief TCP 服务端：多连接。 */
class TcpServer
{
public:
  struct Hooks
  {
    std::function<HandleResult(ConnId connId, std::uintptr_t socket)> onAccept;
    std::function<HandleResult(ConnId connId, const unsigned char* data, int length)> onReceive;
    std::function<void(ConnId connId, int errorCode)> onClose;
  };

  TcpServer();
  ~TcpServer();

  TcpServer(const TcpServer&) = delete;
  TcpServer& operator=(const TcpServer&) = delete;

  void setHooks(Hooks hooks);

  void setNoDelay(bool enabled);
  void setKeepAlive(int keepAliveTimeMs, int intervalMs);
  void setMaxConnectionCount(int count);
  void setWorkerThreadCount(int count);

  bool start(const std::string& bindAddress, unsigned short port);
  void stop();
  bool running() const;

  bool send(ConnId connId, const char* data, int length);
  void disconnect(ConnId connId, bool force = false);

  int connectionCount() const;
  std::string peerAddress(ConnId connId) const;
  std::string lastError() const;

  // 实现细节（HP-Socket 句柄与回调表）。公开是为了让 .cpp 里的 C 回调
  // 能按发送者句柄查回实例；语义上仍是内部类型，外部不应依赖。
  struct Impl;

private:
  Impl* impl_{nullptr};
};

}  // namespace hp
}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_TCP_SOCKET_H
