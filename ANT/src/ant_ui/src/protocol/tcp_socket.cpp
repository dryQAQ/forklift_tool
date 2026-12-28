#include "ant_ui/protocol/tcp_socket.h"

// HP-Socket 的 C API 没有 A/W 后缀，字符集由编译期的 LPCTSTR/TCHAR 决定：
//   HPSocket4C.dll    ANSI 版，LPCTSTR = const char*
//   HPSocket4C_U.dll  Unicode 版，LPCTSTR = const wchar_t*
// 本工程随包/交叉编译用的都是 ANSI 版。若编译期定义了 UNICODE（Qt 的 win32
// mkspec 默认会加），宽字符串会被传给 ANSI 实现：链接不会报错，但运行期
// `HP_Server_Start` 直接返回 SE_INVALID_ADDRESS。这里做成编译期响亮失败，
// 避免"能编过、跑起来连不上"的静默错误。
// 改用 Unicode 版 SDK 时定义 ANT_UI_HPSOCKET_UNICODE 并把 DLL/导入库一起换掉。
#if defined(_UNICODE) && !defined(ANT_UI_HPSOCKET_UNICODE)
#error "ant_ui 链接的是 HP-Socket ANSI 版（HPSocket4C.dll）：请去掉 UNICODE/_UNICODE 编译定义，或定义 ANT_UI_HPSOCKET_UNICODE 并改用 Unicode 版 SDK"
#endif

#include <hpsocket/HPSocket4C.h>

#include <mutex>
#include <string>
#include <unordered_map>

namespace ant_ui
{
namespace protocol
{
namespace hp
{
namespace
{

En_HP_HandleResult toHp(HandleResult result)
{
  return result == HandleResult::Ok ? HR_OK : HR_ERROR;
}

// HP-Socket 的 C 回调只有 pSender，没有用户数据指针，因此用一张表把
// "发送者句柄 → 我们的实例" 关联起来。回调线程与注册线程都访问它，统一加锁。
std::mutex& registryMutex()
{
  static std::mutex mutex;
  return mutex;
}

template <typename T>
std::unordered_map<void*, T*>& registry()
{
  static std::unordered_map<void*, T*> map;
  return map;
}

template <typename T>
void registerSender(void* sender, T* instance)
{
  std::lock_guard<std::mutex> lock(registryMutex());
  registry<T>()[sender] = instance;
}

template <typename T>
void unregisterSender(void* sender)
{
  std::lock_guard<std::mutex> lock(registryMutex());
  registry<T>().erase(sender);
}

template <typename T>
T* lookupSender(void* sender)
{
  std::lock_guard<std::mutex> lock(registryMutex());
  auto& map = registry<T>();
  const auto it = map.find(sender);
  return it == map.end() ? nullptr : it->second;
}

/** HP-Socket 用 TCHAR 传字符串；Linux 下即 char。 */
std::basic_string<TCHAR> toPlatformString(const std::string& text)
{
#ifdef _UNICODE
  std::wstring wide;
  wide.reserve(text.size());
  for (const char ch : text)
  {
    wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(ch)));
  }
  return wide;
#else
  return text;
#endif
}

std::string fromPlatformString(LPCTSTR text)
{
  if (text == nullptr)
  {
    return {};
  }
#ifdef _UNICODE
  std::string narrow;
  for (const TCHAR* p = text; *p != 0; ++p)
  {
    narrow.push_back(static_cast<char>(*p));
  }
  return narrow;
#else
  return std::string(text);
#endif
}

}  // namespace

// ------------------------------------------------------------------ client --

struct TcpClient::Impl
{
  Hooks hooks;
  HP_TcpClientListener listener{nullptr};
  HP_TcpClient client{nullptr};
  std::string lastError;
};

namespace
{

En_HP_HandleResult __HP_CALL onClientConnect(HP_Client sender, HP_CONNID)
{
  auto* impl = lookupSender<TcpClient::Impl>(sender);
  if (impl == nullptr || !impl->hooks.onConnect)
  {
    return HR_OK;
  }
  impl->hooks.onConnect();
  return HR_OK;
}

En_HP_HandleResult __HP_CALL onClientReceive(HP_Client sender, HP_CONNID, const BYTE* data,
                                             int length)
{
  auto* impl = lookupSender<TcpClient::Impl>(sender);
  if (impl == nullptr || !impl->hooks.onReceive)
  {
    return HR_OK;
  }
  return toHp(impl->hooks.onReceive(reinterpret_cast<const unsigned char*>(data), length));
}

En_HP_HandleResult __HP_CALL onClientClose(HP_Client sender, HP_CONNID, En_HP_SocketOperation,
                                           int errorCode)
{
  auto* impl = lookupSender<TcpClient::Impl>(sender);
  if (impl == nullptr || !impl->hooks.onClose)
  {
    return HR_OK;
  }
  impl->hooks.onClose(errorCode);
  return HR_OK;
}

}  // namespace

TcpClient::TcpClient() : impl_(new Impl())
{
  impl_->listener = Create_HP_TcpClientListener();
  HP_Set_FN_Client_OnConnect(impl_->listener, &onClientConnect);
  HP_Set_FN_Client_OnReceive(impl_->listener, &onClientReceive);
  HP_Set_FN_Client_OnClose(impl_->listener, &onClientClose);
  impl_->client = Create_HP_TcpClient(impl_->listener);
  registerSender<Impl>(impl_->client, impl_);
}

TcpClient::~TcpClient()
{
  if (impl_ == nullptr)
  {
    return;
  }
  stop();
  if (impl_->client != nullptr)
  {
    unregisterSender<Impl>(impl_->client);
    Destroy_HP_TcpClient(impl_->client);
  }
  if (impl_->listener != nullptr)
  {
    Destroy_HP_TcpClientListener(impl_->listener);
  }
  delete impl_;
}

void TcpClient::setHooks(Hooks hooks)
{
  impl_->hooks = std::move(hooks);
}

void TcpClient::setNoDelay(bool enabled)
{
  HP_TcpClient_SetNoDelay(impl_->client, enabled ? TRUE : FALSE);
}

void TcpClient::setKeepAlive(int keepAliveTimeMs, int intervalMs)
{
  // HP-Socket 的 KeepAlive 参数单位是毫秒。
  HP_TcpClient_SetKeepAliveTime(impl_->client, static_cast<DWORD>(keepAliveTimeMs));
  HP_TcpClient_SetKeepAliveInterval(impl_->client, static_cast<DWORD>(intervalMs));
}

void TcpClient::setSyncConnectTimeout(int milliseconds)
{
  HP_TcpClient_SetSyncConnectTimeout(impl_->client, static_cast<DWORD>(milliseconds));
}

bool TcpClient::start(const std::string& host, unsigned short port, bool asyncConnect)
{
  const std::basic_string<TCHAR> address = toPlatformString(host);
  const BOOL ok = HP_Client_Start(impl_->client, address.c_str(), port, asyncConnect ? TRUE : FALSE);
  if (!ok)
  {
    impl_->lastError = lastError();
  }
  return ok != FALSE;
}

void TcpClient::stop()
{
  if (impl_ != nullptr && impl_->client != nullptr)
  {
    HP_Client_Stop(impl_->client);
  }
}

bool TcpClient::started() const
{
  return impl_ != nullptr && impl_->client != nullptr && HP_Client_HasStarted(impl_->client) != FALSE;
}

bool TcpClient::connected() const
{
  return impl_ != nullptr && impl_->client != nullptr && HP_Client_IsConnected(impl_->client) != FALSE;
}

bool TcpClient::send(const char* data, int length)
{
  if (impl_ == nullptr || impl_->client == nullptr || data == nullptr || length <= 0)
  {
    return false;
  }
  return HP_Client_Send(impl_->client, reinterpret_cast<const BYTE*>(data), length) != FALSE;
}

std::string TcpClient::lastError() const
{
  if (impl_ == nullptr || impl_->client == nullptr)
  {
    return {};
  }
  const En_HP_SocketError code = HP_Client_GetLastError(impl_->client);
  if (code == SE_OK)
  {
    return {};
  }
  const std::string description = fromPlatformString(HP_Client_GetLastErrorDesc(impl_->client));
  return description.empty() ? std::string("error ") + std::to_string(static_cast<int>(code))
                             : description;
}

// ------------------------------------------------------------------ server --

struct TcpServer::Impl
{
  Hooks hooks;
  HP_TcpServerListener listener{nullptr};
  HP_TcpServer server{nullptr};
  mutable std::string lastError;
};

namespace
{

En_HP_HandleResult __HP_CALL onServerAccept(HP_Server sender, HP_CONNID connId, UINT_PTR socket)
{
  auto* impl = lookupSender<TcpServer::Impl>(sender);
  if (impl == nullptr || !impl->hooks.onAccept)
  {
    return HR_OK;
  }
  return toHp(
      impl->hooks.onAccept(static_cast<ConnId>(connId), static_cast<std::uintptr_t>(socket)));
}

En_HP_HandleResult __HP_CALL onServerReceive(HP_Server sender, HP_CONNID connId, const BYTE* data,
                                             int length)
{
  auto* impl = lookupSender<TcpServer::Impl>(sender);
  if (impl == nullptr || !impl->hooks.onReceive)
  {
    return HR_OK;
  }
  return toHp(impl->hooks.onReceive(static_cast<ConnId>(connId),
                                    reinterpret_cast<const unsigned char*>(data), length));
}

En_HP_HandleResult __HP_CALL onServerClose(HP_Server sender, HP_CONNID connId,
                                           En_HP_SocketOperation, int errorCode)
{
  auto* impl = lookupSender<TcpServer::Impl>(sender);
  if (impl == nullptr || !impl->hooks.onClose)
  {
    return HR_OK;
  }
  impl->hooks.onClose(static_cast<ConnId>(connId), errorCode);
  return HR_OK;
}

}  // namespace

TcpServer::TcpServer() : impl_(new Impl())
{
  impl_->listener = Create_HP_TcpServerListener();
  HP_Set_FN_Server_OnAccept(impl_->listener, &onServerAccept);
  HP_Set_FN_Server_OnReceive(impl_->listener, &onServerReceive);
  HP_Set_FN_Server_OnClose(impl_->listener, &onServerClose);
  impl_->server = Create_HP_TcpServer(impl_->listener);
  registerSender<Impl>(impl_->server, impl_);
}

TcpServer::~TcpServer()
{
  if (impl_ == nullptr)
  {
    return;
  }
  stop();
  if (impl_->server != nullptr)
  {
    unregisterSender<Impl>(impl_->server);
    Destroy_HP_TcpServer(impl_->server);
  }
  if (impl_->listener != nullptr)
  {
    Destroy_HP_TcpServerListener(impl_->listener);
  }
  delete impl_;
}

void TcpServer::setHooks(Hooks hooks)
{
  impl_->hooks = std::move(hooks);
}

void TcpServer::setNoDelay(bool enabled)
{
  HP_TcpServer_SetNoDelay(impl_->server, enabled ? TRUE : FALSE);
}

void TcpServer::setKeepAlive(int keepAliveTimeMs, int intervalMs)
{
  HP_TcpServer_SetKeepAliveTime(impl_->server, static_cast<DWORD>(keepAliveTimeMs));
  HP_TcpServer_SetKeepAliveInterval(impl_->server, static_cast<DWORD>(intervalMs));
}

void TcpServer::setMaxConnectionCount(int count)
{
  HP_Server_SetMaxConnectionCount(impl_->server, static_cast<DWORD>(count));
}

void TcpServer::setWorkerThreadCount(int count)
{
  HP_Server_SetWorkerThreadCount(impl_->server, static_cast<DWORD>(count));
}

bool TcpServer::start(const std::string& bindAddress, unsigned short port)
{
  const std::basic_string<TCHAR> address = toPlatformString(bindAddress);
  const BOOL ok = HP_Server_Start(impl_->server, address.c_str(), port);
  if (!ok)
  {
    impl_->lastError = lastError();
  }
  return ok != FALSE;
}

void TcpServer::stop()
{
  if (impl_ != nullptr && impl_->server != nullptr)
  {
    HP_Server_Stop(impl_->server);
  }
}

bool TcpServer::running() const
{
  return impl_ != nullptr && impl_->server != nullptr && HP_Server_HasStarted(impl_->server) != FALSE;
}

bool TcpServer::send(ConnId connId, const char* data, int length)
{
  if (impl_ == nullptr || impl_->server == nullptr || data == nullptr || length <= 0)
  {
    return false;
  }
  return HP_Server_Send(impl_->server, static_cast<HP_CONNID>(connId),
                        reinterpret_cast<const BYTE*>(data), length) != FALSE;
}

void TcpServer::disconnect(ConnId connId, bool force)
{
  if (impl_ == nullptr || impl_->server == nullptr)
  {
    return;
  }
  HP_Server_Disconnect(impl_->server, static_cast<HP_CONNID>(connId), force ? TRUE : FALSE);
}

int TcpServer::connectionCount() const
{
  if (impl_ == nullptr || impl_->server == nullptr)
  {
    return 0;
  }
  return static_cast<int>(HP_Server_GetConnectionCount(impl_->server));
}

std::string TcpServer::peerAddress(ConnId connId) const
{
  if (impl_ == nullptr || impl_->server == nullptr)
  {
    return {};
  }
  TCHAR buffer[128] = {0};
  int length = static_cast<int>(sizeof(buffer) / sizeof(buffer[0]));
  USHORT port = 0;
  if (HP_Server_GetRemoteAddress(impl_->server, static_cast<HP_CONNID>(connId), buffer, &length,
                                 &port) == FALSE)
  {
    return {};
  }
  const std::string host = fromPlatformString(buffer);
  return host.empty() ? std::string() : host + ":" + std::to_string(port);
}

std::string TcpServer::lastError() const
{
  if (impl_ == nullptr || impl_->server == nullptr)
  {
    return {};
  }
  const En_HP_SocketError code = HP_Server_GetLastError(impl_->server);
  if (code == SE_OK)
  {
    return {};
  }
  const std::string description = fromPlatformString(HP_Server_GetLastErrorDesc(impl_->server));
  return description.empty() ? std::string("error ") + std::to_string(static_cast<int>(code))
                             : description;
}

}  // namespace hp
}  // namespace protocol
}  // namespace ant_ui
